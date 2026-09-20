/* zpilot - procedural planet. Every number here is the generator's; the order of its random draws is the order the planets
   have always been built in, so a planet index keeps its cavern. */
#include "field.h"

#include <stdio.h>
#include <string.h>

static int32_t abs_i32(int32_t v)
{
	return v < 0 ? -v : v;
}

/* One row of the planet grid per star system, seven planets across. The mix of shapes inside a row matters more than the shape of
   any single planet. */
static const uint8_t kRowArch[ZP_PLANET_ROWS][ZP_PLANET_COLS] = {
	{ZP_ARCH_SHAFT, ZP_ARCH_CHAIN, ZP_ARCH_SHAFT, ZP_ARCH_SILO, ZP_ARCH_CHAIN, ZP_ARCH_GALLERY, ZP_ARCH_TWIN},
	{ZP_ARCH_CHAIN, ZP_ARCH_GALLERY, ZP_ARCH_POWDERKEG, ZP_ARCH_SHAFT, ZP_ARCH_SILO, ZP_ARCH_PENDULUM,
     ZP_ARCH_FORTRESS},
	{ZP_ARCH_TWIN, ZP_ARCH_POWDERKEG, ZP_ARCH_PENDULUM, ZP_ARCH_GALLERY, ZP_ARCH_CHAIN, ZP_ARCH_SILO, ZP_ARCH_FORTRESS},
	{ZP_ARCH_PENDULUM, ZP_ARCH_SHAFT, ZP_ARCH_FORTRESS, ZP_ARCH_POWDERKEG, ZP_ARCH_TWIN, ZP_ARCH_GALLERY, ZP_ARCH_SILO},
	{ZP_ARCH_FORTRESS, ZP_ARCH_PENDULUM, ZP_ARCH_TWIN, ZP_ARCH_SILO, ZP_ARCH_POWDERKEG, ZP_ARCH_CHAIN,
     ZP_ARCH_FORTRESS},
};

const char* zp_archetype_name(int32_t a)
{
	switch (a)
	{
	case ZP_ARCH_SHAFT: return "DESCENT SHAFT";
	case ZP_ARCH_CHAIN: return "CAVERN CHAIN";
	case ZP_ARCH_SILO: return "OPEN SILO";
	case ZP_ARCH_TWIN: return "TWIN CHIMNEY";
	case ZP_ARCH_GALLERY: return "LONG GALLERY";
	case ZP_ARCH_FORTRESS: return "FORTRESS";
	case ZP_ARCH_PENDULUM: return "PENDULUM RUN";
	default: return "POWDERKEG";
	}
}

const char* zp_medal_name(int32_t m)
{
	switch (m)
	{
	case 3: return "GOLD";
	case 2: return "SILVER";
	case 1: return "BRONZE";
	default: return "NO MEDAL"; /* only ever shown for a planet already flown */
	}
}

void* zp_list_push(zp_list* l, dd_arena* arena, size_t elem, size_t* index)
{
	LD_CHECK(elem != 0);
	if (l->len == l->cap)
	{
		const size_t cap = l->cap < 8 ? 8 : l->cap * 2;
		if (cap <= l->cap || cap > SIZE_MAX / elem)
		{
			arena->failed = true;
			return NULL;
		}
		void* grown = dd_arena_grow(arena, l->p, l->cap * elem, cap * elem, 8);
		if (grown == NULL)
		{
			return NULL;
		}
		l->p = grown;
		l->cap = cap;
	}
	if (index != NULL)
	{
		*index = l->len;
	}
	void* slot = (uint8_t*)l->p + l->len * elem;
	memset(slot, 0, elem);
	++l->len;
	return slot;
}

bool zp_list_append(zp_list* l, dd_arena* arena, const void* record, size_t elem)
{
	void* slot = zp_list_push(l, arena, elem, NULL);
	if (slot == NULL)
	{
		return false;
	}
	memcpy(slot, record, elem);
	return true;
}

/* A named place is remembered; "level 23" is not. The three name parts are drawn right to left, as MSVC evaluates a call's
   arguments, so the names are the ones the game has always given. */
static void make_name(zp_level_spec* s)
{
	static const char* kHead[] = {"KA",  "VE", "TOR", "MYR", "ZAN", "OL",  "HES", "DRA",
	                              "URN", "XI", "BEL", "CY",  "NOK", "PHA", "RIG", "SUL"};
	static const char* kTail[] = {"RA",  "DOS", "LIN", "THA", "VOR", "MIS", "KAR",
	                              "NEB", "TIS", "LUM", "GAR", "REN", "ZUL", "PHOS"};
	static const char* kSuffix[] = {"",    "",     " I",     " II",    " III",  " IV",
	                                " IX", " XII", " PRIME", " MINOR", " DEEP", " REACH"};
	zp_rng r = zp_rng_make(s->seed ^ 0xA53F27C1u);
	const uint32_t suffix = zp_rng_next(&r) % 12;
	const uint32_t tail = zp_rng_next(&r) % 14;
	const uint32_t head = zp_rng_next(&r) % 16;
	snprintf(s->name, sizeof(s->name), "%s%s%s", kHead[head], kTail[tail], kSuffix[suffix]);
}

zp_level_spec zp_level_spec_for(int32_t index)
{
	const int32_t total = ZP_PLANET_ROWS * ZP_PLANET_COLS;
	index = zp_maxi(0, zp_mini(total - 1, index));

	zp_level_spec s;
	memset(&s, 0, sizeof s);
	s.index = index;
	s.row = index / ZP_PLANET_COLS;
	s.col = index % ZP_PLANET_COLS;

	uint32_t h = (uint32_t)index * 2654435761u + 0x9E3779B9u;
	h ^= h >> 15;
	h *= 0x85EBCA6Bu;
	h ^= h >> 13;
	s.seed = h | 1u;

	s.archetype = kRowArch[s.row][s.col];
	s.archetype_name = zp_archetype_name(s.archetype);

	const float t = (float)index / (float)(total - 1); /* 0..1 across the game */
	const bool boss = s.col == ZP_PLANET_COLS - 1;

	/* Gravity barely moves. It is a feel constant - varying it wildly just makes the player relearn the ship every planet. The
	   level does the varying. */
	s.gravity = 4.6f + (float)s.row * 0.34f + (boss ? 0.35f : 0.0f);
	s.darkness = (s.row >= 3 && (s.col % 3) == 2) ? 1.0f : 0.0f;

	/* Early caverns are roomy. Space is the cheapest difficulty dial there is: a wide bore forgives a clumsy approach without
	   changing any other rule. */
	s.tunnel_radius = 20.0f - t * 7.0f;
	s.pinch = 0.35f + 0.65f * t;
	s.bullet_speed = 23.0f + t * 13.0f;
	s.fire_interval = zp_maxf(1.1f, 3.2f - t * 1.3f);
	s.fuel_count = 5 + (int32_t)(t * 3.0f);
	s.relic_count = 3;

	s.turret_count = zp_mini(9, 2 + index / 3 + (boss ? 1 : 0));
	s.tank_count = index >= 1 ? zp_mini(12, 1 + index / 4) : 0;
	s.crate_count = index >= 2 ? zp_mini(10, 2 + index / 5) : 0;
	s.boulder_count = index >= 2 ? zp_mini(6, 1 + index / 7) : 0;
	s.mine_count = index >= 5 ? zp_mini(10, 2 + (index - 5) / 3) : 0;
	s.platform_count = index >= 7 ? zp_mini(4, 1 + index / 9) : 0;
	s.drone_count = index >= 9 ? zp_mini(6, 1 + (index - 9) / 5) : 0;
	s.well_count = index >= 13 ? zp_mini(3, 1 + (index - 13) / 9) : 0;
	s.repulsor_count = index >= 18 ? zp_mini(2, 1 + (index - 18) / 10) : 0;
	s.reactor_hits = index >= 3 ? zp_mini(6, 2 + index / 8) : 0;

	/* A hazard is introduced weak and grows over the next several planets, so the planet that brings it in is a lesson rather
	   than an ambush. */
	s.mine_strength = (index < 5) ? 0.0f : 0.45f + 0.55f * zp_saturatef((float)(index - 5) / 14.0f);
	s.drone_strength = (index < 9) ? 0.0f : 0.45f + 0.55f * zp_saturatef((float)(index - 9) / 14.0f);
	s.well_strength = (index < 13) ? 0.0f : 0.45f + 0.55f * zp_saturatef((float)(index - 13) / 12.0f);

	if (s.archetype == ZP_ARCH_POWDERKEG)
	{
		s.tank_count = zp_mini(16, s.tank_count + 6);
		s.crate_count += 3;
	}
	if (s.archetype == ZP_ARCH_FORTRESS)
	{
		s.turret_count = zp_mini(11, s.turret_count + 3);
	}
	if (s.archetype == ZP_ARCH_SHAFT)
	{
		s.tunnel_radius *= 0.82f;
	}
	if (s.archetype == ZP_ARCH_SILO)
	{
		s.tunnel_radius *= 1.1f;
	}

	/* The first three planets are close to unfailable on purpose. What they teach is that the field saves you - which needs
	   something shooting at it, so they get turrets and nothing else. */
	if (index < 3)
	{
		s.turret_count = 1 + index;
		s.mine_count = s.drone_count = 0;
		s.mine_strength = s.drone_strength = 0;
		s.boulder_count = index >= 2 ? 1 : 0;
		s.platform_count = 0;
		s.fuel_count = 6;
	}

	make_name(&s);
	return s;
}

/* ---- The grid -------------------------------------------------------------------------------------------------------- */

float zp_field_at(const zp_field* f, int32_t x, int32_t y)
{
	x = zp_maxi(0, zp_mini(f->nx - 1, x));
	y = zp_maxi(0, zp_mini(f->ny - 1, y));
	return f->v[(size_t)y * (size_t)f->nx + (size_t)x];
}

float zp_field_at_base(const zp_field* f, int32_t x, int32_t y)
{
	x = zp_maxi(0, zp_mini(f->nx - 1, x));
	y = zp_maxi(0, zp_mini(f->ny - 1, y));
	return f->base[(size_t)y * (size_t)f->nx + (size_t)x];
}

float zp_field_sample(const zp_field* f, zp_vec2 p)
{
	float gx = (p.x - f->min.x) / f->cell;
	float gy = (p.y - f->min.y) / f->cell;
	if (gy > (float)(f->ny - 1))
	{
		return -80.0f; /* open sky above the map */
	}
	gx = zp_clampf(gx, 0.0f, (float)(f->nx - 1) - 0.001f);
	gy = zp_clampf(gy, 0.0f, (float)(f->ny - 1) - 0.001f);
	int32_t x0 = (int32_t)gx, y0 = (int32_t)gy;
	float fx = gx - (float)x0, fy = gy - (float)y0;
	float a = zp_field_at(f, x0, y0), b = zp_field_at(f, x0 + 1, y0);
	float c = zp_field_at(f, x0, y0 + 1), d = zp_field_at(f, x0 + 1, y0 + 1);
	return zp_lerpf(zp_lerpf(a, b, fx), zp_lerpf(c, d, fx), fy);
}

zp_vec2 zp_field_gradient(const zp_field* f, zp_vec2 p)
{
	float h = f->cell * 0.75f;
	float dx = zp_field_sample(f, zp_v2(p.x + h, p.y)) - zp_field_sample(f, zp_v2(p.x - h, p.y));
	float dy = zp_field_sample(f, zp_v2(p.x, p.y + h)) - zp_field_sample(f, zp_v2(p.x, p.y - h));
	return zp_v2(dx / (2 * h), dy / (2 * h));
}

/* The field over one cell is bilinear in the cell's fractions, so along a line through the cell it is a quadratic in the line's
   parameter t. a, b, c and d are the corners at (0, 0), (1, 0), (0, 1) and (1, 1); the line starts at fraction (fx, fy) and moves
   (dx, dy) for each unit of t, and the piece is t0 to t1. Its largest value is at an end or at the quadratic's turning point. */
static bool piece_is_rock(float a, float b, float c, float d, float fx, float fy, float dx, float dy, float t0,
                          float t1)
{
	const float gx = b - a, gy = c - a, gxy = a - b - c + d;
	const float k0 = a + gx * fx + gy * fy + gxy * fx * fy;
	const float k1 = gx * dx + gy * dy + gxy * (fx * dy + fy * dx);
	const float k2 = gxy * dx * dy;
	float top = zp_maxf(k0 + k1 * t0 + k2 * t0 * t0, k0 + k1 * t1 + k2 * t1 * t1);
	if (k2 != 0.0f)
	{
		const float turn = -k1 / (2.0f * k2);
		if (turn > t0 && turn < t1)
		{
			top = zp_maxf(top, k0 + k1 * turn + k2 * turn * turn);
		}
	}
	return top > 0.0f;
}

bool zp_field_segment_clear(const zp_field* f, zp_vec2 a, zp_vec2 b)
{
	/* Grid units: one unit a cell, from the field's corner. */
	const zp_vec2 u0 = zp_v2((a.x - f->min.x) / f->cell, (a.y - f->min.y) / f->cell);
	const zp_vec2 u1 = zp_v2((b.x - f->min.x) / f->cell, (b.y - f->min.y) / f->cell);
	const zp_vec2 dir = zp_sub2(u1, u0);
	const float top = (float)(f->ny - 1);
	float t0 = 0.0f, t1 = 1.0f;

	/* Above the map is open sky, as zp_field_sample reads it, so only the part at or below its top can be rock. */
	if (u0.y > top && u1.y > top)
	{
		return true;
	}
	if (u0.y > top)
	{
		t0 = (top - u0.y) / dir.y;
	}
	else if (u1.y > top)
	{
		t1 = (top - u0.y) / dir.y;
	}
	const zp_vec2 p0 = zp_add2(u0, zp_mul2(dir, t0)), p1 = zp_add2(u0, zp_mul2(dir, t1));
	/* Beyond the sides and the floor the field is rock: make_terrain leaves the outermost cells at least 12 deep in it. */
	const float right = (float)(f->nx - 1);
	if (p0.x < 0.0f || p1.x < 0.0f || p0.x > right || p1.x > right || p0.y < 0.0f || p1.y < 0.0f)
	{
		return false;
	}

	/* Walk the cells in order. The next crossing of a grid line in x or in y ends each piece; a crossing past the segment's end
	   is never reached. */
	const float never = 2.0f;
	const int32_t step_x = dir.x > 0.0f ? 1 : -1, step_y = dir.y > 0.0f ? 1 : -1;
	int32_t line_x = dir.x > 0.0f ? (int32_t)floorf(p0.x) + 1 : (int32_t)ceilf(p0.x) - 1;
	int32_t line_y = dir.y > 0.0f ? (int32_t)floorf(p0.y) + 1 : (int32_t)ceilf(p0.y) - 1;
	float t = t0;
	for (;;)
	{
		const float tx = dir.x != 0.0f ? ((float)line_x - u0.x) / dir.x : never;
		const float ty = dir.y != 0.0f ? ((float)line_y - u0.y) / dir.y : never;
		const float next = zp_maxf(zp_minf(zp_minf(tx, ty), t1), t);
		const float mid = 0.5f * (t + next);
		const int32_t cx = zp_mini(f->nx - 2, zp_maxi(0, (int32_t)floorf(u0.x + dir.x * mid)));
		const int32_t cy = zp_mini(f->ny - 2, zp_maxi(0, (int32_t)floorf(u0.y + dir.y * mid)));
		if (piece_is_rock(zp_field_at(f, cx, cy), zp_field_at(f, cx + 1, cy), zp_field_at(f, cx, cy + 1),
		                  zp_field_at(f, cx + 1, cy + 1), u0.x - (float)cx, u0.y - (float)cy, dir.x, dir.y, t, next))
		{
			return false;
		}
		if (next >= t1)
		{
			return true;
		}
		if (tx <= next)
		{
			line_x += step_x;
		}
		if (ty <= next)
		{
			line_y += step_y;
		}
		t = next;
	}
}

bool zp_field_sphere_hit(const zp_field* f, zp_vec2 p, float radius, zp_vec2* normal_out, float* depth_out)
{
	float s = zp_field_sample(f, p);
	zp_vec2 g = zp_field_gradient(f, p);
	float gl = zp_length2(g);
	if (gl < 1e-4f)
	{
		if (s <= 0)
		{
			return false;
		}
		if (normal_out)
		{
			*normal_out = zp_v2(0, 1);
		}
		if (depth_out)
		{
			*depth_out = radius;
		}
		return true;
	}
	float dist = s / gl; /* first order distance to the rock surface */
	if (dist < -radius)
	{
		return false;
	}
	if (normal_out)
	{
		*normal_out = zp_mul2(g, -1.0f / gl);
	}
	if (depth_out)
	{
		*depth_out = dist + radius;
	}
	return true;
}

float zp_field_radius_at(const zp_field* f, int32_t x, int32_t y)
{
	if (f->passage == NULL)
	{
		return 0.0f;
	}
	x = zp_maxi(0, zp_mini(f->nx - 1, x));
	y = zp_maxi(0, zp_mini(f->ny - 1, y));
	return f->passage[(size_t)y * (size_t)f->nx + (size_t)x];
}

bool zp_field_snap_to_wall(const zp_field* f, zp_vec2 from, float standoff, zp_vec2* pos, zp_vec2* normal)
{
	zp_vec2 p = from;
	zp_vec2 n = zp_v2(0, 1);
	for (int i = 0; i < 4; ++i)
	{
		float val = zp_field_sample(f, p);
		zp_vec2 g = zp_field_gradient(f, p);
		float gl = zp_length2(g);
		if (gl < 1e-4f)
		{
			return false;
		}
		n = zp_mul2(g, -1.0f / gl);
		p = zp_add2(p, zp_mul2(n, val / gl)); /* val is negative in open air, so this walks in */
	}
	if (pos)
	{
		*pos = zp_add2(p, zp_mul2(n, standoff));
	}
	if (normal)
	{
		*normal = n;
	}
	return true;
}

static zp_vec2 find_floor(const zp_field* f, zp_vec2 from)
{
	zp_vec2 p = from;
	for (int i = 0; i < 300; ++i)
	{
		if (zp_field_sample(f, zp_v2(p.x, p.y - 1.0f)) > 0.0f)
		{
			return zp_v2(p.x, p.y + 1.5f);
		}
		p.y -= 1.0f;
		if (p.y < f->min.y + 4.0f)
		{
			break;
		}
	}
	return from;
}

static zp_vec2 find_ceiling(const zp_field* f, zp_vec2 from)
{
	zp_vec2 p = from;
	for (int i = 0; i < 300; ++i)
	{
		if (zp_field_sample(f, zp_v2(p.x, p.y + 1.0f)) > 0.0f)
		{
			return zp_v2(p.x, p.y - 1.5f);
		}
		p.y += 1.0f;
		if (p.y > f->max.y - 4.0f)
		{
			break;
		}
	}
	return from;
}

static bool find_wall(const zp_field* f, zp_vec2 from, zp_vec2 dir, float max_dist, zp_vec2* hit, zp_vec2* normal)
{
	zp_vec2 d = zp_normalize2(dir);
	float t = 0;
	while (t < max_dist)
	{
		zp_vec2 p = zp_add2(from, zp_mul2(d, t));
		if (zp_field_sample(f, p) > 0.0f)
		{
			float lo = zp_maxf(0.0f, t - 1.5f), hi = t;
			for (int i = 0; i < 12; ++i)
			{
				float mid = (lo + hi) * 0.5f;
				if (zp_field_sample(f, zp_add2(from, zp_mul2(d, mid))) > 0.0f)
				{
					hi = mid;
				}
				else
				{
					lo = mid;
				}
			}
			zp_vec2 s = zp_add2(from, zp_mul2(d, hi));
			zp_vec2 g = zp_field_gradient(f, s);
			float gl = zp_length2(g);
			if (gl < 1e-4f)
			{
				return false;
			}
			if (hit)
			{
				*hit = s;
			}
			if (normal)
			{
				*normal = zp_mul2(g, -1.0f / gl);
			}
			return true;
		}
		t += 1.5f;
	}
	return false;
}

/* Open air with at least `clearance` units of rock standoff. */
static bool find_open(const zp_field* f, zp_rng* rng, zp_vec2 around, float spread, float clearance, zp_vec2* out)
{
	for (int i = 0; i < 48; ++i)
	{
		zp_vec2 dir = zp_rng_unit_vec(rng);
		float radial = sqrtf(zp_rng_f01(rng)) * spread;
		zp_vec2 p = zp_add2(around, zp_mul2(dir, radial));
		if (p.x < f->min.x + 8.0f || p.x > f->max.x - 8.0f)
		{
			continue;
		}
		if (p.y < f->min.y + 8.0f || p.y > f->max.y - 8.0f)
		{
			continue;
		}
		if (zp_field_sample(f, p) < -clearance)
		{
			if (out)
			{
				*out = p;
			}
			return true;
		}
	}
	return false;
}

/* ---- Carving -------------------------------------------------------------------------------------------------------- */

static void carve_capsule(zp_field* f, zp_vec2 a, zp_vec2 b, float r0, float r1)
{
	zp_vec2 ab = zp_sub2(b, a);
	float len2 = zp_maxf(zp_length_sq2(ab), 1e-6f);
	float rmax = zp_maxf(r0, r1) + f->cell * 2.0f;
	float lo_x = zp_minf(a.x, b.x) - rmax, hi_x = zp_maxf(a.x, b.x) + rmax;
	float lo_y = zp_minf(a.y, b.y) - rmax, hi_y = zp_maxf(a.y, b.y) + rmax;
	int32_t x0 = zp_maxi(0, (int32_t)((lo_x - f->min.x) / f->cell));
	int32_t x1 = zp_mini(f->nx - 1, (int32_t)((hi_x - f->min.x) / f->cell) + 1);
	int32_t y0 = zp_maxi(0, (int32_t)((lo_y - f->min.y) / f->cell));
	int32_t y1 = zp_mini(f->ny - 1, (int32_t)((hi_y - f->min.y) / f->cell) + 1);
	for (int32_t y = y0; y <= y1; ++y)
	{
		for (int32_t x = x0; x <= x1; ++x)
		{
			zp_vec2 p = zp_field_cell_centre(f, x, y);
			float t = zp_clampf(zp_dot2(zp_sub2(p, a), ab) / len2, 0.0f, 1.0f);
			zp_vec2 q = zp_add2(a, zp_mul2(ab, t));
			float d = zp_length2(zp_sub2(p, q)) - zp_lerpf(r0, r1, t);
			float* cellv = &f->v[(size_t)y * (size_t)f->nx + (size_t)x];
			*cellv = zp_minf(*cellv, d);
		}
	}
}

static void carve_disc(zp_field* f, zp_vec2 c, float r)
{
	carve_capsule(f, c, c, r, r);
}

static void add_disc(zp_field* f, zp_vec2 c, float r)
{
	int32_t x0 = zp_maxi(0, (int32_t)((c.x - r - f->min.x) / f->cell));
	int32_t x1 = zp_mini(f->nx - 1, (int32_t)((c.x + r - f->min.x) / f->cell) + 1);
	int32_t y0 = zp_maxi(0, (int32_t)((c.y - r - f->min.y) / f->cell));
	int32_t y1 = zp_mini(f->ny - 1, (int32_t)((c.y + r - f->min.y) / f->cell) + 1);
	for (int32_t y = y0; y <= y1; ++y)
	{
		for (int32_t x = x0; x <= x1; ++x)
		{
			zp_vec2 p = zp_field_cell_centre(f, x, y);
			float d = r - zp_length2(zp_sub2(p, c));
			float* cellv = &f->v[(size_t)y * (size_t)f->nx + (size_t)x];
			*cellv = zp_maxf(*cellv, d);
		}
	}
}

/* The radius of the largest inscribed circle that still contains each point. A plain distance transform gives the distance to
   the nearest wall; this gives the size of the passage you are standing in, which is what the half pipe cross section needs.
   Propagated as (radius, remaining reach) so a wide chamber's radius carries out to its own walls but no further. */
static bool compute_radius(zp_field* f, dd_arena* scratch)
{
	const size_t n = (size_t)f->nx * (size_t)f->ny;
	float* slack = dd_arena_array(scratch, n, sizeof(float), 4);
	if (slack == NULL)
	{
		return false;
	}
	for (size_t i = 0; i < n; ++i)
	{
		float d = zp_maxf(0.0f, -f->v[i]);
		f->passage[i] = d;
		slack[i] = d;
	}

	const float diag = f->cell * ZP_SQRT2;
	const int32_t nx = f->nx, ny = f->ny;
	for (int pass = 0; pass < 3; ++pass)
	{
		for (int32_t y = 1; y < ny; ++y)
		{
			for (int32_t x = 1; x < nx - 1; ++x)
			{
				/* relax(x, y, ox, oy, cost) with the offsets below, in the order the forward pass uses */
				const int32_t offs[4][2] = {{-1, 0}, {0, -1}, {-1, -1}, {1, -1}};
				const float costs[4] = {f->cell, f->cell, diag, diag};
				for (int k = 0; k < 4; ++k)
				{
					size_t a = (size_t)y * (size_t)nx + (size_t)x;
					size_t b = (size_t)(y + offs[k][1]) * (size_t)nx + (size_t)(x + offs[k][0]);
					float s = slack[b] - costs[k];
					if (s >= 0.0f && f->passage[b] > f->passage[a])
					{
						f->passage[a] = f->passage[b];
						slack[a] = s;
					}
				}
			}
		}
		for (int32_t y = ny - 2; y >= 0; --y)
		{
			for (int32_t x = nx - 2; x >= 1; --x)
			{
				const int32_t offs[4][2] = {{1, 0}, {0, 1}, {1, 1}, {-1, 1}};
				const float costs[4] = {f->cell, f->cell, diag, diag};
				for (int k = 0; k < 4; ++k)
				{
					size_t a = (size_t)y * (size_t)nx + (size_t)x;
					size_t b = (size_t)(y + offs[k][1]) * (size_t)nx + (size_t)(x + offs[k][0]);
					float s = slack[b] - costs[k];
					if (s >= 0.0f && f->passage[b] > f->passage[a])
					{
						f->passage[a] = f->passage[b];
						slack[a] = s;
					}
				}
			}
		}
	}
	return true;
}

/* ---- Terrain -------------------------------------------------------------------------------------------------------- */

static void make_terrain(zp_field* f, const zp_level_spec* spec)
{
	const float H = f->max.y;
	f->surface_base = H * 0.74f;
	f->surf_amp = H * 0.055f;
	for (int32_t y = 0; y < f->ny; ++y)
	{
		for (int32_t x = 0; x < f->nx; ++x)
		{
			zp_vec2 p = zp_field_cell_centre(f, x, y);
			float surf = f->surface_base + zp_fbm(p.x * 0.0095f, 3.7f, 3, spec->seed) * f->surf_amp;
			float v = surf - p.y;
			v += zp_fbm(p.x * 0.055f, p.y * 0.055f, 4, spec->seed + 11u) * 3.2f;
			v += zp_fbm(p.x * 0.017f, p.y * 0.017f, 3, spec->seed + 31u) * 7.0f;
			v = zp_maxf(v, 12.0f - (p.x - f->min.x));
			v = zp_maxf(v, 12.0f - (f->max.x - p.x));
			v = zp_maxf(v, 12.0f - (p.y - f->min.y));
			f->v[(size_t)y * (size_t)f->nx + (size_t)x] = v;
		}
	}
	memcpy(f->base, f->v, (size_t)f->nx * (size_t)f->ny * sizeof(float));
}

/* ---- Spine ---------------------------------------------------------------------------------------------------------- */

/* Each archetype is a different shape of problem, not a different noise seed. This is where authored intent enters a
   procedural level. */
static bool make_spine(zp_field* f, dd_arena* arena, const zp_level_spec* spec, zp_rng* rng)
{
	const float W = f->max.x, H = f->max.y;
	const float margin = 52.0f;
	f->path.len = 0;
	f->radii.len = 0;

	f->entrance_x = zp_rng_range(rng, W * 0.30f, W * 0.70f);
	f->entrance_y = f->surface_base + zp_fbm(f->entrance_x * 0.0095f, 3.7f, 3, spec->seed) * f->surf_amp;

	int steps = 13;
	float dy_min = 12, dy_max = 21, dx_min = 6, dx_max = 30, rad_scale = 1.0f, turn = 0.30f;
	switch (spec->archetype)
	{
		/* clang-format off */
	case ZP_ARCH_SHAFT: steps = 15; dy_min = 13; dy_max = 19; dx_min = 2; dx_max = 12; rad_scale = 0.74f; turn = 0.45f; break;
	case ZP_ARCH_CHAIN: steps = 11; dy_min = 14; dy_max = 23; dx_min = 12; dx_max = 34; rad_scale = 0.92f; break;
	case ZP_ARCH_SILO: steps = 6; dy_min = 17; dy_max = 26; dx_min = 4; dx_max = 16; rad_scale = 1.05f; break;
	case ZP_ARCH_TWIN: steps = 12; dy_min = 13; dy_max = 20; dx_min = 8; dx_max = 24; rad_scale = 0.85f; turn = 0.12f; break;
	case ZP_ARCH_GALLERY: steps = 14; dy_min = 3; dy_max = 12; dx_min = 20; dx_max = 42; rad_scale = 0.95f; turn = 0.10f; break;
	case ZP_ARCH_FORTRESS: steps = 12; rad_scale = 0.95f; break;
	case ZP_ARCH_PENDULUM: steps = 12; dy_min = 17; dy_max = 26; dx_min = 5; dx_max = 20; rad_scale = 0.85f; break;
	default: steps = 10; rad_scale = 1.02f; break; /* POWDERKEG */
		/* clang-format on */
	}

	zp_vec2 cur = zp_v2(f->entrance_x, f->entrance_y - 6.0f);
	float bias = zp_rng_f01(rng) < 0.5f ? -1.0f : 1.0f;
	for (int i = 0; i < steps; ++i)
	{
		float rr = spec->tunnel_radius * rad_scale * zp_rng_range(rng, 0.86f, 1.18f);
		/* Rooms and necks in alternation: a sequence of separate problems rather than one long corridor. The pinch eases off on
		   early planets. */
		if (spec->archetype == ZP_ARCH_CHAIN)
		{
			rr *= (i % 2) ? zp_lerpf(1.0f, 0.52f, spec->pinch) : 1.38f;
		}
		if (spec->archetype == ZP_ARCH_PENDULUM)
		{
			rr *= ((i % 3) == 1) ? zp_lerpf(1.0f, 0.46f, spec->pinch) : 1.20f;
		}
		if (!zp_list_append(&f->path, arena, &cur, sizeof cur) || !zp_list_append(&f->radii, arena, &rr, sizeof rr))
		{
			return false;
		}
		float dy = -zp_rng_range(rng, dy_min, dy_max);
		float dx = bias * zp_rng_range(rng, dx_min, dx_max);
		if (zp_rng_f01(rng) < turn)
		{
			bias = -bias;
		}
		cur.x = zp_clampf(cur.x + dx, margin, W - margin);
		cur.y = zp_clampf(cur.y + dy, 62.0f, H);
	}
	zp_vec2* path = f->path.p;

	for (size_t i = 1; i < f->path.len; ++i)
	{
		carve_capsule(f, path[i - 1], path[i], ((float*)f->radii.p)[i - 1], ((float*)f->radii.p)[i]);
	}
	carve_capsule(f, zp_add2(path[0], zp_v2(0, 130.0f)), path[0], spec->tunnel_radius * 1.15f, ((float*)f->radii.p)[0]);

	/* The second chimney: a faster, meaner way down that rejoins at the bottom. */
	if (spec->archetype == ZP_ARCH_TWIN && f->path.len > 6)
	{
		zp_vec2 a = path[2], b = path[f->path.len - 2];
		zp_vec2 prev = a;
		for (int i = 1; i <= 6; ++i)
		{
			float t = (float)i / 6.0f;
			zp_vec2 q = zp_add2(zp_lerp2(a, b, t), zp_v2(-bias * sinf(t * ZP_PI) * 66.0f, 0));
			q.x = zp_clampf(q.x, margin, W - margin);
			carve_capsule(f, prev, q, spec->tunnel_radius * 0.52f, spec->tunnel_radius * 0.52f);
			prev = q;
		}
		carve_capsule(f, prev, b, spec->tunnel_radius * 0.52f, ((float*)f->radii.p)[f->path.len - 2]);
	}
	return true;
}

/* ---- Rooms ---------------------------------------------------------------------------------------------------------- */

static bool add_room(zp_field* f, dd_arena* arena, const zp_level_spec* spec, size_t idx, zp_vec2 offset, float radius)
{
	(void)spec;
	const float W = f->max.x;
	const float margin = 52.0f;
	zp_vec2* path = f->path.p;
	float* radii = f->radii.p;
	idx = zp_min_sz(idx, f->path.len - 1);
	zp_vec2 c = zp_add2(path[idx], offset);
	c.x = zp_clampf(c.x, margin, W - margin);
	c.y = zp_clampf(c.y, 44.0f, f->surface_base - 12.0f);
	carve_capsule(f, path[idx], c, radii[idx] * 0.85f, radius);
	return zp_list_append(&f->rooms, arena, &c, sizeof c) && zp_list_append(&f->room_r, arena, &radius, sizeof radius);
}

static bool make_rooms(zp_field* f, dd_arena* arena, const zp_level_spec* spec, zp_rng* rng)
{
	f->rooms.len = 0;
	f->room_r.len = 0;

	const size_t last = f->path.len - 1;
	const size_t mid = f->path.len * 55 / 100;
	const bool silo = spec->archetype == ZP_ARCH_SILO;
	/* Chambers scale with the bore, so an easy planet is roomy throughout rather than being a wide tunnel joining two cramped
	   halls. */
	const float rs = spec->tunnel_radius / 17.0f;

	{
		float ox = zp_rng_signed1(rng) * 24.0f;
		if (!add_room(f, arena, spec, mid, zp_v2(ox, -6.0f), (silo ? 42.0f : 23.0f) * rs))
		{
			return false;
		}
	}
	{
		float ox = zp_rng_signed1(rng) * 28.0f;
		if (!add_room(f, arena, spec, last, zp_v2(ox, -4.0f), (silo ? 40.0f : 23.0f) * rs))
		{
			return false;
		}
	}

	/* Side alcoves: shape beyond the corridor, and somewhere to hide a relic. The draws follow MSVC's order: a call's
	   arguments are drawn right to left, and an operator's operands left to right. */
	int alcoves = 3 + (spec->index % 3);
	for (int i = 0; i < alcoves; ++i)
	{
		size_t idx = (size_t)zp_rng_range_i(rng, 1, (int32_t)f->path.len - 2);
		const float radius = zp_rng_range(rng, 11.0f, 17.0f) * rs;
		const float oy = zp_rng_range(rng, -14.0f, 14.0f);
		const float sign = zp_rng_signed1(rng);
		const float ox = sign * zp_rng_range(rng, 20.0f, 42.0f);
		if (!add_room(f, arena, spec, idx, zp_v2(ox, oy), radius))
		{
			return false;
		}
	}

	/* Pillars. In a fortress they ring the objective, which is what turns the approach into the puzzle instead of the
	   shooting. */
	zp_vec2* rooms = f->rooms.p;
	if (spec->archetype == ZP_ARCH_FORTRESS)
	{
		zp_vec2 c = rooms[0];
		for (int i = 0; i < 8; ++i)
		{
			float a = ZP_TAU * (float)i / 8.0f + zp_rng_f01(rng);
			const float r = zp_rng_range(rng, 4.0f, 7.0f);
			const float dist = zp_rng_range(rng, 15.0f, 21.0f);
			add_disc(f, zp_add2(c, zp_mul2(zp_from_angle(a), dist)), r);
		}
	}
	else
	{
		for (int i = 0; i < 5; ++i)
		{
			zp_vec2 c = rooms[i < 3 ? 0 : 1];
			const float r = zp_rng_range(rng, 3.5f, 6.5f);
			const float a = zp_rng_f01(rng) * ZP_TAU;
			const float dist = zp_rng_range(rng, 12.0f, 19.0f);
			add_disc(f, zp_add2(c, zp_mul2(zp_from_angle(a), dist)), r);
		}
	}

	/* A gallery needs ledges, or it is just a very wide tunnel. */
	if (spec->archetype == ZP_ARCH_GALLERY)
	{
		zp_vec2* path = f->path.p;
		float* radii = f->radii.p;
		for (size_t i = 2; i + 1 < f->path.len; i += 2)
		{
			float ox = zp_rng_signed1(rng) * 8.0f;
			zp_vec2 c = zp_add2(path[i], zp_v2(ox, -radii[i] * 0.45f));
			for (int k = -2; k <= 2; ++k)
			{
				add_disc(f, zp_add2(c, zp_v2((float)k * 4.5f, 0)), 3.2f);
			}
		}
	}
	return true;
}

/* ---- Blueprint ------------------------------------------------------------------------------------------------------ */

enum
{
	kMineTurns = 12 /* the spots tried each way round a well's keep-out, after the one straight out from its centre */
};

static const float kMineClearance = 4.5f; /* the rock standoff a mine is placed with */
static const float kMineBody = 1.4f;      /* the radius a mine collides with the rock at */
static const float kMineSpacing = 9.0f;   /* the least distance between two mines */
static const float kWellKeepOut = 0.45f;  /* of a well's radius: no mine starts nearer its centre */

/* Where a mine may sit once the wells are placed: in the map, clear of the start, with its body clear of rock,
   outside every well's keep-out, and apart from every other mine (index skip is the mine itself). */
static bool mine_spot_ok(const zp_field* f, zp_vec2 p, size_t skip, float safe_from_start)
{
	if (p.x < f->min.x + 8.0f || p.x > f->max.x - 8.0f || p.y < f->min.y + 8.0f || p.y > f->max.y - 8.0f)
	{
		return false;
	}
	if (zp_length2(zp_sub2(p, f->start_pos)) < safe_from_start || zp_field_sample(f, p) >= -kMineBody)
	{
		return false;
	}
	const zp_well_site* wells = f->wells.p;
	for (size_t w = 0; w < f->wells.len; ++w)
	{
		if (zp_length2(zp_sub2(p, wells[w].pos)) < wells[w].radius * kWellKeepOut - 1e-3f)
		{
			return false;
		}
	}
	const zp_vec2* mines = f->mine_pos.p;
	for (size_t q = 0; q < f->mine_pos.len; ++q)
	{
		if (q != skip && zp_length2(zp_sub2(mines[q], p)) < kMineSpacing)
		{
			return false;
		}
	}
	return true;
}

/* A mine a well's keep-out swallowed goes to the edge of it: straight out from the well's centre where that spot is
   good, else the nearest good spot round the edge, each way in turn. Where none is good the mine is not placed, rather
   than left on another mine, in rock, or in a well. No random draws, so what is generated after is unchanged. */
static void settle_mines_off_wells(zp_field* f, float safe_from_start)
{
	zp_vec2* mines = f->mine_pos.p;
	const zp_well_site* wells = f->wells.p;
	size_t m = 0;
	while (m < f->mine_pos.len)
	{
		bool placed = true;
		for (size_t w = 0; w < f->wells.len; ++w)
		{
			const float keep = wells[w].radius * kWellKeepOut;
			const zp_vec2 d = zp_sub2(mines[m], wells[w].pos);
			const float len = zp_length2(d);
			if (len >= keep)
			{
				continue;
			}
			const zp_vec2 out = len > 1e-3f ? zp_mul2(d, 1.0f / len) : zp_v2(0.0f, 1.0f);
			placed = false;
			for (int32_t k = 0; k < 2 * kMineTurns && !placed; ++k)
			{
				const float turn = (float)((k + 1) / 2) * (ZP_PI / (float)kMineTurns) * ((k & 1) ? 1.0f : -1.0f);
				const zp_vec2 p = zp_add2(wells[w].pos, zp_mul2(zp_rotate2(out, turn), keep));
				if (mine_spot_ok(f, p, m, safe_from_start))
				{
					mines[m] = p;
					placed = true;
				}
			}
			break; /* a good spot is outside every well, so one move is all a mine takes */
		}
		if (placed)
		{
			++m;
			continue;
		}
		memmove(&mines[m], &mines[m + 1], (f->mine_pos.len - m - 1) * sizeof *mines);
		--f->mine_pos.len;
	}
}

static bool make_blueprint(zp_field* f, dd_arena* arena, const zp_level_spec* spec, zp_rng* rng)
{
	f->fuel_pos.len = 0;
	f->fuel_normal.len = 0;
	f->relic_pos.len = 0;
	f->relic_normal.len = 0;
	f->turrets.len = 0;
	f->mine_pos.len = 0;
	f->drone_pos.len = 0;
	f->wells.len = 0;

	zp_vec2* path = f->path.p;
	zp_vec2* rooms = f->rooms.p;
	const size_t path_len = f->path.len;

	f->start_pos = zp_v2(f->entrance_x, f->entrance_y + 16.0f);
	f->escape_y = f->entrance_y + 78.0f;

	/* The orb and the factory are heavy things that were stood on the ground, so they take the floor; everything else takes
	   whichever wall is nearest. */
	f->orb_pos = find_floor(f, zp_add2(rooms[1], zp_v2(0, 8.0f)));
	zp_field_snap_to_wall(f, f->orb_pos, 2.0f, &f->orb_pos, &f->orb_normal);
	f->reactor_pos = find_floor(f, zp_add2(rooms[0], zp_v2(0, 6.0f)));
	zp_field_snap_to_wall(f, f->reactor_pos, 3.6f, &f->reactor_pos, &f->reactor_normal);

	for (int i = 0; i < spec->fuel_count; ++i)
	{
		size_t idx = 1 + (path_len - 2) * (size_t)i / (size_t)zp_maxi(1, spec->fuel_count - 1);
		idx = zp_min_sz(idx, path_len - 1);
		zp_vec2 seed_pt;
		if (!find_open(f, rng, path[idx], 16.0f, 3.0f, &seed_pt))
		{
			seed_pt = path[idx];
		}
		zp_vec2 p, n;
		if (!zp_field_snap_to_wall(f, seed_pt, 1.5f, &p, &n))
		{
			continue;
		}
		if (!zp_list_append(&f->fuel_pos, arena, &p, sizeof p) || !zp_list_append(&f->fuel_normal, arena, &n, sizeof n))
		{
			return false;
		}
	}

	/* Relics live in the alcoves, off the fast line. Optional, visible on the planet card, and the reason to fly a planet a
	   fourth time. */
	for (size_t i = 2; i < f->rooms.len && (int32_t)f->relic_pos.len < spec->relic_count; ++i)
	{
		zp_vec2 p, n;
		if (!zp_field_snap_to_wall(f, rooms[i], 2.0f, &p, &n))
		{
			continue;
		}
		if (!zp_list_append(&f->relic_pos, arena, &p, sizeof p) ||
		    !zp_list_append(&f->relic_normal, arena, &n, sizeof n))
		{
			return false;
		}
	}
	while ((int32_t)f->relic_pos.len < spec->relic_count && path_len != 0)
	{
		const zp_vec2 p = zp_add2(path[path_len / 2], zp_v2(0, 6.0f)), n = zp_v2(0, 1);
		if (!zp_list_append(&f->relic_pos, arena, &p, sizeof p) ||
		    !zp_list_append(&f->relic_normal, arena, &n, sizeof n))
		{
			return false;
		}
	}

	int want = spec->turret_count;
	for (int i = 0; i < want; ++i)
	{
		size_t idx = 1 + (path_len - 2) * (size_t)(i + 1) / (size_t)(want + 1);
		idx = zp_min_sz(idx, path_len - 2);
		zp_vec2 dir = zp_normalize2(zp_sub2(path[idx + 1], path[idx]));
		zp_vec2 side = zp_mul2(zp_perp2(dir), (i % 2) ? 1.0f : -1.0f);
		zp_vec2 hit, nrm;
		bool ok = find_wall(f, path[idx], side, 60.0f, &hit, &nrm);
		if (!ok)
		{
			ok = find_wall(f, path[idx], zp_neg2(side), 60.0f, &hit, &nrm);
		}
		if (!ok)
		{
			continue;
		}
		/* Never within sight of the spawn: dying before you have touched the stick is not difficulty. */
		if (zp_length2(zp_sub2(hit, f->start_pos)) < 46.0f)
		{
			continue;
		}
		bool too_close = false;
		zp_turret_site* turrets = f->turrets.p;
		for (size_t t = 0; t < f->turrets.len; ++t)
		{
			if (zp_length2(zp_sub2(turrets[t].pos, hit)) < 22.0f)
			{
				too_close = true;
			}
		}
		if (too_close)
		{
			continue;
		}
		const zp_turret_site site = {.pos = zp_add2(hit, zp_mul2(nrm, 0.6f)), .normal = nrm};
		if (!zp_list_append(&f->turrets, arena, &site, sizeof site))
		{
			return false;
		}
	}

	const float safe_from_start = 52.0f;
	for (int i = 0; i < spec->mine_count; ++i)
	{
		for (int attempt = 0; attempt < 6; ++attempt)
		{
			size_t idx = (size_t)zp_rng_range_i(rng, 1, (int32_t)path_len - 1);
			zp_vec2 p;
			if (!find_open(f, rng, path[idx], 26.0f, kMineClearance, &p))
			{
				continue;
			}
			if (zp_length2(zp_sub2(p, f->start_pos)) < safe_from_start)
			{
				continue;
			}
			bool crowded = false;
			zp_vec2* mines = f->mine_pos.p;
			for (size_t q = 0; q < f->mine_pos.len; ++q)
			{
				if (zp_length2(zp_sub2(mines[q], p)) < kMineSpacing)
				{
					crowded = true;
				}
			}
			if (crowded)
			{
				continue;
			}
			if (!zp_list_append(&f->mine_pos, arena, &p, sizeof p))
			{
				return false;
			}
			break;
		}
	}

	for (int i = 0; i < spec->drone_count; ++i)
	{
		size_t idx = 1 + (path_len - 2) * (size_t)i / (size_t)zp_maxi(1, spec->drone_count - 1);
		zp_vec2 p;
		if (!find_open(f, rng, path[idx], 20.0f, 6.0f, &p))
		{
			continue;
		}
		if (zp_length2(zp_sub2(p, f->start_pos)) < safe_from_start)
		{
			continue;
		}
		if (!zp_list_append(&f->drone_pos, arena, &p, sizeof p))
		{
			return false;
		}
	}

	int want_wells = spec->well_count + spec->repulsor_count;
	for (int i = 0; i < want_wells; ++i)
	{
		bool repel = i >= spec->well_count;
		size_t idx = 1 + (path_len - 2) * (size_t)(i + 1) / (size_t)(want_wells + 1);
		zp_vec2 p;
		if (!find_open(f, rng, path[idx], 16.0f, 7.0f, &p))
		{
			continue;
		}
		if (zp_length2(zp_sub2(p, f->start_pos)) < safe_from_start + 20.0f)
		{
			continue;
		}
		float radius = zp_rng_range(rng, 26.0f, 40.0f) * (0.72f + 0.28f * spec->well_strength);
		bool crowded = false;
		zp_well_site* wells = f->wells.p;
		for (size_t w = 0; w < f->wells.len; ++w)
		{
			if (zp_length2(zp_sub2(wells[w].pos, p)) < (wells[w].radius + radius) * 0.55f)
			{
				crowded = true;
			}
		}
		if (crowded)
		{
			continue;
		}
		float mag = zp_rng_range(rng, 20.0f, 30.0f) * spec->well_strength;
		const zp_well_site site = {.pos = p, .strength = repel ? -mag * 0.85f : mag, .radius = radius};
		if (!zp_list_append(&f->wells, arena, &site, sizeof site))
		{
			return false;
		}
	}

	settle_mines_off_wells(f, safe_from_start);
	return true;
}

/* ---- Props ---------------------------------------------------------------------------------------------------------- */

/* Every hazard here is also a tool. A tank is a threat, a demolition charge and a launch pad depending on where the player is
   standing when it goes. */
static bool too_near_start(const zp_field* f, zp_vec2 p)
{
	return zp_length2(zp_sub2(p, f->start_pos)) < 44.0f;
}

static bool push_prop(zp_field* f, dd_arena* arena, const zp_prop_spec* p)
{
	return zp_list_append(&f->props, arena, p, sizeof *p);
}

static bool add_tank(zp_field* f, dd_arena* arena, zp_rng* rng, zp_vec2 around, float spread, bool signature)
{
	zp_vec2 base;
	if (!find_open(f, rng, around, spread, 6.0f, &base))
	{
		base = around;
	}
	zp_vec2 floor_pt = find_floor(f, base);
	zp_prop_spec p;
	memset(&p, 0, sizeof p);
	p.kind = ZP_PROP_TANK;
	p.radius = zp_rng_range(rng, 1.9f, 2.7f);
	p.half_w = p.radius * 1.2f;
	p.half_h = p.radius;
	p.pos = zp_add2(floor_pt, zp_v2(0, p.radius + 2.8f));
	p.anchor = ZP_ANCHOR_STRUTS;
	p.anchor_point = floor_pt;
	p.break_impulse = 22.0f;
	p.density = 0.7f;
	p.signature = signature;
	if (too_near_start(f, p.pos) || zp_field_sample(f, p.pos) > -p.radius)
	{
		return true;
	}
	return push_prop(f, arena, &p);
}

/* A shelf is hinged at the wall and propped at the far end. Cut the prop and the whole thing swings down; that is a structure,
   not a decoration. */
static bool add_shelf(zp_field* f, dd_arena* arena, size_t idx, zp_vec2 side, float half_w, float break_impulse,
                      bool signature)
{
	zp_vec2* path = f->path.p;
	zp_vec2 hit, nrm;
	if (!find_wall(f, path[idx], side, 50.0f, &hit, &nrm) && !find_wall(f, path[idx], zp_neg2(side), 50.0f, &hit, &nrm))
	{
		return true;
	}
	zp_prop_spec p;
	memset(&p, 0, sizeof p);
	p.kind = ZP_PROP_PLATFORM;
	p.half_w = half_w;
	p.half_h = 0.75f;
	p.pos = zp_add2(hit, zp_mul2(nrm, p.half_w + 0.6f));
	if (too_near_start(f, p.pos) || zp_field_sample(f, p.pos) > -1.5f)
	{
		return true;
	}
	zp_vec2 outer = zp_add2(p.pos, zp_mul2(nrm, p.half_w * 0.85f));
	zp_vec2 support = find_floor(f, outer);
	if (outer.y - support.y > 18.0f || outer.y - support.y < 1.0f)
	{
		return true;
	}
	p.anchor = ZP_ANCHOR_SHELF;
	p.anchor_point = zp_add2(hit, zp_mul2(nrm, 1.2f));
	p.anchor_point2 = support;
	p.break_impulse = break_impulse;
	p.density = 0.9f;
	p.signature = signature;
	return push_prop(f, arena, &p);
}

static bool place_props(zp_field* f, dd_arena* arena, const zp_level_spec* spec, zp_rng* rng)
{
	f->props.len = 0;
	const size_t path_len = f->path.len;
	zp_vec2* path = f->path.p;

	for (int i = 0; i < spec->tank_count; ++i)
	{
		size_t idx = 1 + (path_len - 2) * (size_t)i / (size_t)zp_maxi(1, spec->tank_count);
		if (!add_tank(f, arena, rng, path[zp_min_sz(idx, path_len - 1)], 24.0f, false))
		{
			return false;
		}
	}

	for (int i = 0; i < spec->crate_count; ++i)
	{
		size_t idx = (size_t)zp_rng_range_i(rng, 1, (int32_t)path_len - 1);
		zp_vec2 base;
		if (!find_open(f, rng, path[idx], 20.0f, 4.0f, &base))
		{
			continue;
		}
		zp_vec2 floor_pt = find_floor(f, base);
		zp_prop_spec p;
		memset(&p, 0, sizeof p);
		p.kind = ZP_PROP_CRATE;
		p.half_w = zp_rng_range(rng, 1.3f, 1.9f);
		p.half_h = p.half_w * zp_rng_range(rng, 0.8f, 1.15f);
		p.pos = zp_add2(floor_pt, zp_v2(0, p.half_h + 0.4f));
		p.density = 0.55f;
		if (too_near_start(f, p.pos))
		{
			continue;
		}
		if (!push_prop(f, arena, &p))
		{
			return false;
		}
	}

	for (int i = 0; i < spec->boulder_count; ++i)
	{
		size_t idx = (size_t)zp_rng_range_i(rng, 1, (int32_t)path_len - 1);
		zp_vec2 ceil_pt = find_ceiling(f, path[idx]);
		zp_prop_spec p;
		memset(&p, 0, sizeof p);
		p.kind = ZP_PROP_BOULDER;
		p.radius = zp_rng_range(rng, 2.6f, 4.2f);
		p.pos = zp_sub2(ceil_pt, zp_v2(0, p.radius + 1.4f));
		p.anchor = ZP_ANCHOR_PIN;
		p.anchor_point = ceil_pt;
		p.break_impulse = zp_rng_range(rng, 40.0f, 70.0f);
		p.density = 2.4f;
		if (too_near_start(f, p.pos) || zp_field_sample(f, p.pos) > -p.radius)
		{
			continue;
		}
		if (!push_prop(f, arena, &p))
		{
			return false;
		}
	}

	for (int i = 0; i < spec->platform_count; ++i)
	{
		size_t idx = (size_t)zp_rng_range_i(rng, 2, (int32_t)path_len - 2);
		zp_vec2 side = zp_v2((i % 2) ? 1.0f : -1.0f, 0);
		const float break_impulse = zp_rng_range(rng, 60.0f, 110.0f);
		const float half_w = zp_rng_range(rng, 7.0f, 11.0f);
		if (!add_shelf(f, arena, idx, side, half_w, break_impulse, false))
		{
			return false;
		}
	}

	/* The signature set piece. Every planet gets exactly one authored moment, because players remember planets by their one
	   moment. */
	size_t anchor_node = zp_min_sz(path_len - 2, path_len * 70 / 100);
	zp_vec2 stage = path[anchor_node];
	switch (spec->archetype)
	{
	case ZP_ARCH_POWDERKEG:
	case ZP_ARCH_CHAIN:
	{
		for (int i = 0; i < 4; ++i)
		{
			if (!add_tank(f, arena, rng, zp_add2(stage, zp_v2(((float)i - 1.5f) * 7.0f, 0)), 6.0f, true))
			{
				return false;
			}
		}
		return true;
	}
	case ZP_ARCH_PENDULUM:
	case ZP_ARCH_SHAFT:
	{
		zp_vec2 ceil_pt = find_ceiling(f, stage);
		zp_prop_spec p;
		memset(&p, 0, sizeof p);
		p.kind = ZP_PROP_BOULDER;
		p.radius = 4.6f;
		p.pos = zp_sub2(ceil_pt, zp_v2(0, p.radius + 1.5f));
		p.anchor = ZP_ANCHOR_PIN;
		p.anchor_point = ceil_pt;
		p.break_impulse = 34.0f;
		p.density = 2.8f;
		p.signature = true;
		if (zp_field_sample(f, p.pos) < -p.radius && !push_prop(f, arena, &p))
		{
			return false;
		}
		return add_tank(f, arena, rng, zp_add2(stage, zp_v2(0, -8.0f)), 8.0f, true);
	}
	default:
	{
		/* A propped slab with a charge under it: cut the drum and the whole thing swings out of the way, or down on top of
		   you. */
		return add_shelf(f, arena, anchor_node, zp_v2(1, 0), 9.5f, 55.0f, true) &&
		       add_tank(f, arena, rng, stage, 10.0f, true) &&
		       add_tank(f, arena, rng, zp_add2(stage, zp_v2(8.0f, 0)), 6.0f, true);
	}
	}
}
/* ---- Validation ----------------------------------------------------------------------------------------------------- */

/* Flood fill the open space at the ship's clearance and ask whether the objective can actually be flown to. Cheap, and it is
   the difference between "hope the seed is good" and "guaranteed to meet a spec". */
static void cell_of(const zp_field* f, zp_vec2 p, int32_t* cx, int32_t* cy)
{
	*cx = zp_maxi(0, zp_mini(f->nx - 1, (int32_t)((p.x - f->min.x) / f->cell + 0.5f)));
	*cy = zp_maxi(0, zp_mini(f->ny - 1, (int32_t)((p.y - f->min.y) / f->cell + 0.5f)));
}

/* False also where the scratch arena refuses; the caller tells the two apart by the arena's `failed`. */
static bool reachable(const zp_field* f, zp_vec2 from, zp_vec2 to, float clearance, dd_arena* scratch)
{
	int32_t sx, sy, tx, ty;
	cell_of(f, from, &sx, &sy);
	cell_of(f, to, &tx, &ty);

	/* The spawn sits in open sky; walk down until the fill has somewhere to go. */
	while (sy > 0 && zp_field_at(f, sx, sy) > -clearance)
	{
		--sy;
	}
	if (zp_field_at(f, sx, sy) > -clearance)
	{
		return false;
	}

	const int32_t reach_cells = zp_maxi(2, (int32_t)(9.0f / f->cell));
	const size_t n = (size_t)f->nx * (size_t)f->ny;
	uint8_t* seen = dd_arena_array(scratch, n, 1, 1);
	int32_t* queue = dd_arena_array(scratch, n, sizeof(int32_t), 4);
	if (seen == NULL || queue == NULL)
	{
		return false;
	}
	size_t head = 0, tail = 0;
	queue[tail++] = sy * f->nx + sx;
	seen[(size_t)sy * (size_t)f->nx + (size_t)sx] = 1;

	while (head < tail)
	{
		int32_t idx = queue[head++];
		int32_t x = idx % f->nx, y = idx / f->nx;
		if (abs_i32(x - tx) <= reach_cells && abs_i32(y - ty) <= reach_cells)
		{
			return true;
		}
		const int32_t dx[4] = {1, -1, 0, 0};
		const int32_t dy[4] = {0, 0, 1, -1};
		for (int k = 0; k < 4; ++k)
		{
			int32_t nxx = x + dx[k], nyy = y + dy[k];
			if (nxx < 0 || nyy < 0 || nxx >= f->nx || nyy >= f->ny)
			{
				continue;
			}
			size_t ni = (size_t)nyy * (size_t)f->nx + (size_t)nxx;
			if (seen[ni])
			{
				continue;
			}
			if (zp_field_at(f, nxx, nyy) > -clearance)
			{
				continue;
			}
			seen[ni] = 1;
			queue[tail++] = (int32_t)ni;
		}
	}
	return false;
}

/* The clearance a planet is flown with: the least distance a ship keeps from rock when the blueprint is checked. */
static const float kFlyClearance = 3.4f;

bool zp_field_flyable(const zp_field* f, dd_arena* scratch)
{
	/* The way out is the open sky above the escape line, where the orb is carried. The fill starts in the sky, which is open, rather
	   than in the orb's cell, which lies against the floor of its cave. */
	const zp_vec2 exit = zp_v2(f->orb_pos.x, f->escape_y + 4.0f);
	return reachable(f, f->start_pos, f->orb_pos, kFlyClearance, scratch) &&
	       reachable(f, f->start_pos, f->reactor_pos, kFlyClearance, scratch) &&
	       reachable(f, exit, f->orb_pos, kFlyClearance, scratch);
}

/* ---- Assembly ------------------------------------------------------------------------------------------------------- */

enum
{
	ZP_MAX_REPAIRS = 3
};

static bool build(zp_field* f, dd_arena* arena, dd_arena* scratch, const zp_level_spec* spec, bool coarse)
{
	f->cell = coarse ? 3.0f : 2.0f;
	f->nx = coarse ? 151 : 226;
	f->ny = coarse ? 119 : 178;
	f->min = zp_v2(0, 0);
	f->max = zp_v2((float)(f->nx - 1) * f->cell, (float)(f->ny - 1) * f->cell);
	const size_t n = (size_t)f->nx * (size_t)f->ny;
	f->v = dd_arena_array(arena, n, sizeof(float), 4);
	f->base = dd_arena_array(arena, n, sizeof(float), 4);
	f->passage = dd_arena_array(arena, n, sizeof(float), 4);
	if (f->v == NULL || f->base == NULL || f->passage == NULL)
	{
		return false;
	}

	zp_rng rng = zp_rng_make(spec->seed);
	make_terrain(f, spec);
	if (!make_spine(f, arena, spec, &rng) || !make_rooms(f, arena, spec, &rng) || !make_blueprint(f, arena, spec, &rng))
	{
		return false;
	}

	/* Validation as repair rather than rejection. Widening is monotonic and bounded, so the seed never has to change - and a
	   planet card must always show the planet the player is going to fly. Every blueprint is checked, the last one too: a planet
	   still unflyable after the last repair is refused rather than shipped. */
	for (int32_t repair = 0;; ++repair)
	{
		const bool flyable = zp_field_flyable(f, scratch);
		if (scratch->failed)
		{
			return false;
		}
		if (flyable)
		{
			break;
		}
		if (repair == ZP_MAX_REPAIRS)
		{
			return false;
		}
		const float extra = 3.0f * (float)(repair + 1);
		zp_vec2* path = f->path.p;
		float* radii = f->radii.p;
		for (size_t i = 1; i < f->path.len; ++i)
		{
			carve_capsule(f, path[i - 1], path[i], radii[i - 1] + extra, radii[i] + extra);
		}
		zp_vec2* rooms = f->rooms.p;
		float* room_r = f->room_r.p;
		for (size_t i = 0; i < f->rooms.len; ++i)
		{
			carve_disc(f, rooms[i], room_r[i] + extra);
		}
		zp_rng repair_rng = zp_rng_make(spec->seed + 77u * (uint32_t)(repair + 1));
		if (!make_blueprint(f, arena, spec, &repair_rng))
		{
			return false;
		}
	}

	/* Carving is finished, so the passage widths are final. */
	if (!compute_radius(f, scratch))
	{
		return false;
	}
	return coarse || place_props(f, arena, spec, &rng);
}

bool zp_field_generate(zp_field* f, const zp_level_spec* spec, dd_arena* arena, dd_arena* scratch)
{
	memset(f, 0, sizeof *f);
	const dd_arena_mark mark = dd_arena_save(scratch);
	const bool built = build(f, arena, scratch, spec, false) && !arena->failed && !scratch->failed;
	dd_arena_restore(scratch, mark);
	return built;
}

bool zp_field_generate_coarse(zp_field* f, const zp_level_spec* spec, dd_arena* arena, dd_arena* scratch)
{
	memset(f, 0, sizeof *f);
	const dd_arena_mark mark = dd_arena_save(scratch);
	const bool built = build(f, arena, scratch, spec, true) && !arena->failed && !scratch->failed;
	dd_arena_restore(scratch, mark);
	return built;
}

void zp_field_raster_thumb(const zp_field* f, uint8_t* out, int32_t w, int32_t h)
{
	/* Crop the empty sky: the card should be the cavern, not the half of the map that is nothing but stars. */
	const float top = zp_minf(f->max.y, f->surface_base + f->surf_amp + 20.0f);
	for (int32_t y = 0; y < h; ++y)
	{
		float wy = f->min.y + (1.0f - ((float)y + 0.5f) / (float)h) * (top - f->min.y);
		for (int32_t x = 0; x < w; ++x)
		{
			float wx = f->min.x + ((float)x + 0.5f) / (float)w * (f->max.x - f->min.x);
			float s = zp_field_sample(f, zp_v2(wx, wy));
			/* Two tones: rock reads as a plate, open space as the route. */
			float v = s < 0.0f ? zp_clampf(0.60f + (-s) * 0.025f, 0.60f, 1.0f) : 0.16f;
			out[(size_t)y * (size_t)w + (size_t)x] = (uint8_t)(v * 255.0f);
		}
	}
}
