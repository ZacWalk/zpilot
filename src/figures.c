/* zpilot - the made and natural shapes of the play plane, drawn from their outlines. Made things are geometric, symmetrical and
   lit with a highlight; natural things are faceted and never have one. */
#include "figures.h"

#include <string.h>

/* The one key light, from the upper left of the play plane: the direction it comes from, not normalised. */
static const zp_vec2 kZpLightDir = {-0.6f, 0.8f};

/* Outlines are a fixed pixel width, so a prop reads as one crisp sprite at every zoom. */
static const float kOutlinePx = 1.5f;
/* A part smaller than this on screen gets no edge highlight: it would be all highlight. */
static const float kGlintMinPx = 10.0f;

zp_vec2 zp_light_dir(void)
{
	return kZpLightDir;
}

static zp_vec2 light(void)
{
	return zp_normalize2(zp_light_dir());
}

static zp_vec4 finish(zp_vec4 c, const zp_look* look)
{
	c = zp_mix(c, zp_v4(1, 1, 1, c.w), look->flash);
	c.w *= look->alpha;
	return c;
}

static zp_vec4 rim_of(zp_vec4 c)
{
	return zp_v4(c.x * 0.22f, c.y * 0.22f, c.z * 0.26f, c.w);
}

static zp_vec2 centroid_of(const zp_vec2* w, size_t n)
{
	zp_vec2 c = zp_v2(0, 0);
	for (size_t i = 0; i < n; ++i)
	{
		c = zp_add2(c, w[i]);
	}
	return zp_div2(c, (float)n);
}

static float signed_area(const zp_vec2* w, size_t n)
{
	float area = 0;
	for (size_t i = 0; i < n; ++i)
	{
		area += zp_cross2(w[i], w[(i + 1) % n]);
	}
	return area;
}

/* Made metal: graded across the part along the key light, with one bright edge where the light catches it. The light stays put
   as the part turns, which is what makes it read as lit rather than painted. */
static void draw_metal(zp_renderer* r, const zp_vec2* w, size_t n, zp_vec4 colour, bool outline, const zp_look* look)
{
	const zp_vec2 L = light();
	const zp_vec2 c = centroid_of(w, n);
	float lo = 0, hi = 0;
	for (size_t i = 0; i < n; ++i)
	{
		const float d = zp_dot2(zp_sub2(w[i], c), L);
		lo = zp_minf(lo, d);
		hi = zp_maxf(hi, d);
	}
	const zp_vec4 lit = finish(zp_ocs(colour.x * 1.45f, colour.y * 1.45f, colour.z * 1.45f, colour.w), look);
	const zp_vec4 dark = finish(zp_ocs(colour.x * 0.50f, colour.y * 0.50f, colour.z * 0.55f, colour.w), look);
	const zp_fill fill = zp_fill_linear(zp_add2(c, zp_mul2(L, hi)), lit, zp_add2(c, zp_mul2(L, lo)), dark);
	zp_renderer_poly(r, w, n, fill, outline ? finish(rim_of(colour), look) : zp_v4(0, 0, 0, 0),
	                 outline ? kOutlinePx : 0.0f, false);

	if ((hi - lo) * zp_renderer_scale(r) < kGlintMinPx)
	{
		return;
	}
	/* The edge whose outward normal looks most into the light. */
	const float area = signed_area(w, n);
	float best = 0.35f;
	int32_t edge = -1;
	for (size_t i = 0; i < n; ++i)
	{
		const zp_vec2 e = zp_sub2(w[(i + 1) % n], w[i]);
		if (zp_length_sq2(e) < 1e-6f)
		{
			continue;
		}
		zp_vec2 nn = zp_normalize2(zp_v2(e.y, -e.x));
		if (area < 0)
		{
			nn = zp_neg2(nn);
		}
		const float facing = zp_dot2(nn, L);
		if (facing > best)
		{
			best = facing;
			edge = (int32_t)i;
		}
	}
	if (edge < 0)
	{
		return;
	}
	const zp_vec2 a = w[(size_t)edge], b = w[((size_t)edge + 1) % n];
	const zp_vec4 glint = finish(zp_v4(1.0f, 1.0f, 0.95f, 0.75f * colour.w), look);
	zp_renderer_line(r, zp_lerp2(a, b, 0.18f), zp_lerp2(a, b, 0.82f), 1.5f, glint);
}

static void draw_glow_part(zp_renderer* r, const zp_vec2* w, size_t n, zp_vec4 colour, bool outline,
                           const zp_look* look)
{
	const zp_vec2 c = centroid_of(w, n);
	float reach = 0;
	for (size_t i = 0; i < n; ++i)
	{
		reach = zp_maxf(reach, zp_length2(zp_sub2(w[i], c)));
	}
	const zp_vec4 core = finish(zp_mix(colour, zp_v4(1, 1, 1, colour.w), 0.65f), look);
	const zp_vec4 rim = finish(colour, look);
	zp_renderer_poly(r, w, n, zp_fill_radial(c, reach, core, rim),
	                 outline ? finish(rim_of(colour), look) : zp_v4(0, 0, 0, 0), outline ? kOutlinePx : 0.0f, false);
}

/* Natural: a fan of facets from the centre, each turned toward or away from the light by its own edge and stepped to one of
   four tones. No highlight, ever. */
static void draw_rock_part(zp_renderer* r, const zp_vec2* w, size_t n, zp_vec4 stone, const zp_look* look)
{
	const zp_vec2 L = light();
	const zp_vec2 c = centroid_of(w, n);
	const float area = signed_area(w, n);
	for (size_t i = 0; i < n; ++i)
	{
		const zp_vec2 a = w[i], b = w[(i + 1) % n];
		zp_vec2 nn = zp_normalize2(zp_v2(b.y - a.y, a.x - b.x));
		if (area < 0)
		{
			nn = zp_neg2(nn);
		}
		const float facing = zp_dot2(nn, L) * 0.5f + 0.5f;
		const float tone = 0.62f + floorf(facing * 3.999f) * 0.16f;
		const zp_vec2 tri[3] = {c, a, b};
		zp_renderer_poly(r, tri, 3,
		                 zp_fill_solid(finish(zp_ocs(stone.x * tone, stone.y * tone, stone.z * tone, 1.0f), look)),
		                 zp_v4(0, 0, 0, 0), 0, false);
	}
	zp_renderer_poly(r, w, n, zp_fill_solid(zp_v4(0, 0, 0, 0)),
	                 finish(zp_ocs(stone.x * 0.35f, stone.y * 0.35f, stone.z * 0.35f, 1.0f), look), kOutlinePx, false);
}

void zp_draw_figure(zp_renderer* r, const zp_figure* s, zp_vec2 pos, float angle, zp_vec2 scale, const zp_look* look)
{
	const float c = cosf(angle), sn = sinf(angle);
	for (uint8_t k = 0; k < s->count; ++k)
	{
		const zp_part* part = &s->parts[k];
		zp_vec2 w[ZP_FIG_PTS];
		for (uint8_t i = 0; i < part->count; ++i)
		{
			const zp_vec2 p = part->pts[i];
			const zp_vec2 q = zp_v2(p.x * scale.x, p.y * scale.y);
			w[i] = zp_v2(pos.x + q.x * c - q.y * sn, pos.y + q.x * sn + q.y * c);
		}
		const zp_vec4 colour = part->accent ? look->accent : part->colour;
		switch (part->shade)
		{
		case ZP_SHADE_METAL: draw_metal(r, w, part->count, colour, part->outline, look); break;
		case ZP_SHADE_GLOW: draw_glow_part(r, w, part->count, colour, part->outline, look); break;
		case ZP_SHADE_ROCK: draw_rock_part(r, w, part->count, look->rock, look); break;
		default:
			zp_renderer_poly(r, w, part->count, zp_fill_solid(finish(colour, look)),
			                 part->outline ? finish(rim_of(colour), look) : zp_v4(0, 0, 0, 0),
			                 part->outline ? kOutlinePx : 0.0f, false);
			break;
		}
	}
}

/* ---- Ship ------------------------------------------------------------------------------------------------------------ */

/* The lathe: radius along the hull's long axis, nose first. */
static const float kHull[8][2] = {{2.05f, 0.03f},  {1.72f, 0.20f},  {1.30f, 0.36f},  {0.60f, 0.47f},
                                  {-0.10f, 0.50f}, {-0.72f, 0.48f}, {-1.10f, 0.44f}, {-1.42f, 0.38f}};
enum
{
	kHullRings = 8,
	kHullSamples = 15
};

static float hull_radius(float y)
{
	if (y >= kHull[0][0])
	{
		return kHull[0][1];
	}
	for (int i = 0; i + 1 < kHullRings; ++i)
	{
		if (y >= kHull[i + 1][0])
		{
			const float t = (kHull[i][0] - y) / (kHull[i][0] - kHull[i + 1][0]);
			return zp_lerpf(kHull[i][1], kHull[i + 1][1], t);
		}
	}
	return kHull[kHullRings - 1][1];
}

/* The fins grow out of the hull from its waist to its tail. */
static float fin_reach(float y)
{
	return powf(zp_saturatef((0.35f - y) / 1.75f), 1.7f) * 0.92f;
}

typedef struct fin
{
	float across, toward;
} fin;

typedef struct ship_frame
{
	float c, s, scale;
	zp_vec2 pos;
} ship_frame;

static zp_vec2 ship_world(const ship_frame* f, float x, float y)
{
	x *= f->scale;
	y *= f->scale;
	return zp_v2(f->pos.x + x * f->c - y * f->s, f->pos.y + x * f->s + y * f->c);
}

/* A fin is a blade at its own angle round the hull. Seen side on it spans its whole reach; turned toward the camera it shrinks
   onto the hull. */
static void draw_fin(zp_renderer* r, const ship_frame* f, fin fn, float bottom, const zp_look* look)
{
	if (fabsf(fn.across) < 0.06f)
	{
		return;
	}
	enum
	{
		kFinSections = 7
	};
	zp_vec2 blade[kFinSections * 2];
	for (int i = 0; i < kFinSections; ++i)
	{
		const float y = zp_lerpf(0.35f, bottom, (float)i / (float)(kFinSections - 1));
		const float root = hull_radius(y) * fn.across;
		const float tip = (hull_radius(y) + fin_reach(y)) * fn.across;
		blade[i] = ship_world(f, root, y);
		blade[kFinSections * 2 - 1 - i] = ship_world(f, tip, y);
	}
	/* A fin turned toward the camera faces the light more. */
	const float tone = 0.75f + 0.45f * zp_saturatef(0.5f - fn.toward * 0.5f);
	const zp_vec3 fin_base = zp_v3(0.30f, 0.48f, 0.86f);
	draw_metal(r, blade, kFinSections * 2, zp_from_v3(zp_mul3(fin_base, tone), 1.0f), true, look);
}

void zp_draw_ship(zp_renderer* r, zp_vec2 pos, float angle, float roll, float scale, float heat, const zp_look* look)
{
	ship_frame f;
	f.c = cosf(angle);
	f.s = sinf(angle);
	f.scale = scale;
	f.pos = pos;
	const float top = kHull[0][0], bottom = kHull[kHullRings - 1][0];

	zp_vec2 hull[kHullSamples * 2];
	for (int i = 0; i < kHullSamples; ++i)
	{
		const float y = zp_lerpf(top, bottom, (float)i / (float)(kHullSamples - 1));
		const float rad = hull_radius(y);
		hull[i] = ship_world(&f, rad, y);
		hull[kHullSamples * 2 - 1 - i] = ship_world(&f, -rad, y);
	}

	fin fins[3];
	for (int k = 0; k < 3; ++k)
	{
		const float a = roll + ZP_TAU * (float)k / 3.0f;
		fins[k].across = cosf(a);
		fins[k].toward = sinf(a);
	}
	for (int k = 0; k < 3; ++k)
	{
		if (fins[k].toward > 0.0f)
		{
			draw_fin(r, &f, fins[k], bottom, look);
		}
	}

	/* A lathe is round: it is lit across its width, brightest down the side that faces the light, with a highlight running its
	   length. */
	const zp_vec2 across = zp_v2(f.c, f.s);
	const float side = zp_dot2(across, light()) >= 0.0f ? 1.0f : -1.0f;
	const zp_vec2 waist = ship_world(&f, 0.0f, 0.2f);
	const zp_vec3 metal = zp_v3(0.62f, 0.74f, 0.90f);
	const zp_fill sheen = zp_fill_linear(zp_add2(waist, zp_mul2(across, 0.5f * scale * side)),
	                                     finish(zp_ocs3(zp_mul3(metal, 1.35f), 1.0f), look),
	                                     zp_sub2(waist, zp_mul2(across, 0.5f * scale * side)),
	                                     finish(zp_ocs3(zp_mul3(metal, 0.48f), 1.0f), look));
	zp_renderer_poly(r, hull, kHullSamples * 2, sheen, finish(rim_of(zp_from_v3(metal, 1.0f)), look), kOutlinePx,
	                 false);
	zp_renderer_line(r, ship_world(&f, 0.22f * side, 1.35f), ship_world(&f, 0.30f * side, -0.95f),
	                 zp_maxf(1.5f, 0.09f * scale * zp_renderer_scale(r)), finish(zp_v4(1.0f, 1.0f, 1.0f, 0.65f), look));
	for (int k = 0; k < 3; ++k)
	{
		if (fins[k].toward <= 0.0f)
		{
			draw_fin(r, &f, fins[k], bottom, look);
		}
	}

	/* The engine mouth is the one hot part of the hull. */
	const zp_vec2 mouth = ship_world(&f, 0.0f, bottom - 0.04f);
	const float h = zp_saturatef(heat);
	zp_renderer_glow(r, mouth, (0.45f + 0.55f * h) * scale,
	                 finish(zp_hot(zp_mul3(zp_v3(1.1f, 1.9f, 2.9f), 0.6f + h), 1.0f), look));
	const zp_vec2 nozzle[4] = {ship_world(&f, -0.30f, bottom + 0.02f), ship_world(&f, 0.30f, bottom + 0.02f),
	                           ship_world(&f, 0.24f, bottom - 0.10f), ship_world(&f, -0.24f, bottom - 0.10f)};
	zp_renderer_poly(r, nozzle, 4,
	                 zp_fill_solid(finish(zp_hot(zp_mul3(zp_v3(0.9f, 1.6f, 2.6f), 0.5f + h), 1.0f), look)),
	                 zp_v4(0, 0, 0, 0), 0, false);
}

/* ---- Orb ------------------------------------------------------------------------------------------------------------- */

void zp_draw_orb(zp_renderer* r, zp_vec2 pos, float spin, float glow)
{
	const float g = zp_saturatef(glow);
	zp_vec2 w[16];
	for (int i = 0; i < 16; ++i)
	{
		const float a = ZP_TAU * (float)i / 16.0f;
		w[i] = zp_add2(pos, zp_v2(cosf(a) * 1.30f, sinf(a) * 1.30f));
	}
	const zp_vec4 rim = zp_ocs(0.42f + 0.25f * g, 0.16f, 0.62f + 0.2f * g, 1.0f);
	const zp_vec4 core = zp_ocs(0.95f, 0.70f + 0.2f * g, 1.0f, 1.0f);
	zp_renderer_poly(r, w, 16, zp_fill_radial(zp_add2(pos, zp_v2(-0.35f, 0.40f)), 1.6f, core, rim), rim_of(rim),
	                 kOutlinePx, false);

	/* The equator band, tipped by the spin, with marks that roll round it. */
	const float tilt = spin * 0.35f;
	const zp_vec2 ax = zp_from_angle(tilt), ay = zp_perp2(ax);
	const zp_vec2 band[4] = {zp_add2(zp_add2(pos, zp_mul2(ax, -1.32f)), zp_mul2(ay, -0.14f)),
	                         zp_add2(zp_add2(pos, zp_mul2(ax, 1.32f)), zp_mul2(ay, -0.14f)),
	                         zp_add2(zp_add2(pos, zp_mul2(ax, 1.32f)), zp_mul2(ay, 0.14f)),
	                         zp_add2(zp_add2(pos, zp_mul2(ax, -1.32f)), zp_mul2(ay, 0.14f))};
	zp_renderer_poly(r, band, 4, zp_fill_solid(zp_ocs(0.55f + 0.3f * g, 0.25f, 0.85f, 1.0f)), zp_v4(0, 0, 0, 0), 0,
	                 false);
	for (int i = 0; i < 6; ++i)
	{
		const float lon = spin + ZP_TAU * (float)i / 6.0f;
		if (cosf(lon) <= 0.15f)
		{
			continue;
		}
		const zp_vec2 at = zp_add2(pos, zp_mul2(ax, sinf(lon) * 1.22f));
		const float wide = 0.10f + 0.10f * cosf(lon);
		const zp_vec2 mark[4] = {zp_add2(zp_add2(at, zp_mul2(ax, -wide)), zp_mul2(ay, -0.12f)),
		                         zp_add2(zp_add2(at, zp_mul2(ax, wide)), zp_mul2(ay, -0.12f)),
		                         zp_add2(zp_add2(at, zp_mul2(ax, wide)), zp_mul2(ay, 0.12f)),
		                         zp_add2(zp_add2(at, zp_mul2(ax, -wide)), zp_mul2(ay, 0.12f))};
		zp_renderer_poly(r, mark, 4, zp_fill_solid(zp_ocs(1.0f, 0.85f, 1.0f, 1.0f)), zp_v4(0, 0, 0, 0), 0, false);
	}
}

/* ---- Shapes --------------------------------------------------------------------------------------------------------- */

/* Appends a part of n points. */
static void add_part(zp_figure* f, const zp_vec2* pts, size_t n, zp_vec3 colour, zp_shade shade, bool accent,
                     bool outline)
{
	LD_CHECK(f->count < ZP_FIG_PARTS && n <= ZP_FIG_PTS);
	zp_part* p = &f->parts[f->count++];
	memset(p, 0, sizeof *p);
	memcpy(p->pts, pts, n * sizeof(zp_vec2));
	p->count = (uint8_t)n;
	p->colour = zp_from_v3(colour, 1.0f);
	p->shade = (uint8_t)shade;
	p->accent = accent;
	p->outline = outline;
}

static void add_metal(zp_figure* f, const zp_vec2* pts, size_t n, zp_vec3 colour)
{
	add_part(f, pts, n, colour, ZP_SHADE_METAL, false, true);
}

static size_t regular_poly(zp_vec2* out, int sides, float radius, float phase)
{
	for (int i = 0; i < sides; ++i)
	{
		const float a = phase + ZP_TAU * (float)i / (float)sides;
		out[i] = zp_v2(cosf(a) * radius, sinf(a) * radius);
	}
	return (size_t)sides;
}

static size_t box_pts(zp_vec2* out, float x0, float y0, float x1, float y1)
{
	out[0] = zp_v2(x0, y0);
	out[1] = zp_v2(x1, y0);
	out[2] = zp_v2(x1, y1);
	out[3] = zp_v2(x0, y1);
	return 4;
}

zp_figure zp_build_pedestal(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	const zp_vec3 c = zp_v3(0.24f, 0.27f, 0.38f);
	const zp_vec2 a[4] = {zp_v2(-1.70f, -1.60f), zp_v2(1.70f, -1.60f), zp_v2(1.20f, -0.25f), zp_v2(-1.20f, -0.25f)};
	add_metal(&s, a, 4, c);
	const zp_vec2 b[4] = {zp_v2(-1.10f, -0.30f), zp_v2(1.10f, -0.30f), zp_v2(0.85f, 0.45f), zp_v2(-0.85f, 0.45f)};
	add_metal(&s, b, 4, zp_mul3(c, 1.35f));
	return s;
}

/* A tank box on legs, stencilled FUEL by the game. */
zp_figure zp_build_fuel_cell(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	const zp_vec3 trim = zp_v3(0.12f, 0.30f, 0.24f);
	const zp_vec2 a[4] = {zp_v2(-1.02f, -1.35f), zp_v2(-0.72f, -1.35f), zp_v2(-0.62f, -0.35f), zp_v2(-0.92f, -0.35f)};
	add_metal(&s, a, 4, trim);
	const zp_vec2 b[4] = {zp_v2(0.72f, -1.35f), zp_v2(1.02f, -1.35f), zp_v2(0.92f, -0.35f), zp_v2(0.62f, -0.35f)};
	add_metal(&s, b, 4, trim);
	zp_vec2 box[4];
	box_pts(box, -1.15f, -0.35f, 1.15f, 1.05f);
	add_metal(&s, box, 4, zp_v3(0.18f, 0.46f, 0.34f));
	box_pts(box, -1.30f, 0.98f, 1.30f, 1.20f);
	add_part(&s, box, 4, zp_v3(0.3f, 1.0f, 0.6f), ZP_SHADE_FLAT, true, true);
	return s;
}

/* A mounting plate sunk into the rock and the socket the barrel swings in. */
zp_figure zp_build_turret_base(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	const zp_vec3 c = zp_v3(0.36f, 0.27f, 0.36f);
	const zp_vec2 a[4] = {zp_v2(-2.40f, -1.60f), zp_v2(2.40f, -1.60f), zp_v2(1.85f, 0.35f), zp_v2(-1.85f, 0.35f)};
	add_metal(&s, a, 4, c);
	zp_vec2 ring[8];
	regular_poly(ring, 8, 1.10f, ZP_PI / 8.0f);
	for (int i = 0; i < 8; ++i)
	{
		ring[i].y += 0.50f;
	}
	add_metal(&s, ring, 8, zp_mul3(c, 1.3f));
	zp_vec2 box[4];
	box_pts(box, -0.30f, 0.20f, 0.30f, 0.70f);
	add_part(&s, box, 4, zp_v3(1, 0.3f, 0.3f), ZP_SHADE_GLOW, true, true);
	return s;
}

zp_figure zp_build_turret_barrel(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	const zp_vec3 c = zp_v3(0.60f, 0.30f, 0.36f);
	const zp_vec2 a[4] = {zp_v2(-0.34f, -0.30f), zp_v2(0.34f, -0.30f), zp_v2(0.26f, 2.70f), zp_v2(-0.26f, 2.70f)};
	add_metal(&s, a, 4, c);
	zp_vec2 box[4];
	box_pts(box, -0.44f, 2.45f, 0.44f, 2.85f);
	add_metal(&s, box, 4, zp_mul3(c, 1.25f));
	return s;
}

/* A dome on a base with a chimney. */
zp_figure zp_build_factory(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	const zp_vec3 c = zp_v3(0.34f, 0.29f, 0.42f);
	zp_vec2 box[4];
	box_pts(box, 0.95f, 1.20f, 2.05f, 4.60f);
	add_metal(&s, box, 4, zp_mul3(c, 1.1f));
	box_pts(box, 0.68f, 4.45f, 2.32f, 5.10f);
	add_metal(&s, box, 4, zp_v3(0.62f, 0.42f, 0.30f));
	const zp_vec2 base[4] = {zp_v2(-4.20f, -3.60f), zp_v2(4.20f, -3.60f), zp_v2(3.10f, -1.70f), zp_v2(-3.10f, -1.70f)};
	add_metal(&s, base, 4, c);
	zp_vec2 dome[10];
	regular_poly(dome, 10, 2.05f, ZP_PI / 10.0f);
	add_metal(&s, dome, 10, zp_mul3(c, 0.85f));
	return s;
}

zp_figure zp_build_factory_core(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	zp_vec2 p[14];
	regular_poly(p, 14, 1.75f, 0.0f);
	add_part(&s, p, 14, zp_v3(1, 0.6f, 0.2f), ZP_SHADE_GLOW, true, true);
	return s;
}

/* A spiked drum: long spikes so the silhouette says "do not touch", and a hot core the game pulses on the fuse. */
zp_figure zp_build_mine(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	zp_vec2 star[16];
	const int pts = 8;
	for (int i = 0; i < pts * 2; ++i)
	{
		const float a = ZP_TAU * (float)i / (float)(pts * 2) + 0.11f;
		const float rad = (i & 1) ? 0.62f : 1.45f;
		star[i] = zp_v2(cosf(a) * rad, sinf(a) * rad);
	}
	add_metal(&s, star, 16, zp_v3(0.52f, 0.42f, 0.26f));
	zp_vec2 core[6];
	regular_poly(core, 6, 0.55f, 0.0f);
	add_part(&s, core, 6, zp_v3(1, 0.7f, 0.2f), ZP_SHADE_GLOW, true, true);
	return s;
}

/* A forward swept dart: the nose says which way it has committed. */
zp_figure zp_build_drone(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	const zp_vec2 body[8] = {zp_v2(0.0f, 1.70f),  zp_v2(-0.62f, 0.35f), zp_v2(-1.45f, -0.75f), zp_v2(-0.40f, -0.30f),
	                         zp_v2(0.0f, -0.85f), zp_v2(0.40f, -0.30f), zp_v2(1.45f, -0.75f),  zp_v2(0.62f, 0.35f)};
	add_metal(&s, body, 8, zp_v3(0.72f, 0.22f, 0.28f));
	zp_vec2 box[4];
	box_pts(box, -0.16f, -0.55f, 0.16f, 0.95f);
	add_part(&s, box, 4, zp_v3(0.28f, 0.10f, 0.14f), ZP_SHADE_FLAT, false, true);
	zp_vec2 tri[3];
	regular_poly(tri, 3, 0.36f, ZP_PI * 0.5f);
	add_part(&s, tri, 3, zp_v3(1, 0.4f, 0.3f), ZP_SHADE_GLOW, true, true);
	return s;
}

zp_figure zp_build_well_ring(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	zp_vec2 ring[18];
	const int n = 9;
	for (int i = 0; i < n * 2; ++i)
	{
		const float a = ZP_TAU * (float)i / (float)(n * 2);
		const float rad = (i & 1) ? 2.15f : 3.40f;
		ring[i] = zp_v2(cosf(a) * rad, sinf(a) * rad);
	}
	add_metal(&s, ring, 18, zp_v3(0.26f, 0.24f, 0.42f));
	return s;
}

zp_figure zp_build_well_core(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	zp_vec2 p[5];
	regular_poly(p, 5, 1.30f, 0.31f);
	add_part(&s, p, 5, zp_v3(0.8f, 0.7f, 1.0f), ZP_SHADE_GLOW, true, true);
	return s;
}

/* A cut gem; the game squeezes it across as it turns, like a spinning coin. */
zp_figure zp_build_relic(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	const zp_vec2 gem[5] = {zp_v2(0.0f, 1.0f), zp_v2(-0.72f, 0.25f), zp_v2(-0.45f, -0.80f), zp_v2(0.45f, -0.80f),
	                        zp_v2(0.72f, 0.25f)};
	add_part(&s, gem, 5, zp_v3(1.0f, 0.78f, 0.25f), ZP_SHADE_GLOW, true, true);
	const zp_vec2 glint[4] = {zp_v2(0.0f, 1.0f), zp_v2(-0.30f, 0.25f), zp_v2(0.0f, -0.80f), zp_v2(0.30f, 0.25f)};
	add_part(&s, glint, 4, zp_v3(1.0f, 0.95f, 0.7f), ZP_SHADE_FLAT, false, false);
	return s;
}

/* Volatile things are round and banded; inert things are flat sided. The player has to read which will move and which will go
   off without a legend. */
zp_figure zp_build_tank(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	zp_vec2 outer[9], inner[9];
	regular_poly(outer, 9, 1.0f, 0.15f);
	add_metal(&s, outer, 9, zp_v3(0.66f, 0.40f, 0.16f));
	regular_poly(inner, 9, 0.62f, 0.15f);
	add_metal(&s, inner, 9, zp_v3(0.36f, 0.26f, 0.18f));
	zp_vec2 box[4];
	box_pts(box, -1.0f, -0.28f, 1.0f, 0.28f);
	add_part(&s, box, 4, zp_v3(1, 0.55f, 0.1f), ZP_SHADE_GLOW, true, true);
	return s;
}

zp_figure zp_build_crate(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	const zp_vec3 c = zp_v3(0.32f, 0.37f, 0.48f);
	zp_vec2 box[4];
	box_pts(box, -1.0f, -1.0f, 1.0f, 1.0f);
	add_metal(&s, box, 4, c);
	const zp_vec2 brace[4] = {zp_v2(-0.86f, -0.62f), zp_v2(-0.62f, -0.86f), zp_v2(0.86f, 0.62f), zp_v2(0.62f, 0.86f)};
	add_part(&s, brace, 4, zp_mul3(c, 1.5f), ZP_SHADE_FLAT, false, false);
	box_pts(box, -1.0f, -0.16f, 1.0f, 0.16f);
	add_metal(&s, box, 4, zp_v3(0.55f, 0.75f, 1.0f));
	return s;
}

/* Rock, so it gets the cave's own vocabulary: irregular, faceted, in the planet's stone. A falling boulder is built the way the
   walls are built. */
zp_figure zp_build_boulder(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	zp_vec2 pts[13];
	const int seg = 13;
	for (int i = 0; i < seg; ++i)
	{
		const float a = ZP_TAU * (float)i / (float)seg;
		const float n = zp_fbm(cosf(a) * 1.9f + 4.0f, sinf(a) * 1.9f, 3, 8123u);
		const float rad = 0.80f + n * 0.42f;
		pts[i] = zp_v2(cosf(a) * rad, sinf(a) * rad);
	}
	add_part(&s, pts, 13, zp_v3(1, 1, 1), ZP_SHADE_ROCK, false, false);
	return s;
}

zp_figure zp_build_slab(void)
{
	zp_figure s;
	memset(&s, 0, sizeof s);
	zp_vec2 box[4];
	box_pts(box, -1.0f, -1.0f, 1.0f, 1.0f);
	add_metal(&s, box, 4, zp_v3(0.28f, 0.32f, 0.40f));
	return s;
}
