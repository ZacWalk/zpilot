/* zpilot - the rigid body solver. Tuning, order and every expression are the ones the game was tuned with: the same inputs must
   give the same trajectory bit for bit. */
#include "physics.h"

#include <float.h>
#include <string.h>

/* Tuning. These are the only numbers that decide whether a stack of crates settles or jitters, so they live together. */
static const float kSlop = 0.02f;
static const float kBaumgarte = 0.22f;
static const float kMaxCorrection = 3.0f;
static const float kRestitutionCut = 2.5f; /* below this an impact is inelastic */
enum
{
	kVelIterations = 10
};
static const float kSleepLinear = 0.35f;
static const float kSleepAngular = 0.20f;
static const float kSleepDelay = 0.55f;

/* ---- Shapes and bodies ----------------------------------------------------------------------------------------------- */

zp_shape zp_make_circle(float r)
{
	zp_shape s;
	memset(&s, 0, sizeof s);
	s.kind = ZP_SHAPE_CIRCLE;
	s.radius = r;
	s.count = 0;
	s.bound = r;
	return s;
}

zp_shape zp_make_poly(const zp_vec2* pts, int32_t count)
{
	zp_shape s;
	memset(&s, 0, sizeof s);
	s.kind = ZP_SHAPE_POLY;
	s.radius = 0.05f;
	s.count = zp_mini(count, ZP_MAX_VERTS);
	float bound = 0;
	for (int32_t i = 0; i < s.count; ++i)
	{
		s.v[i] = pts[i];
		bound = zp_maxf(bound, zp_length2(pts[i]));
	}
	for (int32_t i = 0; i < s.count; ++i)
	{
		zp_vec2 e = zp_sub2(s.v[(i + 1) % s.count], s.v[i]);
		s.n[i] = zp_normalize2(zp_v2(e.y, -e.x));
	}
	s.bound = bound + s.radius;
	return s;
}

zp_shape zp_make_box(float hx, float hy)
{
	zp_vec2 p[4] = {zp_v2(-hx, -hy), zp_v2(hx, -hy), zp_v2(hx, hy), zp_v2(-hx, hy)};
	return zp_make_poly(p, 4);
}

zp_body zp_body_make(void)
{
	zp_body b;
	memset(&b, 0, sizeof b);
	b.shape.kind = ZP_SHAPE_CIRCLE;
	b.shape.radius = 1.0f;
	b.shape.bound = 1.0f;
	b.mass = 1;
	b.inv_mass = 1;
	b.inertia = 1;
	b.inv_i = 1;
	b.restitution = 0.16f;
	b.friction = 0.55f;
	b.lin_damp = 0.04f;
	b.ang_damp = 0.35f;
	b.gravity_scale = 1.0f;
	return b;
}

/* Area, centroid and second moment of a convex polygon, then recentre so the body's origin is its centre of mass - the solver
   assumes that everywhere. */
static void compute_mass(zp_body* b, float density)
{
	if (b->flags & ZP_BF_STATIC)
	{
		b->mass = b->inertia = b->inv_mass = b->inv_i = 0;
		return;
	}
	if (b->shape.kind == ZP_SHAPE_CIRCLE)
	{
		float r = b->shape.radius;
		b->mass = ZP_PI * r * r * density;
		b->inertia = b->mass * 0.5f * r * r;
	}
	else
	{
		float area = 0, I = 0;
		zp_vec2 centroid = zp_v2(0, 0);
		const int32_t n = b->shape.count;
		for (int32_t i = 0; i < n; ++i)
		{
			zp_vec2 p1 = b->shape.v[i], p2 = b->shape.v[(i + 1) % n];
			float d = zp_cross2(p1, p2);
			float tri = 0.5f * d;
			area += tri;
			centroid = zp_add2(centroid, zp_mul2(zp_add2(p1, p2), tri / 3.0f));
			float ix = p1.x * p1.x + p2.x * p1.x + p2.x * p2.x;
			float iy = p1.y * p1.y + p2.y * p1.y + p2.y * p2.y;
			I += (0.25f / 3.0f * d) * (ix + iy);
		}
		if (area < 1e-6f)
		{
			area = 1e-6f;
		}
		centroid = zp_div2(centroid, area);
		b->mass = density * area;
		b->inertia = density * I - b->mass * zp_dot2(centroid, centroid);
		for (int32_t i = 0; i < n; ++i)
		{
			b->shape.v[i] = zp_sub2(b->shape.v[i], centroid);
		}
		float bound = 0;
		for (int32_t i = 0; i < n; ++i)
		{
			bound = zp_maxf(bound, zp_length2(b->shape.v[i]));
		}
		b->shape.bound = bound + b->shape.radius;
	}
	b->mass = zp_maxf(b->mass, 1e-4f);
	b->inertia = zp_maxf(b->inertia, 1e-4f);
	b->inv_mass = 1.0f / b->mass;
	b->inv_i = (b->flags & ZP_BF_FIXED_ROT) ? 0.0f : 1.0f / b->inertia;
}

/* ---- The world ----------------------------------------------------------------------------------------------------- */

void zp_world_reset(zp_world* w, dd_arena* arena, const zp_field* field, zp_vec2 gravity)
{
	memset(w, 0, sizeof *w);
	w->arena = arena;
	w->field = field;
	w->gravity = gravity;
}

static int32_t pop_free(zp_list* free_list, int32_t* slot)
{
	if (free_list->len == 0)
	{
		return 0;
	}
	--free_list->len;
	*slot = ((int32_t*)free_list->p)[free_list->len];
	return 1;
}

int32_t zp_world_add_body(zp_world* w, zp_body b, float density)
{
	compute_mass(&b, density);
	b.alive = true;
	b.asleep = false;
	b.sleep_time = 0;
	int32_t slot;
	if (pop_free(&w->free_bodies, &slot))
	{
		*zp_world_body(w, slot) = b;
	}
	else
	{
		slot = (int32_t)w->bodies.len;
		if (!zp_list_append(&w->bodies, w->arena, &b, sizeof b))
		{
			return -1;
		}
	}
	return slot;
}

void zp_world_remove_body(zp_world* w, int32_t i)
{
	if (!zp_world_valid(w, i))
	{
		return;
	}
	zp_world_body(w, i)->alive = false;
	for (size_t j = 0; j < w->joints.len; ++j)
	{
		zp_joint* joint = zp_world_joint(w, (int32_t)j);
		if (joint->alive && (joint->a == i || joint->b == i))
		{
			joint->alive = false;
		}
	}
	/* Refused, the slot is only never reused; the arena's failed flag says so. */
	(void)zp_list_append(&w->free_bodies, w->arena, &i, sizeof i);
	for (int32_t k = 0; k < zp_world_body_count(w); ++k)
	{
		zp_world_wake(w, k);
	}
}

static int32_t add_joint(zp_world* w, zp_joint j)
{
	int32_t slot;
	if (pop_free(&w->free_joints, &slot))
	{
		*zp_world_joint(w, slot) = j;
	}
	else
	{
		slot = (int32_t)w->joints.len;
		if (!zp_list_append(&w->joints, w->arena, &j, sizeof j))
		{
			return -1;
		}
	}
	return slot;
}

static zp_joint joint_make(void)
{
	zp_joint j;
	memset(&j, 0, sizeof j);
	j.a = -1;
	j.b = -1;
	return j;
}

int32_t zp_world_add_distance(zp_world* w, int32_t a, int32_t b, zp_vec2 local_a, zp_vec2 local_b, float rest,
                              bool rope, float break_impulse)
{
	zp_joint j = joint_make();
	j.kind = ZP_JOINT_DISTANCE;
	j.a = a;
	j.b = b;
	j.local_a = local_a;
	j.local_b = local_b;
	j.rest = rest;
	j.rope = rope;
	j.break_impulse = break_impulse;
	j.alive = true;
	return add_joint(w, j);
}

int32_t zp_world_add_pin(zp_world* w, int32_t a, zp_vec2 world_point, float break_impulse)
{
	zp_joint j = joint_make();
	j.kind = ZP_JOINT_PIN;
	j.a = a;
	j.b = -1;
	if (zp_world_valid(w, a))
	{
		const zp_body* body = zp_world_body_c(w, a);
		j.local_a = zp_rotate2(zp_sub2(world_point, body->pos), -body->ang);
	}
	else
	{
		j.local_a = zp_v2(0, 0);
	}
	j.local_b = world_point;
	j.break_impulse = break_impulse;
	j.alive = true;
	return add_joint(w, j);
}

void zp_world_remove_joint(zp_world* w, int32_t j)
{
	if (j < 0 || (size_t)j >= w->joints.len || !zp_world_joint(w, j)->alive)
	{
		return;
	}
	zp_world_joint(w, j)->alive = false;
	/* Refused, the slot is only never reused; the arena's failed flag says so. */
	(void)zp_list_append(&w->free_joints, w->arena, &j, sizeof j);
}

void zp_world_wake(zp_world* w, int32_t i)
{
	if (!zp_world_valid(w, i))
	{
		return;
	}
	zp_world_body(w, i)->asleep = false;
	zp_world_body(w, i)->sleep_time = 0;
}

void zp_world_apply_impulse(zp_world* w, int32_t i, zp_vec2 impulse, zp_vec2 at)
{
	if (!zp_world_valid(w, i))
	{
		return;
	}
	zp_body* b = zp_world_body(w, i);
	if (zp_body_static(b))
	{
		return;
	}
	b->vel = zp_add2(b->vel, zp_mul2(impulse, b->inv_mass));
	b->ang_vel += zp_cross2(zp_sub2(at, b->pos), impulse) * b->inv_i;
	b->asleep = false;
	b->sleep_time = 0;
}

void zp_world_apply_force_at(zp_world* w, int32_t i, zp_vec2 f, zp_vec2 at)
{
	if (!zp_world_valid(w, i) || zp_body_static(zp_world_body_c(w, i)))
	{
		return;
	}
	zp_body* b = zp_world_body(w, i);
	b->force = zp_add2(b->force, f);
	b->torque += zp_cross2(zp_sub2(at, b->pos), f);
	zp_world_wake(w, i);
}

void zp_world_apply_force(zp_world* w, int32_t i, zp_vec2 f)
{
	if (zp_world_valid(w, i))
	{
		zp_world_body(w, i)->force = zp_add2(zp_world_body(w, i)->force, f);
	}
}

void zp_world_apply_blast(zp_world* w, zp_vec2 centre, float radius, float impulse)
{
	for (size_t i = 0; i < w->bodies.len; ++i)
	{
		zp_body* b = &((zp_body*)w->bodies.p)[i];
		if (!b->alive || zp_body_static(b))
		{
			continue;
		}
		zp_vec2 d = zp_sub2(b->pos, centre);
		float dist = zp_length2(d);
		if (dist > radius)
		{
			continue;
		}
		if (dist < 1e-4f)
		{
			d = zp_v2(0, 1);
			dist = 1e-4f;
		}
		/* Rock eats the pressure wave; only the part of the charge with a clear line to the body pushes it. The first 2.5 units out
		   and the last unit in are not tested. */
		if (w->field && dist > 3.5f)
		{
			const zp_vec2 step = zp_div2(d, dist);
			const zp_vec2 from = zp_add2(centre, zp_mul2(step, 2.5f));
			const zp_vec2 to = zp_sub2(b->pos, zp_mul2(step, 1.0f));
			if (!zp_field_segment_clear(w->field, from, to))
			{
				continue;
			}
		}
		float k = 1.0f - dist / radius;
		k = k * k;
		zp_vec2 push = zp_mul2(zp_div2(d, dist), impulse * k);
		b->vel = zp_add2(b->vel, zp_mul2(push, b->inv_mass));
		/* Off-centre shove so debris tumbles instead of sliding flat. */
		b->ang_vel += zp_cross2(zp_mul2(zp_div2(d, dist), b->shape.bound * 0.35f), push) * b->inv_i * 0.4f;
		b->asleep = false;
		b->sleep_time = 0;
	}
}

/* ---- Collisions ------------------------------------------------------------------------------------------------------ */

typedef struct zp_world_poly
{
	zp_vec2 v[ZP_MAX_VERTS];
	zp_vec2 n[ZP_MAX_VERTS];
	int32_t count;
} zp_world_poly;

static void to_world(const zp_body* b, zp_world_poly* out)
{
	float c = cosf(b->ang), s = sinf(b->ang);
	out->count = b->shape.count;
	for (int32_t i = 0; i < out->count; ++i)
	{
		zp_vec2 p = b->shape.v[i];
		out->v[i] = zp_v2(b->pos.x + p.x * c - p.y * s, b->pos.y + p.x * s + p.y * c);
		zp_vec2 nn = b->shape.n[i];
		out->n[i] = zp_v2(nn.x * c - nn.y * s, nn.x * s + nn.y * c);
	}
}

static float max_separation(const zp_world_poly* a, const zp_world_poly* b, int32_t* face_out)
{
	float best = -FLT_MAX;
	int32_t best_face = 0;
	for (int32_t i = 0; i < a->count; ++i)
	{
		zp_vec2 n = a->n[i], p = a->v[i];
		float s = FLT_MAX;
		for (int32_t j = 0; j < b->count; ++j)
		{
			s = zp_minf(s, zp_dot2(zp_sub2(b->v[j], p), n));
		}
		if (s > best)
		{
			best = s;
			best_face = i;
		}
	}
	*face_out = best_face;
	return best;
}

static int32_t incident_face(const zp_world_poly* ref, int32_t ref_face, const zp_world_poly* inc)
{
	zp_vec2 n = ref->n[ref_face];
	int32_t best = 0;
	float best_dot = FLT_MAX;
	for (int32_t i = 0; i < inc->count; ++i)
	{
		float d = zp_dot2(inc->n[i], n);
		if (d < best_dot)
		{
			best_dot = d;
			best = i;
		}
	}
	return best;
}

/* Clips segment [a,b] against the half space dot(p - origin, n) <= offset. */
static int32_t clip_segment(zp_vec2 n, float offset, zp_vec2 in0, zp_vec2 in1, zp_vec2* out)
{
	int32_t count = 0;
	float d0 = zp_dot2(n, in0) - offset;
	float d1 = zp_dot2(n, in1) - offset;
	if (d0 <= 0)
	{
		out[count++] = in0;
	}
	if (d1 <= 0)
	{
		out[count++] = in1;
	}
	if (d0 * d1 < 0 && count < 2)
	{
		out[count++] = zp_lerp2(in0, in1, d0 / (d0 - d1));
	}
	return count;
}

static zp_vec2 closest_on_segment(zp_vec2 a, zp_vec2 b, zp_vec2 p)
{
	zp_vec2 ab = zp_sub2(b, a);
	float l2 = zp_length_sq2(ab);
	if (l2 < 1e-8f)
	{
		return a;
	}
	return zp_add2(a, zp_mul2(ab, zp_clampf(zp_dot2(zp_sub2(p, a), ab) / l2, 0.0f, 1.0f)));
}

float zp_body_gap(const zp_body* b, zp_vec2 p, zp_vec2* point, zp_vec2* normal)
{
	const zp_vec2 d = zp_sub2(p, b->pos);
	zp_vec2 n = zp_v2(0, 1);
	float gap;
	if (b->shape.kind == ZP_SHAPE_CIRCLE)
	{
		const float dist = zp_length2(d);
		if (dist > 1e-5f)
		{
			n = zp_div2(d, dist);
		}
		gap = dist - b->shape.radius;
	}
	else
	{
		const zp_vec2 local = zp_rotate2(d, -b->ang);
		float best = FLT_MAX;
		zp_vec2 away = zp_v2(0, 0), face = n;
		bool inside = true;
		for (int32_t i = 0; i < b->shape.count; ++i)
		{
			const zp_vec2 a = b->shape.v[i];
			const zp_vec2 e = zp_sub2(local, closest_on_segment(a, b->shape.v[(i + 1) % b->shape.count], local));
			const float l2 = zp_length_sq2(e);
			if (l2 < best)
			{
				best = l2;
				away = e;
				face = b->shape.n[i];
			}
			inside = inside && zp_dot2(zp_sub2(local, a), b->shape.n[i]) <= 0.0f;
		}
		const float dist = sqrtf(best);
		n = zp_rotate2(inside || dist < 1e-5f ? face : zp_div2(away, dist), b->ang);
		gap = (inside ? -dist : dist) - b->shape.radius;
	}
	if (point)
	{
		*point = zp_sub2(p, zp_mul2(n, gap));
	}
	if (normal)
	{
		*normal = n;
	}
	return gap;
}

bool zp_body_touches_circle(const zp_body* b, zp_vec2 centre, float radius)
{
	const float bound = b->shape.bound + b->shape.radius + radius;
	return zp_length_sq2(zp_sub2(centre, b->pos)) < bound * bound && zp_body_gap(b, centre, NULL, NULL) < radius;
}

/* A refused contact is left out of this step; the arena's failed flag says so, and the game ends the run on it. */
static void push_contact(zp_world* w, zp_contact c)
{
	(void)zp_list_append(&w->contacts, w->arena, &c, sizeof c);
}

/* A pair's contact, from A toward B; no contact where the bodies do not overlap. */
static void push_pair(zp_world* w, int32_t ia, int32_t ib, float rest, float fric, zp_vec2 p, zp_vec2 n, float depth)
{
	if (depth <= 0)
	{
		return;
	}
	zp_contact c;
	memset(&c, 0, sizeof c);
	c.a = ia;
	c.b = ib;
	c.p = p;
	c.n = n; /* points from A toward B */
	c.depth = depth;
	c.restitution = rest;
	c.friction = fric;
	push_contact(w, c);
}

static void collide_pair(zp_world* w, int32_t ia, int32_t ib)
{
	zp_body* A = zp_world_body(w, ia);
	zp_body* B = zp_world_body(w, ib);

	float rest = zp_minf(A->restitution, B->restitution);
	float fric = sqrtf(A->friction * B->friction);

	if (A->shape.kind == ZP_SHAPE_CIRCLE && B->shape.kind == ZP_SHAPE_CIRCLE)
	{
		zp_vec2 d = zp_sub2(B->pos, A->pos);
		float dist = zp_length2(d);
		float r = A->shape.radius + B->shape.radius;
		if (dist >= r)
		{
			return;
		}
		zp_vec2 n = dist > 1e-5f ? zp_div2(d, dist) : zp_v2(0, 1);
		push_pair(w, ia, ib, rest, fric, zp_add2(A->pos, zp_mul2(n, A->shape.radius)), n, r - dist);
		return;
	}

	if (A->shape.kind == ZP_SHAPE_CIRCLE || B->shape.kind == ZP_SHAPE_CIRCLE)
	{
		bool circle_is_a = A->shape.kind == ZP_SHAPE_CIRCLE;
		const zp_body* circ = circle_is_a ? A : B;
		const zp_body* poly = circle_is_a ? B : A;
		zp_world_poly wp;
		to_world(poly, &wp);
		/* Deepest face relative to the circle centre. */
		float best = -FLT_MAX;
		int32_t face = 0;
		for (int32_t i = 0; i < wp.count; ++i)
		{
			float s = zp_dot2(zp_sub2(circ->pos, wp.v[i]), wp.n[i]);
			if (s > best)
			{
				best = s;
				face = i;
			}
		}
		if (best > circ->shape.radius)
		{
			return;
		}
		zp_vec2 n, point;
		float depth;
		if (best < 1e-4f)
		{
			n = wp.n[face];
			point = zp_sub2(circ->pos, zp_mul2(n, circ->shape.radius));
			depth = circ->shape.radius - best;
		}
		else
		{
			zp_vec2 a = wp.v[face], b = wp.v[(face + 1) % wp.count];
			zp_vec2 q = closest_on_segment(a, b, circ->pos);
			zp_vec2 d = zp_sub2(circ->pos, q);
			float dist = zp_length2(d);
			if (dist > circ->shape.radius)
			{
				return;
			}
			n = dist > 1e-5f ? zp_div2(d, dist) : wp.n[face];
			point = q;
			depth = circ->shape.radius - dist;
		}
		/* Normal must always run from A to B. */
		if (circle_is_a)
		{
			n = zp_neg2(n);
		}
		push_pair(w, ia, ib, rest, fric, point, n, depth);
		return;
	}

	zp_world_poly wa, wb;
	to_world(A, &wa);
	to_world(B, &wb);
	int32_t face_a = 0, face_b = 0;
	float sep_a = max_separation(&wa, &wb, &face_a);
	if (sep_a > 0)
	{
		return;
	}
	float sep_b = max_separation(&wb, &wa, &face_b);
	if (sep_b > 0)
	{
		return;
	}

	bool flip = sep_b > sep_a + 0.001f;
	const zp_world_poly* ref = flip ? &wb : &wa;
	const zp_world_poly* inc = flip ? &wa : &wb;
	int32_t ref_face = flip ? face_b : face_a;

	zp_vec2 ref_n = ref->n[ref_face];
	zp_vec2 r1 = ref->v[ref_face], r2 = ref->v[(ref_face + 1) % ref->count];
	zp_vec2 tangent = zp_normalize2(zp_sub2(r2, r1));

	int32_t inc_face = incident_face(ref, ref_face, inc);
	zp_vec2 i1 = inc->v[inc_face], i2 = inc->v[(inc_face + 1) % inc->count];

	zp_vec2 clip[2];
	if (clip_segment(zp_neg2(tangent), zp_dot2(zp_neg2(tangent), r1), i1, i2, clip) < 2)
	{
		return;
	}
	zp_vec2 clip2[2];
	if (clip_segment(tangent, zp_dot2(tangent, r2), clip[0], clip[1], clip2) < 2)
	{
		return;
	}

	float ref_offset = zp_dot2(ref_n, r1);
	for (int32_t i = 0; i < 2; ++i)
	{
		float sep = zp_dot2(ref_n, clip2[i]) - ref_offset;
		if (sep > 0)
		{
			continue;
		}
		zp_vec2 n = flip ? zp_neg2(ref_n) : ref_n;
		push_pair(w, ia, ib, rest, fric, clip2[i], n, -sep);
	}
}

/* Terrain is the signed field, so a body only has to ask "how deep am I and which way is out" at a handful of sample
   points. */
static void collide_terrain(zp_world* w, int32_t i)
{
	const zp_body* b = zp_world_body_c(w, i);
	if (!w->field)
	{
		return;
	}

	if (b->shape.kind == ZP_SHAPE_CIRCLE)
	{
		zp_vec2 n;
		float depth;
		if (!zp_field_sphere_hit(w->field, b->pos, b->shape.radius, &n, &depth) || depth <= 0)
		{
			return;
		}
		zp_contact c;
		memset(&c, 0, sizeof c);
		c.a = i;
		c.b = -1;
		c.p = zp_sub2(b->pos, zp_mul2(n, b->shape.radius));
		c.n = zp_neg2(n); /* from body into rock, matching the A -> B convention */
		c.depth = depth;
		c.restitution = b->restitution;
		c.friction = zp_maxf(b->friction, 0.5f);
		push_contact(w, c);
		return;
	}

	const int32_t n = b->shape.count;
	for (int32_t k = 0; k < n; ++k)
	{
		/* Each probe is a sphere of the shape's skin: the vertex, and where a long edge has one, its midpoint. */
		zp_vec2 probes[2];
		int32_t count = 0;
		zp_vec2 a = zp_body_to_world(b, b->shape.v[k]);
		probes[count++] = a;
		/* Long edges also get their midpoint, or a wide crate can straddle a spike with both ends in open air. */
		zp_vec2 cpt = zp_body_to_world(b, b->shape.v[(k + 1) % n]);
		if (zp_length_sq2(zp_sub2(cpt, a)) > 16.0f)
		{
			probes[count++] = zp_mul2(zp_add2(a, cpt), 0.5f);
		}
		for (int32_t q = 0; q < count; ++q)
		{
			zp_vec2 nrm;
			float depth;
			if (!zp_field_sphere_hit(w->field, probes[q], b->shape.radius, &nrm, &depth))
			{
				continue;
			}
			if (depth <= 0)
			{
				continue;
			}
			zp_contact c;
			memset(&c, 0, sizeof c);
			c.a = i;
			c.b = -1;
			c.p = zp_sub2(probes[q], zp_mul2(nrm, b->shape.radius));
			c.n = zp_neg2(nrm);
			c.depth = depth;
			c.restitution = b->restitution;
			c.friction = zp_maxf(b->friction, 0.5f);
			push_contact(w, c);
		}
	}
}

static void build_contacts(zp_world* w)
{
	w->contacts.len = 0;
	const int32_t n = (int32_t)w->bodies.len;
	for (int32_t i = 0; i < n; ++i)
	{
		const zp_body* b = zp_world_body_c(w, i);
		if (!b->alive || b->asleep)
		{
			continue;
		}
		if (!zp_body_static(b) && !(b->flags & ZP_BF_NO_TERRAIN))
		{
			collide_terrain(w, i);
		}
	}
	for (int32_t i = 0; i < n; ++i)
	{
		const zp_body* A = zp_world_body_c(w, i);
		if (!A->alive)
		{
			continue;
		}
		for (int32_t j = i + 1; j < n; ++j)
		{
			const zp_body* B = zp_world_body_c(w, j);
			if (!B->alive)
			{
				continue;
			}
			if (zp_body_static(A) && zp_body_static(B))
			{
				continue;
			}
			if (A->asleep && B->asleep)
			{
				continue;
			}
			if (zp_body_static(A) && B->asleep)
			{
				continue;
			}
			if (zp_body_static(B) && A->asleep)
			{
				continue;
			}
			float r = A->shape.bound + B->shape.bound;
			if (zp_length_sq2(zp_sub2(B->pos, A->pos)) > r * r)
			{
				continue;
			}
			collide_pair(w, i, j);
		}
	}
}

static void prepare_contacts(zp_world* w, float dt)
{
	float inv_dt = dt > 0 ? 1.0f / dt : 0.0f;
	for (size_t ci = 0; ci < w->contacts.len; ++ci)
	{
		zp_contact* c = &((zp_contact*)w->contacts.p)[ci];
		zp_body* A = zp_world_body(w, c->a);
		zp_vec2 ra = zp_sub2(c->p, A->pos);
		float inv_mass_sum = A->inv_mass;
		float rn_a = zp_cross2(ra, c->n);
		float rt_a = zp_cross2(ra, zp_perp2(c->n));
		float kn = inv_mass_sum + rn_a * rn_a * A->inv_i;
		float kt = inv_mass_sum + rt_a * rt_a * A->inv_i;
		zp_vec2 rel_vel = zp_body_vel_at(A, c->p);

		if (c->b >= 0)
		{
			zp_body* B = zp_world_body(w, c->b);
			zp_vec2 rb = zp_sub2(c->p, B->pos);
			float rn_b = zp_cross2(rb, c->n);
			float rt_b = zp_cross2(rb, zp_perp2(c->n));
			kn += B->inv_mass + rn_b * rn_b * B->inv_i;
			kt += B->inv_mass + rt_b * rt_b * B->inv_i;
			rel_vel = zp_sub2(zp_body_vel_at(B, c->p), rel_vel);
		}
		else
		{
			rel_vel = zp_neg2(rel_vel);
		}

		c->mass_n = kn > 1e-8f ? 1.0f / kn : 0.0f;
		c->mass_t = kt > 1e-8f ? 1.0f / kt : 0.0f;
		c->rel_n = zp_dot2(rel_vel, c->n);
		c->bias = -kBaumgarte * inv_dt * zp_minf(0.0f, -zp_maxf(0.0f, c->depth - kSlop));
		c->bias = zp_clampf(c->bias, 0.0f, kMaxCorrection * 60.0f * dt * inv_dt);
		/* Slow contacts must not bounce, or nothing ever comes to rest. */
		if (c->rel_n > -kRestitutionCut)
		{
			c->restitution = 0.0f;
		}
		c->imp_n = 0;
		c->imp_t = 0;
	}
}

static void solve_contacts(zp_world* w)
{
	for (size_t ci = 0; ci < w->contacts.len; ++ci)
	{
		zp_contact* c = &((zp_contact*)w->contacts.p)[ci];
		zp_body* A = zp_world_body(w, c->a);
		zp_body* B = c->b >= 0 ? zp_world_body(w, c->b) : NULL;

		zp_vec2 va = zp_body_vel_at(A, c->p);
		zp_vec2 rel = B ? zp_sub2(zp_body_vel_at(B, c->p), va) : zp_neg2(va);

		float vn = zp_dot2(rel, c->n);
		float target = -c->restitution * c->rel_n;
		float lambda = -c->mass_n * (vn - target - c->bias);
		float old = c->imp_n;
		c->imp_n = zp_maxf(0.0f, old + lambda);
		lambda = c->imp_n - old;

		zp_vec2 P = zp_mul2(c->n, lambda);
		if (!zp_body_static(A))
		{
			A->vel = zp_sub2(A->vel, zp_mul2(P, A->inv_mass));
			A->ang_vel -= zp_cross2(zp_sub2(c->p, A->pos), P) * A->inv_i;
		}
		if (B && !zp_body_static(B))
		{
			B->vel = zp_add2(B->vel, zp_mul2(P, B->inv_mass));
			B->ang_vel += zp_cross2(zp_sub2(c->p, B->pos), P) * B->inv_i;
		}

		/* Friction, clamped to the Coulomb cone of the normal impulse so far. */
		va = zp_body_vel_at(A, c->p);
		rel = B ? zp_sub2(zp_body_vel_at(B, c->p), va) : zp_neg2(va);
		zp_vec2 t = zp_perp2(c->n);
		float vt = zp_dot2(rel, t);
		float lt = -c->mass_t * vt;
		float max_t = c->friction * c->imp_n;
		float old_t = c->imp_t;
		c->imp_t = zp_clampf(old_t + lt, -max_t, max_t);
		lt = c->imp_t - old_t;

		zp_vec2 pt = zp_mul2(t, lt);
		if (!zp_body_static(A))
		{
			A->vel = zp_sub2(A->vel, zp_mul2(pt, A->inv_mass));
			A->ang_vel -= zp_cross2(zp_sub2(c->p, A->pos), pt) * A->inv_i;
		}
		if (B && !zp_body_static(B))
		{
			B->vel = zp_add2(B->vel, zp_mul2(pt, B->inv_mass));
			B->ang_vel += zp_cross2(zp_sub2(c->p, B->pos), pt) * B->inv_i;
		}
	}
}

static void solve_joints(zp_world* w, float dt)
{
	float inv_dt = dt > 0 ? 1.0f / dt : 0.0f;
	for (size_t ji = 0; ji < w->joints.len; ++ji)
	{
		zp_joint* j = &((zp_joint*)w->joints.p)[ji];
		if (!j->alive)
		{
			continue;
		}
		if (!zp_world_valid(w, j->a))
		{
			j->alive = false;
			continue;
		}
		zp_body* A = zp_world_body(w, j->a);
		zp_body* B = (j->b >= 0 && zp_world_valid(w, j->b)) ? zp_world_body(w, j->b) : NULL;
		if (j->b >= 0 && !B)
		{
			j->alive = false;
			continue;
		}

		if (j->kind == ZP_JOINT_PIN)
		{
			/* Two axis point constraint against a fixed world anchor. */
			zp_vec2 pa = zp_body_to_world(A, j->local_a);
			zp_vec2 target = j->local_b;
			zp_vec2 ra = zp_sub2(pa, A->pos);
			zp_vec2 cvel = zp_body_vel_at(A, pa);
			zp_vec2 err = zp_sub2(pa, target);

			float rx = ra.x, ry = ra.y;
			float k11 = A->inv_mass + ry * ry * A->inv_i;
			float k12 = -rx * ry * A->inv_i;
			float k22 = A->inv_mass + rx * rx * A->inv_i;
			float det = k11 * k22 - k12 * k12;
			if (fabsf(det) < 1e-9f)
			{
				continue;
			}
			zp_vec2 rhs = zp_neg2(zp_add2(cvel, zp_mul2(err, kBaumgarte * inv_dt)));
			float ix = (k22 * rhs.x - k12 * rhs.y) / det;
			float iy = (k11 * rhs.y - k12 * rhs.x) / det;
			zp_vec2 P = zp_v2(ix, iy);
			A->vel = zp_add2(A->vel, zp_mul2(P, A->inv_mass));
			A->ang_vel += zp_cross2(ra, P) * A->inv_i;
			j->accum = zp_add2(j->accum, P);
			j->load = zp_length2(j->accum);
			if (j->break_impulse > 0 && j->load > j->break_impulse)
			{
				j->alive = false;
				j->just_broke = true;
				A->asleep = false;
			}
			continue;
		}

		zp_vec2 pa = zp_body_to_world(A, j->local_a);
		zp_vec2 pb = B ? zp_body_to_world(B, j->local_b) : j->local_b;
		zp_vec2 d = zp_sub2(pb, pa);
		float len = zp_length2(d);
		if (len < 1e-5f)
		{
			continue;
		}
		zp_vec2 n = zp_div2(d, len);
		float c = len - j->rest;
		if (j->rope && c < 0)
		{
			j->load = 0;
			continue;
		}

		zp_vec2 ra = zp_sub2(pa, A->pos);
		float rn_a = zp_cross2(ra, n);
		float k = A->inv_mass + rn_a * rn_a * A->inv_i;
		zp_vec2 rel_vel = zp_body_vel_at(A, pa);
		if (B)
		{
			zp_vec2 rb = zp_sub2(pb, B->pos);
			float rn_b = zp_cross2(rb, n);
			k += B->inv_mass + rn_b * rn_b * B->inv_i;
			rel_vel = zp_sub2(zp_body_vel_at(B, pb), rel_vel);
		}
		else
		{
			rel_vel = zp_neg2(rel_vel);
		}
		if (k < 1e-8f)
		{
			continue;
		}

		float bias = kBaumgarte * inv_dt * c;
		float lambda = -(zp_dot2(rel_vel, n) + bias) / k;
		if (j->rope)
		{
			lambda = zp_minf(lambda, 0.0f);
		}
		j->accum_scalar += lambda;
		j->load = fabsf(j->accum_scalar);

		zp_vec2 P = zp_mul2(n, lambda);
		A->vel = zp_sub2(A->vel, zp_mul2(P, A->inv_mass));
		A->ang_vel -= zp_cross2(ra, P) * A->inv_i;
		if (B)
		{
			B->vel = zp_add2(B->vel, zp_mul2(P, B->inv_mass));
			B->ang_vel += zp_cross2(zp_sub2(pb, B->pos), P) * B->inv_i;
		}

		if (j->break_impulse > 0 && j->load > j->break_impulse)
		{
			j->alive = false;
			j->just_broke = true;
			A->asleep = false;
			if (B)
			{
				B->asleep = false;
			}
		}
	}
}

static void integrate_velocities(zp_world* w, float dt)
{
	for (size_t i = 0; i < w->bodies.len; ++i)
	{
		zp_body* b = &((zp_body*)w->bodies.p)[i];
		if (!b->alive || zp_body_static(b) || b->asleep)
		{
			continue;
		}
		zp_vec2 a = zp_mul2(b->force, b->inv_mass);
		if (!(b->flags & ZP_BF_NO_GRAVITY))
		{
			a = zp_add2(a, zp_mul2(w->gravity, b->gravity_scale));
		}
		b->vel = zp_add2(b->vel, zp_mul2(a, dt));
		b->ang_vel += b->torque * b->inv_i * dt;
		b->vel = zp_mul2(b->vel, 1.0f - zp_damp(b->lin_damp, dt));
		b->ang_vel *= 1.0f - zp_damp(b->ang_damp, dt);
		b->force = zp_v2(0, 0);
		b->torque = 0;
	}
}

static void integrate_positions(zp_world* w, float dt)
{
	for (size_t i = 0; i < w->bodies.len; ++i)
	{
		zp_body* b = &((zp_body*)w->bodies.p)[i];
		if (!b->alive || zp_body_static(b) || b->asleep)
		{
			continue;
		}
		b->pos = zp_add2(b->pos, zp_mul2(b->vel, dt));
		b->ang += b->ang_vel * dt;
	}
}

static void update_sleep(zp_world* w, float dt)
{
	for (size_t i = 0; i < w->bodies.len; ++i)
	{
		zp_body* b = &((zp_body*)w->bodies.p)[i];
		if (!b->alive || zp_body_static(b))
		{
			continue;
		}
		if (b->flags & ZP_BF_NO_SLEEP)
		{
			b->asleep = false;
			continue;
		}
		if (zp_length2(b->vel) > kSleepLinear || fabsf(b->ang_vel) > kSleepAngular)
		{
			b->sleep_time = 0;
			b->asleep = false;
		}
		else
		{
			b->sleep_time += dt;
			if (b->sleep_time > kSleepDelay)
			{
				b->asleep = true;
				b->vel = zp_v2(0, 0);
				b->ang_vel = 0;
			}
		}
	}
	/* A sleeping body still jointed to something moving has to come back. */
	for (size_t ji = 0; ji < w->joints.len; ++ji)
	{
		const zp_joint* j = &((const zp_joint*)w->joints.p)[ji];
		if (!j->alive)
		{
			continue;
		}
		bool a_awake = zp_world_valid(w, j->a) && !zp_world_body_c(w, j->a)->asleep &&
		               !zp_body_static(zp_world_body_c(w, j->a));
		bool b_awake = j->b >= 0 && zp_world_valid(w, j->b) && !zp_world_body_c(w, j->b)->asleep &&
		               !zp_body_static(zp_world_body_c(w, j->b));
		if (a_awake && j->b >= 0)
		{
			zp_world_wake(w, j->b);
		}
		if (b_awake)
		{
			zp_world_wake(w, j->a);
		}
	}
}

static void report_impacts(zp_world* w)
{
	for (size_t i = 0; i < w->bodies.len; ++i)
	{
		((zp_body*)w->bodies.p)[i].impact = 0;
	}
	for (size_t ci = 0; ci < w->contacts.len; ++ci)
	{
		const zp_contact* c = &((const zp_contact*)w->contacts.p)[ci];
		if (c->imp_n <= 0)
		{
			continue;
		}
		zp_body* A = zp_world_body(w, c->a);
		if (c->imp_n > A->impact)
		{
			A->impact = c->imp_n;
			A->impact_pos = c->p;
			A->impact_normal = zp_neg2(c->n);
		}
		if (c->b >= 0)
		{
			zp_body* B = zp_world_body(w, c->b);
			if (c->imp_n > B->impact)
			{
				B->impact = c->imp_n;
				B->impact_pos = c->p;
				B->impact_normal = c->n;
			}
		}
	}
}

void zp_world_step(zp_world* w, float dt)
{
	for (size_t ji = 0; ji < w->joints.len; ++ji)
	{
		zp_joint* j = &((zp_joint*)w->joints.p)[ji];
		j->accum = zp_v2(0, 0);
		j->accum_scalar = 0;
		j->just_broke = false;
	}
	integrate_velocities(w, dt);
	build_contacts(w);
	prepare_contacts(w, dt);
	for (int it = 0; it < kVelIterations; ++it)
	{
		solve_joints(w, dt);
		solve_contacts(w);
	}
	integrate_positions(w, dt);
	report_impacts(w);
	update_sleep(w, dt);
}
