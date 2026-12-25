/* zpilot - the planet slice. The rock and each of the bore's bands are cut from the same grid by the same marching squares, and a
   point where the field crosses a cell edge has one name and one position whichever piece asks for it, so they meet with no seam. */
#include "terrain.h"

#include <string.h>

#include "figures.h"

/* Depths at which the bore steps down, wall first. */
static const float kBoreLevel[ZP_BORE_LEVELS] = {0.0f, 1.8f, 4.0f, 6.8f, 10.0f, 14.0f, 19.0f};
/* Facets stop this far inside the cut, in field units, so a darker rim runs along every edge like the lip of a sawn block. */
static const float kFacetInset = 0.9f;
static const float kFacetPitch = 5.0f;
static const float kFacetJitter = 1.6f;
enum
{
	kRunSegments = 24,
	/* Lamps that pool their light over the bore; each costs a redraw of the cave around it. */
	kBorePools = 4,
	kPoolSides = 16,
	kStarCount = 640,
	kNebulaCount = 12
};
static const float kSkirt = 20.0f; /* the planet's thickness, seen against the sky */
static const zp_vec3 kSpace = {0.01f, 0.01f, 0.035f};
/* Each nebula band inside the last, as a share of its size. */
static const float kNebulaBand[3] = {1.0f, 0.68f, 0.40f};
/* How far each facet turns from the face, as a share of its stratum's tone. */
static const float kFacetTone[4] = {0.84f, 0.94f, 1.04f, 1.14f};

/* Each star system has its own stone, bore and sky, so a row of planets reads as one place. Four tones of stone each. */
static const zp_vec3 kStrata[5][4] = {
	{{0.36f, 0.27f, 0.20f}, {0.46f, 0.35f, 0.24f}, {0.29f, 0.23f, 0.19f}, {0.53f, 0.42f, 0.30f}},
	{{0.28f, 0.30f, 0.35f}, {0.36f, 0.38f, 0.43f}, {0.23f, 0.25f, 0.30f}, {0.43f, 0.43f, 0.45f}},
	{{0.40f, 0.22f, 0.17f}, {0.50f, 0.30f, 0.22f}, {0.31f, 0.19f, 0.16f}, {0.57f, 0.38f, 0.26f}},
	{{0.32f, 0.32f, 0.22f}, {0.40f, 0.40f, 0.27f}, {0.26f, 0.26f, 0.19f}, {0.47f, 0.45f, 0.30f}},
	{{0.30f, 0.25f, 0.34f}, {0.38f, 0.31f, 0.42f}, {0.24f, 0.20f, 0.28f}, {0.45f, 0.37f, 0.46f}},
};
/* Hue, saturation and value of the bore at its wall. */
static const zp_vec3 kBore[5] = {{0.555f, 0.72f, 0.66f},
                                 {0.47f, 0.70f, 0.60f},
                                 {0.60f, 0.66f, 0.66f},
                                 {0.51f, 0.62f, 0.60f},
                                 {0.68f, 0.56f, 0.62f}};
static const zp_vec3 kHorizon[5] = {{0.60f, 0.22f, 0.42f},
                                    {0.20f, 0.42f, 0.50f},
                                    {0.66f, 0.36f, 0.20f},
                                    {0.30f, 0.48f, 0.30f},
                                    {0.48f, 0.24f, 0.60f}};
/* The hue its nebulae are drawn round. */
static const float kNebulaHue[5] = {0.80f, 0.58f, 0.97f, 0.47f, 0.72f};

/* A sampled field: the names of its points are its cell corners and the crossings on its edges. */
typedef struct zp_grid
{
	const float* v;
	int32_t nx, ny;
	zp_vec2 origin;
	float cell;
} zp_grid;

typedef struct zp_gridpt
{
	int32_t id;
	zp_vec2 p;
	uint8_t sides; /* a bit for each side of the cell the point lies on */
} zp_gridpt;

/* The part of one cell where the field is positive: one ring, or two lobes of a saddle whose lobes do not join. */
typedef struct zp_cell
{
	int32_t count;
	int32_t n[2];
	zp_gridpt pts[2][8];
} zp_cell;

typedef struct zp_build
{
	zp_terrain* t;
	dd_arena* arena;   /* the level's: what the slice keeps */
	dd_arena* scratch; /* what the build needs while it runs */
} zp_build;

static float grid_at(const zp_grid* g, int32_t x, int32_t y)
{
	return g->v[(size_t)y * (size_t)g->nx + (size_t)x];
}

static zp_vec2 grid_pos(const zp_grid* g, int32_t x, int32_t y)
{
	return zp_v2(g->origin.x + (float)x * g->cell, g->origin.y + (float)y * g->cell);
}

static zp_vec2 grid_cross_h(const zp_grid* g, int32_t x, int32_t y)
{
	const float a = grid_at(g, x, y), b = grid_at(g, x + 1, y);
	return zp_v2(g->origin.x + ((float)x + a / (a - b)) * g->cell, g->origin.y + (float)y * g->cell);
}

static zp_vec2 grid_cross_v(const zp_grid* g, int32_t x, int32_t y)
{
	const float a = grid_at(g, x, y), b = grid_at(g, x, y + 1);
	return zp_v2(g->origin.x + (float)x * g->cell, g->origin.y + ((float)y + a / (a - b)) * g->cell);
}

/* Corners, crossings on horizontal edges and crossings on vertical edges. */
static int32_t grid_id(const zp_grid* g, int32_t x, int32_t y, int32_t kind)
{
	return ((y * g->nx + x) * 3) + kind;
}

/* ---- Point lists in scratch ------------------------------------------------------------------------------------------ */

/* A refused push leaves the list as it was and the arena's failed flag set: the build and the draw test the flag before they
   use what a run of pushes made, rather than each push. */
static void vl_push(zp_list* l, dd_arena* a, zp_vec2 v)
{
	(void)zp_list_append(l, a, &v, sizeof v);
}

static zp_vec2 vl_at(const zp_list* l, size_t i)
{
	return ((const zp_vec2*)l->p)[i];
}

static void vl_copy(zp_list* dst, const zp_list* src, dd_arena* a)
{
	dst->len = 0;
	for (size_t i = 0; i < src->len; ++i)
	{
		vl_push(dst, a, vl_at(src, i));
	}
}

static void swap_lists(zp_list* a, zp_list* b)
{
	zp_list t = *a;
	*a = *b;
	*b = t;
}

/* ---- Pieces -------------------------------------------------------------------------------------------------------- */

static void pool_push(zp_build* b, zp_vec2 v)
{
	vl_push(&b->t->pts, b->arena, v);
}

/* A piece of pts - at least three points - appended to out, its points kept in the pool. */
static void emit_piece(zp_build* b, zp_list* out, const zp_list* pts)
{
	if (pts->len < 3)
	{
		return;
	}
	zp_piece piece;
	memset(&piece, 0, sizeof piece);
	piece.first = (uint32_t)b->t->pts.len;
	piece.count = (uint32_t)pts->len;
	for (size_t i = 0; i < pts->len; ++i)
	{
		pool_push(b, vl_at(pts, i));
	}
	piece.lo = piece.hi = vl_at(pts, 0);
	for (size_t i = 0; i < pts->len; ++i)
	{
		const zp_vec2 q = vl_at(pts, i);
		piece.lo = zp_v2(zp_minf(piece.lo.x, q.x), zp_minf(piece.lo.y, q.y));
		piece.hi = zp_v2(zp_maxf(piece.hi.x, q.x), zp_maxf(piece.hi.y, q.y));
	}
	piece.rect = pts->len == 4;
	for (size_t i = 0; i < pts->len && piece.rect; ++i)
	{
		const zp_vec2 a = vl_at(pts, i), c = vl_at(pts, (i + 1) % pts->len);
		piece.rect = a.x == c.x || a.y == c.y;
	}
	(void)zp_list_append(out, b->arena, &piece,
	                     sizeof piece); /* a refusal is the arena's failed flag, tested by the build */
}

/* The points of one cell, as its own lists, for a cell's rings. */
static void cell_pieces(const zp_grid* g, int32_t x, int32_t y, zp_cell* out)
{
	const int32_t cx[4] = {x, x + 1, x + 1, x}, cy[4] = {y, y, y + 1, y + 1};
	float v[4];
	bool in[4];
	int32_t count = 0;
	memset(out, 0, sizeof *out);
	for (int32_t k = 0; k < 4; ++k)
	{
		v[k] = grid_at(g, cx[k], cy[k]);
		in[k] = v[k] > 0.0f;
		count += in[k];
	}
	if (count == 0)
	{
		return;
	}

	zp_gridpt corner[4];
	for (int32_t k = 0; k < 4; ++k)
	{
		corner[k].id = grid_id(g, cx[k], cy[k], 0);
		corner[k].p = grid_pos(g, cx[k], cy[k]);
		corner[k].sides = (uint8_t)((1 << k) | (1 << ((k + 3) & 3)));
	}
	zp_gridpt cross[4];
	cross[0].id = grid_id(g, x, y, 1);
	cross[0].p = grid_cross_h(g, x, y);
	cross[0].sides = 1;
	cross[1].id = grid_id(g, x + 1, y, 2);
	cross[1].p = grid_cross_v(g, x + 1, y);
	cross[1].sides = 2;
	cross[2].id = grid_id(g, x, y + 1, 1);
	cross[2].p = grid_cross_h(g, x, y + 1);
	cross[2].sides = 4;
	cross[3].id = grid_id(g, x, y, 2);
	cross[3].p = grid_cross_v(g, x, y);
	cross[3].sides = 8;

	/* A saddle's positive corners join through the cell when the bilinear surface's saddle point, (v0 v2 - v1 v3) /
	   (v0 + v2 - v1 - v3), is positive: the asymptotic decider, which is what zp_field_sample's interpolation does.
	   The centre's value is not enough - it can be rock while the saddle point between the lobes is open. With the
	   in pair positive and the out pair negative, the saddle point is positive when the in pair's product exceeds the
	   out pair's. */
	const bool saddle = in[0] == in[2] && in[1] == in[3] && in[0] != in[1];
	const float in_product = in[0] ? v[0] * v[2] : v[1] * v[3];
	const float out_product = in[0] ? v[1] * v[3] : v[0] * v[2];
	if (saddle && in_product <= out_product)
	{
		for (int32_t k = 0; k < 4; ++k)
		{
			if (!in[k])
			{
				continue;
			}
			zp_gridpt* lobe = out->pts[out->count];
			lobe[0] = corner[k];
			lobe[1] = cross[k];
			lobe[2] = cross[(k + 3) & 3];
			out->n[out->count] = 3;
			++out->count;
		}
		return;
	}
	zp_gridpt* ring = out->pts[0];
	int32_t n = 0;
	for (int32_t k = 0; k < 4; ++k)
	{
		if (in[k])
		{
			ring[n++] = corner[k];
		}
		if (in[k] != in[(k + 1) & 3])
		{
			ring[n++] = cross[k];
		}
	}
	if (n >= 3)
	{
		out->n[0] = n;
		out->count = 1;
	}
}

/* Where a ring runs along the vertical line x: the index of the first of two consecutive points on it, going up if up, or -1. */
static int32_t side_edge(const zp_list* ring, float x, bool up)
{
	const size_t n = ring->len;
	for (size_t i = 0; i < n; ++i)
	{
		const zp_vec2 a = vl_at(ring, i), b = vl_at(ring, (i + 1) % n);
		if (a.x == x && b.x == x && (up ? a.y < b.y : a.y > b.y))
		{
			return (int32_t)i;
		}
	}
	return -1;
}

static float turn(zp_vec2 a, zp_vec2 b, zp_vec2 c)
{
	return zp_cross2(zp_sub2(b, a), zp_sub2(c, b));
}

/* Joins two convex rings that share a vertical side, left running up it and right down it, when the result is still convex.
   Corners the join leaves straight are dropped, so a run of whole cells stays four points. */
static bool merge_convex(const zp_list* left, const zp_list* right, float x, zp_list* out, dd_arena* scratch)
{
	const int32_t i = side_edge(left, x, true), j = side_edge(right, x, false);
	if (i < 0 || j < 0)
	{
		return false;
	}
	const size_t n = left->len, m = right->len;
	const zp_vec2 u = vl_at(left, (size_t)i), v = vl_at(left, ((size_t)i + 1) % n);
	const zp_vec2 rv = vl_at(right, (size_t)j), ru = vl_at(right, ((size_t)j + 1) % m);
	if (rv.x != v.x || rv.y != v.y || ru.x != u.x || ru.y != u.y)
	{
		return false;
	}
	const zp_vec2 before_u = vl_at(left, ((size_t)i + n - 1) % n), after_v = vl_at(left, ((size_t)i + 2) % n);
	const zp_vec2 after_u = vl_at(right, ((size_t)j + 2) % m), before_v = vl_at(right, ((size_t)j + m - 1) % m);
	const float turn_u = turn(before_u, u, after_u), turn_v = turn(before_v, v, after_v);
	const float slack = 1e-6f;
	if (turn_u < -slack || turn_v < -slack)
	{
		return false;
	}
	out->len = 0;
	/* From v round the left ring to u, then round the right ring back to v. */
	for (size_t k = 0; k < n; ++k)
	{
		if (k == 0 && turn_v <= slack)
		{
			continue;
		}
		if (k == n - 1 && turn_u <= slack)
		{
			continue;
		}
		vl_push(out, scratch, vl_at(left, ((size_t)i + 1 + k) % n));
	}
	for (size_t k = 2; k < m; ++k)
	{
		vl_push(out, scratch, vl_at(right, ((size_t)j + k) % m));
	}
	return out->len >= 3;
}

/* The positive region of the field, one strip per grid row, as convex pieces. Each cell's own piece is convex; neighbours are
   joined left to right for as long as the union stays convex, so a run of whole cells is one rectangle. False where an arena
   refuses. */
static bool trace_strips(zp_build* b, const zp_grid* g, zp_list* pieces, uint32_t* first)
{
	zp_list open = {0}, merged = {0}, ring[2] = {{0}, {0}};
	dd_arena* sc = b->scratch;
	for (int32_t y = 0; y + 1 < g->ny; ++y)
	{
		first[y] = (uint32_t)pieces->len;
		bool has_open = false;
		for (int32_t x = 0; x + 1 < g->nx; ++x)
		{
			zp_cell cell;
			cell_pieces(g, x, y, &cell);
			const int32_t count = cell.count;
			for (int32_t k = 0; k < count; ++k)
			{
				ring[k].len = 0;
				for (int32_t i = 0; i < cell.n[k]; ++i)
				{
					vl_push(&ring[k], sc, cell.pts[k][i].p);
				}
			}
			const float xl = grid_pos(g, x, y).x, xr = grid_pos(g, x + 1, y).x;
			bool joined = false;
			for (int32_t k = 0; k < count; ++k)
			{
				if (side_edge(&ring[k], xl, false) >= 0)
				{
					joined = true;
				}
			}
			if (has_open && !joined)
			{
				emit_piece(b, pieces, &open);
				has_open = false;
			}
			/* The piece on the left side joins first, before one that reaches the right takes its place as the open piece. */
			int32_t order[2] = {0, 1};
			if (count == 2 && side_edge(&ring[1], xl, false) >= 0)
			{
				order[0] = 1;
				order[1] = 0;
			}
			for (int32_t o = 0; o < count; ++o)
			{
				const int32_t k = order[o];
				zp_list* cur = &ring[k];
				if (has_open && side_edge(&ring[k], xl, false) >= 0)
				{
					if (merge_convex(&open, &ring[k], xl, &merged, sc))
					{
						cur = &merged;
					}
					else
					{
						emit_piece(b, pieces, &open);
					}
					has_open = false;
				}
				if (x + 2 < g->nx && side_edge(cur, xr, true) >= 0)
				{
					vl_copy(&open, cur, sc);
					has_open = true;
				}
				else
				{
					emit_piece(b, pieces, cur);
				}
			}
		}
		if (has_open)
		{
			emit_piece(b, pieces, &open);
		}
		if (sc->failed || b->arena->failed)
		{
			return false;
		}
	}
	first[g->ny - 1] = (uint32_t)pieces->len;
	return true;
}

/* ---- The boundary ----------------------------------------------------------------------------------------------------- */

/* Bilinear, the way Field::Sample reads its own grid. */
static float sample_grid(const float* v, const zp_grid* g, zp_vec2 p)
{
	const float gx = zp_clampf((p.x - g->origin.x) / g->cell, 0.0f, (float)g->nx - 1.001f);
	const float gy = zp_clampf((p.y - g->origin.y) / g->cell, 0.0f, (float)g->ny - 1.001f);
	const int32_t x0 = (int32_t)gx, y0 = (int32_t)gy;
	const float fx = gx - (float)x0, fy = gy - (float)y0;
	const float a = v[(size_t)y0 * (size_t)g->nx + (size_t)x0];
	const float b = v[(size_t)y0 * (size_t)g->nx + (size_t)(x0 + 1)];
	const float c = v[(size_t)(y0 + 1) * (size_t)g->nx + (size_t)x0];
	const float d = v[(size_t)(y0 + 1) * (size_t)g->nx + (size_t)(x0 + 1)];
	return zp_lerpf(zp_lerpf(a, b, fx), zp_lerpf(c, d, fx), fy);
}

typedef struct zp_trace
{
	zp_build* b;
	const zp_grid* g;
	const float* base;
	const zp_grid* base_grid;
	zp_list chain;
	zp_list cpts;
	zp_list rp;
	zp_vec2 lo, hi;
	float far;
	const zp_vec2* pos;
	const int32_t* next;
	uint8_t* seen;
} zp_trace;

static zp_vec2 outward(const zp_trace* tr, zp_vec2 p)
{
	const float dl = p.x - tr->lo.x, dr = tr->hi.x - p.x, db = p.y - tr->lo.y, dt = tr->hi.y - p.y;
	const float m = zp_minf(zp_minf(dl, dr), zp_minf(db, dt));
	if (m == dl)
	{
		return zp_v2(tr->lo.x - tr->far, p.y);
	}
	if (m == dr)
	{
		return zp_v2(tr->hi.x + tr->far, p.y);
	}
	if (m == db)
	{
		return zp_v2(p.x, tr->lo.y - tr->far);
	}
	return zp_v2(p.x, tr->hi.y + tr->far);
}

static int32_t box_side(const zp_trace* tr, zp_vec2 p)
{
	return p.x > tr->hi.x ? 0 : p.y < tr->lo.y ? 1 : p.x < tr->lo.x ? 2 : 3;
}

static void flush_run(zp_build* b, zp_trace* tr)
{
	if (tr->rp.len >= 2)
	{
		zp_run run;
		memset(&run, 0, sizeof run);
		run.first = (uint32_t)b->t->pts.len;
		run.count = (uint32_t)tr->rp.len;
		for (size_t i = 0; i < tr->rp.len; ++i)
		{
			pool_push(b, vl_at(&tr->rp, i));
		}
		run.lo = run.hi = vl_at(&tr->rp, 0);
		(void)zp_list_append(&b->t->surface, b->arena, &run, sizeof run); /* a refusal is tested by trace_boundary */
	}
	tr->rp.len = 0;
}

/* Each contour is closed by a detour far outside the map when it runs off it; its surface stretches are kept as runs. */
static void keep_contour(zp_build* b, zp_trace* tr, bool closed)
{
	if (tr->chain.len < 2)
	{
		return;
	}
	tr->cpts.len = 0;
	for (size_t i = 0; i < tr->chain.len; ++i)
	{
		vl_push(&tr->cpts, b->scratch, vl_at(&tr->chain, i));
	}
	if (!closed)
	{
		/* Out from the end, round a box well clear of the map, and back in to the start. The camera never leaves the map, so the
		   detour is never seen, and it crosses nothing: the contour is all inside the map. */
		const zp_vec2 out = outward(tr, vl_at(&tr->chain, tr->chain.len - 1));
		const zp_vec2 back = outward(tr, vl_at(&tr->chain, 0));
		vl_push(&tr->cpts, b->scratch, out);
		const zp_vec2 corners[4] = {zp_v2(tr->hi.x + tr->far, tr->lo.y - tr->far),
		                            zp_v2(tr->lo.x - tr->far, tr->lo.y - tr->far),
		                            zp_v2(tr->lo.x - tr->far, tr->hi.y + tr->far),
		                            zp_v2(tr->hi.x + tr->far, tr->hi.y + tr->far)};
		const int32_t back_side = box_side(tr, back);
		int32_t guard = 0;
		for (int32_t s = box_side(tr, out); s != back_side && guard < 4; s = (s + 1) & 3, ++guard)
		{
			vl_push(&tr->cpts, b->scratch, corners[s]);
		}
		vl_push(&tr->cpts, b->scratch, back);
	}
	zp_contour c;
	memset(&c, 0, sizeof c);
	c.lo = c.hi = vl_at(&tr->chain, 0);
	for (size_t i = 0; i < tr->chain.len; ++i)
	{
		const zp_vec2 p = vl_at(&tr->chain, i);
		c.lo = zp_v2(zp_minf(c.lo.x, p.x), zp_minf(c.lo.y, p.y));
		c.hi = zp_v2(zp_maxf(c.hi.x, p.x), zp_maxf(c.hi.y, p.y));
	}
	c.first = (uint32_t)b->t->pts.len;
	c.count = (uint32_t)tr->cpts.len;
	for (size_t i = 0; i < tr->cpts.len; ++i)
	{
		pool_push(b, vl_at(&tr->cpts, i));
	}
	(void)zp_list_append(&b->t->boundary, b->arena, &c, sizeof c); /* a refusal is tested by trace_boundary */

	/* Runs along the planet's edge against the sky, for its thickness. */
	tr->rp.len = 0;
	for (size_t i = 0; i < tr->chain.len; ++i)
	{
		const zp_vec2 p = vl_at(&tr->chain, i);
		const bool on_edge = fabsf(sample_grid(tr->base, tr->base_grid, p)) < 2.5f;
		if (!on_edge)
		{
			flush_run(b, tr);
			continue;
		}
		vl_push(&tr->rp, b->scratch, p);
		if (tr->rp.len > (size_t)kRunSegments)
		{
			const zp_vec2 last = vl_at(&tr->rp, tr->rp.len - 1);
			flush_run(b, tr);
			vl_push(&tr->rp, b->scratch, last);
		}
	}
	flush_run(b, tr);
}

/* Follows the contour from start until it closes or runs into a chain already seen. */
static void follow(zp_build* b, zp_trace* tr, int32_t start)
{
	tr->chain.len = 0;
	int32_t at = start;
	while (at >= 0 && !tr->seen[at])
	{
		tr->seen[at] = 1;
		vl_push(&tr->chain, b->scratch, tr->pos[at]);
		at = tr->next[at];
	}
	const bool closed = at == start;
	if (!closed && at >= 0)
	{
		vl_push(&tr->chain, b->scratch, tr->pos[at]);
	}
	keep_contour(b, tr, closed);
}

/* The zero contour of the field, rock on its left: whole loops, and the open chains that run off the edge of the map. False
   where an arena refuses. */
static bool trace_boundary(zp_build* b, const zp_grid* g, const float* base)
{
	dd_arena* sc = b->scratch;
	const size_t ids = (size_t)g->nx * (size_t)g->ny * 3;
	int32_t* next = dd_arena_array(sc, ids, sizeof(int32_t), 4);
	uint8_t* entered = dd_arena_array(sc, ids, 1, 1);
	uint8_t* seen = dd_arena_array(sc, ids, 1, 1);
	zp_vec2* pos = dd_arena_array(sc, ids, sizeof(zp_vec2), 4);
	if (next == NULL || entered == NULL || seen == NULL || pos == NULL)
	{
		return false;
	}
	for (size_t i = 0; i < ids; ++i)
	{
		next[i] = -1;
	}

	for (int32_t y = 0; y + 1 < g->ny; ++y)
	{
		for (int32_t x = 0; x + 1 < g->nx; ++x)
		{
			zp_cell cell;
			cell_pieces(g, x, y, &cell);
			for (int32_t k = 0; k < cell.count; ++k)
			{
				const int32_t n = cell.n[k];
				for (int32_t i = 0; i < n; ++i)
				{
					const zp_gridpt a = cell.pts[k][i];
					const zp_gridpt c = cell.pts[k][(i + 1) % n];
					if (a.sides & c.sides)
					{
						continue; /* a cell wall, not the contour */
					}
					next[(size_t)a.id] = c.id;
					entered[(size_t)c.id] = 1;
					pos[(size_t)a.id] = a.p;
					pos[(size_t)c.id] = c.p;
				}
			}
		}
	}

	zp_trace tr;
	memset(&tr, 0, sizeof tr);
	tr.b = b;
	tr.g = g;
	tr.base = base;
	tr.base_grid = g;
	tr.lo = grid_pos(g, 0, 0);
	tr.hi = grid_pos(g, g->nx - 1, g->ny - 1);
	tr.far = 400.0f;
	tr.pos = pos;
	tr.next = next;
	tr.seen = seen;

	/* Open contours start at the map's edge; whatever is left is a loop. */
	for (size_t i = 0; i < ids; ++i)
	{
		if (next[i] >= 0 && !entered[i] && !seen[i])
		{
			follow(b, &tr, (int32_t)i);
		}
	}
	for (size_t i = 0; i < ids; ++i)
	{
		if (next[i] >= 0 && !seen[i])
		{
			follow(b, &tr, (int32_t)i);
		}
	}
	/* After a refusal a run may name points the pool never took. */
	if (sc->failed || b->arena->failed)
	{
		return false;
	}

	for (size_t r = 0; r < b->t->surface.len; ++r)
	{
		zp_run* run = &((zp_run*)b->t->surface.p)[r];
		const zp_vec2* p = (const zp_vec2*)b->t->pts.p + run->first;
		run->lo = run->hi = p[0];
		for (uint32_t i = 0; i < run->count; ++i)
		{
			run->lo = zp_v2(zp_minf(run->lo.x, p[i].x), zp_minf(run->lo.y, p[i].y));
			run->hi = zp_v2(zp_maxf(run->hi.x, p[i].x), zp_maxf(run->hi.y, p[i].y));
		}
	}
	return true;
}

/* ---- Bands and facets ------------------------------------------------------------------------------------------------ */

/* Sedimentary layers of uneven thickness, offset across a few faults and darkening toward the core. */
static zp_vec3 strata_at(const zp_vec3* tones, float surface_y, zp_vec2 p, uint32_t seed)
{
	const float fault = (zp_hash2((int32_t)floorf(p.x / 58.0f), 3, seed + 5u) - 0.5f) * 7.0f;
	const float y = p.y + fault;
	const float layer = y / 4.2f + zp_fbm(p.x * 0.012f, y * 0.03f, 2, seed + 919u) * 0.9f;
	const int32_t s = (int32_t)floorf(layer);
	int32_t tone = (int32_t)(zp_hash2(s, 11, seed + 41u) * 3.999f);
	if (tone == (int32_t)(zp_hash2(s - 1, 11, seed + 41u) * 3.999f))
	{
		tone = (tone + 1) & 3;
	}
	const float deep = 0.70f + 0.30f * zp_saturatef(p.y / zp_maxf(1.0f, surface_y));
	return zp_mul3(tones[tone], deep);
}

/* Clips a convex polygon to where a field, linear along its edges, is positive. */
static int32_t clip_positive(const zp_vec2* in, const float* f, int32_t n, zp_vec2* out)
{
	int32_t m = 0;
	for (int32_t i = 0; i < n; ++i)
	{
		const int32_t j = (i + 1) % n;
		if (f[i] > 0.0f)
		{
			out[m++] = in[i];
		}
		if ((f[i] > 0.0f) != (f[j] > 0.0f))
		{
			out[m++] = zp_lerp2(in[i], in[j], f[i] / (f[i] - f[j]));
		}
	}
	return m;
}

/* The convex hull of a handful of points, counter clockwise: a monotone chain over the points sorted by x, then y. False where
   scratch refuses the chain's room. */
static bool convex_hull(zp_build* b, zp_list* pts)
{
	zp_list hull = {0};
	const size_t n = pts->len;
	for (size_t i = 1; i < n; ++i) /* insertion sort by (x, y) */
	{
		const zp_vec2 p = vl_at(pts, i);
		size_t j = i;
		while (j > 0)
		{
			const zp_vec2 q = vl_at(pts, j - 1);
			if (!(p.x < q.x || (p.x == q.x && p.y < q.y)))
			{
				break;
			}
			((zp_vec2*)pts->p)[j] = q;
			--j;
		}
		((zp_vec2*)pts->p)[j] = p;
	}
	for (size_t i = 0; i < n * 2; ++i)
	{
		vl_push(&hull, b->scratch, zp_v2(0, 0));
	}
	if (hull.len != n * 2)
	{
		return false; /* the chain below writes up to 2n points */
	}
	size_t k = 0;
	for (size_t pass = 0; pass < 2; ++pass)
	{
		const size_t floor_k = k;
		for (size_t i = 0; i < n; ++i)
		{
			const zp_vec2 p = pass == 0 ? vl_at(pts, i) : vl_at(pts, n - 1 - i);
			while (k >= floor_k + 2 && zp_cross2(zp_sub2(vl_at(&hull, k - 1), vl_at(&hull, k - 2)),
			                                     zp_sub2(p, vl_at(&hull, k - 2))) <= 0.0f)
			{
				--k;
			}
			((zp_vec2*)hull.p)[k++] = p;
		}
		--k;
	}
	pts->len = 0;
	for (size_t i = 0; i < k; ++i)
	{
		vl_push(pts, b->scratch, vl_at(&hull, i)); /* within the room the n points had: never refused */
	}
	return true;
}

/* ---- The build -------------------------------------------------------------------------------------------------------- */

/* The cut face's facets, row by row into the arena. False where it refuses. */
static bool build_facets(zp_build* b, const zp_field* f, const zp_grid* rock, const float* v, const zp_vec2 lo,
                         const zp_vec2 hi, uint32_t seed)
{
	zp_terrain* t = b->t;
	const int32_t fx = (int32_t)ceilf((hi.x - lo.x) / kFacetPitch) + 1;
	const int32_t fy = (int32_t)ceilf((hi.y - lo.y) / kFacetPitch) + 1;
	t->facet_rows = fy;
	t->facet_pitch = kFacetPitch;
	t->facet_first = dd_arena_array(b->arena, (size_t)fy + 1, sizeof(uint32_t), 4);
	if (t->facet_first == NULL)
	{
		return false;
	}
	const zp_vec2 light = zp_light_dir();
	const zp_vec3 L3 = zp_normalize3(zp_v3(light.x, light.y, 0.9f));

	for (int32_t j = 0; j < fy; ++j)
	{
		t->facet_first[j] = (uint32_t)t->facets.len;
		if (j + 1 >= fy)
		{
			continue;
		}
		for (int32_t i = 0; i + 1 < fx; ++i)
		{
			zp_vec2 q[4];
			int32_t cell_i[4] = {i, i + 1, i + 1, i};
			int32_t cell_j[4] = {j, j, j + 1, j + 1};
			for (int32_t k = 0; k < 4; ++k)
			{
				/* The lattice point of corner k: jittered inside, clamped to the map. */
				const int32_t pi = cell_i[k], pj = cell_j[k];
				zp_vec2 p = zp_v2(lo.x + (float)pi * kFacetPitch, lo.y + (float)pj * kFacetPitch);
				if (pi > 0 && pi < fx - 1)
				{
					p.x += (zp_hash2(pi, pj, seed + 101u) - 0.5f) * 2.0f * kFacetJitter;
				}
				if (pj > 0 && pj < fy - 1)
				{
					p.y += (zp_hash2(pi, pj, seed + 103u) - 0.5f) * 2.0f * kFacetJitter;
				}
				p.x = zp_clampf(p.x, lo.x, hi.x);
				p.y = zp_clampf(p.y, lo.y, hi.y);
				q[k] = p;
			}
			float g[4];
			bool any = false, all = true;
			for (int32_t k = 0; k < 4; ++k)
			{
				g[k] = sample_grid(v, rock, q[k]) - kFacetInset;
				any |= g[k] > 0.0f;
				all &= g[k] > 0.0f;
			}
			if (!any)
			{
				continue;
			}
			const bool flip = zp_hash2(i, j, seed + 113u) > 0.5f;
			const int32_t tri[2][3] = {{0, 1, flip ? 3 : 2}, {flip ? 1 : 0, 2, 3}};
			zp_vec4 colour[2];
			for (int32_t h = 0; h < 2; ++h)
			{
				zp_vec2 c = zp_v2(0, 0);
				for (int32_t e = 0; e < 3; ++e)
				{
					c = zp_add2(c, q[tri[h][e]]);
				}
				c = zp_div2(c, 3.0f);
				/* tone(i, j, h): a facet turned a little toward or away from the light. */
				const float rx = (zp_hash2(i * 2 + h, j, seed + 107u) - 0.5f) * 1.3f;
				const float ry = (zp_hash2(i * 2 + h, j, seed + 109u) - 0.5f) * 1.3f;
				const float lambert = zp_dot3(zp_normalize3(zp_v3(rx, ry, 1.0f)), L3);
				const float tone = kFacetTone[(int32_t)(zp_saturatef((lambert - 0.55f) / 0.45f) * 3.999f)];
				colour[h] = zp_ocs3(zp_mul3(strata_at(t->strata, t->surface_y, c, seed), tone), 1.0f);
			}

			/* One quad when the four corners are inside and the two halves tone alike; otherwise each half, clipped. */
			for (int32_t pass = 0; pass < 3; ++pass)
			{
				zp_vec2 pts[4];
				int32_t n = 0;
				zp_vec4 col;
				if (pass == 0)
				{
					if (!(all && colour[0].x == colour[1].x && colour[0].y == colour[1].y &&
					      colour[0].z == colour[1].z))
					{
						continue;
					}
					for (int32_t k = 0; k < 4; ++k)
					{
						pts[k] = q[k];
					}
					n = 4;
					col = colour[0];
				}
				else
				{
					if (all && colour[0].x == colour[1].x && colour[0].y == colour[1].y && colour[0].z == colour[1].z)
					{
						break;
					}
					const int32_t h = pass - 1;
					const zp_vec2 p3[3] = {q[tri[h][0]], q[tri[h][1]], q[tri[h][2]]};
					const float g3[3] = {g[tri[h][0]], g[tri[h][1]], g[tri[h][2]]};
					zp_vec2 clipped[4];
					n = clip_positive(p3, g3, 3, clipped);
					for (int32_t k = 0; k < n; ++k)
					{
						pts[k] = clipped[k];
					}
					col = colour[h];
				}
				if (n < 3)
				{
					continue;
				}
				zp_facet facet;
				memset(&facet, 0, sizeof facet);
				facet.n = n < 4 ? n : 4;
				facet.colour = col;
				facet.lo = facet.hi = pts[0].x;
				for (int32_t k = 0; k < facet.n; ++k)
				{
					facet.p[k] = pts[k];
					facet.centre = zp_add2(facet.centre, zp_div2(pts[k], (float)facet.n));
					facet.lo = zp_minf(facet.lo, pts[k].x);
					facet.hi = zp_maxf(facet.hi, pts[k].x);
				}
				if (!zp_list_append(&t->facets, b->arena, &facet, sizeof facet))
				{
					return false;
				}
			}
		}
	}
	t->facet_first[fy] = (uint32_t)t->facets.len;
	(void)f;
	return true;
}

static bool build_terrain(zp_terrain* t, const zp_field* f, const zp_level_spec* spec, dd_arena* arena,
                          dd_arena* scratch)
{
	zp_build b;
	b.t = t;
	b.arena = arena;
	b.scratch = scratch;
	const int32_t nx = f->nx, ny = f->ny;
	const size_t total = (size_t)nx * (size_t)ny;
	const uint32_t seed = spec->seed;
	const int32_t family = zp_maxi(0, zp_mini(4, spec->row));
	const float jitter = (zp_hash2(spec->index, 1, 977u) - 0.5f) * 0.12f;
	t->rows = ny - 1;
	t->cell = f->cell;
	t->origin = f->min;
	for (int32_t i = 0; i < 4; ++i)
	{
		t->strata[i] = zp_mul3(kStrata[family][i], 0.94f + jitter);
	}
	t->stone = t->strata[1];
	t->bore_hue = zp_add3(kBore[family], zp_v3(jitter * 0.25f, 0, 0));
	t->horizon = kHorizon[family];

	float* v = dd_arena_array(scratch, total, sizeof(float), 4);
	float* base = dd_arena_array(scratch, total, sizeof(float), 4);
	float* level = dd_arena_array(scratch, total, sizeof(float), 4);
	float* depth = dd_arena_array(scratch, total, sizeof(float), 4);
	float* open = dd_arena_array(scratch, total, sizeof(float), 4);
	if (v == NULL || base == NULL || level == NULL || depth == NULL || open == NULL)
	{
		return false;
	}
	float surface_sum = 0;
	for (int32_t x = 0; x < nx; ++x)
	{
		int32_t top = 0;
		for (int32_t y = 0; y < ny; ++y)
		{
			const size_t i = (size_t)y * (size_t)nx + (size_t)x;
			/* Exactly zero would sit on the line; nudged into the open, it never does. */
			v[i] = zp_field_at(f, x, y);
			if (v[i] == 0.0f)
			{
				v[i] = -1e-5f;
			}
			base[i] = zp_field_at_base(f, x, y);
			if (base[i] > 0.0f)
			{
				top = y;
			}
		}
		surface_sum += zp_field_cell_centre(f, x, top).y;
	}
	t->surface_y = surface_sum / (float)nx;

	zp_grid rock_grid;
	rock_grid.v = v;
	rock_grid.nx = nx;
	rock_grid.ny = ny;
	rock_grid.origin = t->origin;
	rock_grid.cell = t->cell;
	t->rock_first = dd_arena_array(arena, (size_t)t->rows + 1, sizeof(uint32_t), 4);
	if (t->rock_first == NULL || !trace_strips(&b, &rock_grid, &t->rock, t->rock_first) ||
	    !trace_boundary(&b, &rock_grid, base))
	{
		return false;
	}

	/* The bore: d is how far a point is from the nearest wall, R the radius of the passage it is in. A parabola over the passage
	   is steep at the wall and flat along the middle, so a narrow neck stays shallow and a chamber goes deep. */
	for (int32_t y = 0; y < ny; ++y)
	{
		for (int32_t x = 0; x < nx; ++x)
		{
			const size_t i = (size_t)y * (size_t)nx + (size_t)x;
			depth[i] = -1.0f;
			if (v[i] >= 0.0f || base[i] <= 0.0f)
			{
				continue;
			}
			const zp_vec2 p = zp_field_cell_centre(f, x, y);
			const float d = -v[i];
			const float wob = zp_fbm(p.x * 0.018f, p.y * 0.018f, 3, seed + 613u);
			const float R = zp_maxf(3.5f, zp_maxf(zp_field_radius_at(f, x, y), d) * (1.0f + wob * 0.30f));
			const float dd = zp_minf(d * (1.0f + zp_fbm(p.x * 0.034f, p.y * 0.034f, 2, seed + 727u) * 0.24f), R);
			const float rough = zp_fbm(p.x * 0.07f, p.y * 0.07f, 2, seed + 211u) * 1.6f * zp_saturatef(d / 6.0f);
			depth[i] = dd * (2.0f * R - dd) / R + rough;
		}
	}
	/* Never above the band outside it at any grid point, so each band nests inside the last and the first inside the open cave. */
	for (size_t i = 0; i < total; ++i)
	{
		open[i] = zp_minf(-v[i], base[i]);
	}
	for (int32_t k = 0; k < ZP_BORE_LEVELS; ++k)
	{
		for (size_t i = 0; i < total; ++i)
		{
			level[i] = k == 0 ? open[i] : zp_minf(depth[i] - kBoreLevel[k], open[i]);
		}
		for (size_t i = 0; i < total; ++i)
		{
			if (level[i] == 0.0f)
			{
				level[i] = -1e-5f;
			}
		}
		zp_grid g;
		g.v = level;
		g.nx = nx;
		g.ny = ny;
		g.origin = t->origin;
		g.cell = t->cell;
		t->bore_first[k] = dd_arena_array(arena, (size_t)t->rows + 1, sizeof(uint32_t), 4);
		if (t->bore_first[k] == NULL || !trace_strips(&b, &g, &t->bore[k], t->bore_first[k]))
		{
			return false;
		}
	}

	t->rim = dd_arena_array(arena, (size_t)t->rows, sizeof(zp_vec4), 4);
	if (t->rim == NULL)
	{
		return false;
	}
	const float mid_x = (f->min.x + f->max.x) * 0.5f;
	for (int32_t y = 0; y < t->rows; ++y)
	{
		const zp_vec3 c = strata_at(t->strata, t->surface_y, zp_v2(mid_x, t->origin.y + ((float)y + 0.5f) * t->cell),
		                            seed);
		t->rim[y] = zp_ocs3(zp_mul3(c, 0.55f), 1.0f);
	}

	if (!build_facets(&b, f, &rock_grid, v, f->min, f->max, seed))
	{
		return false;
	}

	/* Stars and nebulae far behind the slice, for parallax only. */
	zp_rng sr = zp_rng_make(seed * 31u + 5u);
	const zp_vec2 lo = f->min, hi = f->max;
	for (int32_t i = 0; i < kStarCount; ++i)
	{
		zp_star s;
		memset(&s, 0, sizeof s);
		const float py = zp_rng_range(&sr, lo.y, hi.y + 160.0f);
		const float px = zp_rng_range(&sr, lo.x - 60.0f, hi.x + 60.0f);
		s.p = zp_v2(px, py);
		s.depth = zp_rng_range(&sr, 60.0f, 220.0f);
		s.size = zp_rng_range(&sr, 0.6f, 1.0f);
		const float val = zp_rng_range(&sr, 0.45f, 1.0f);
		const float hue = 0.55f + zp_rng_f01(&sr) * 0.18f;
		s.colour = zp_hsv(hue, 0.30f, val);
		if (!zp_list_append(&t->stars, arena, &s, sizeof s))
		{
			return false;
		}
	}
	for (int32_t i = 0; i < kNebulaCount; ++i)
	{
		zp_nebula n;
		memset(&n, 0, sizeof n);
		const float ny_ = zp_rng_range(&sr, f->escape_y - 60.0f, hi.y + 90.0f);
		const float nx_ = zp_rng_range(&sr, lo.x, hi.x);
		n.p = zp_v2(nx_, ny_);
		n.depth = zp_rng_range(&sr, 150.0f, 280.0f);
		n.size = zp_rng_range(&sr, 30.0f, 85.0f);
		/* One palette step of the cloud's hue per band, up from the black of space, so the bands stay distinct after the snap to
		   twelve bits. */
		const float hue_shift = zp_rng_range(&sr, -0.06f, 0.06f);
		const zp_vec3 hue = zp_hsv(kNebulaHue[family] + hue_shift, 0.65f, 1.0f);
		const float step = zp_rng_range(&sr, 0.045f, 0.065f);
		/* The bands do not share a centre, so the cloud is lopsided, not a target. */
		for (int32_t bd = 0; bd < 3; ++bd)
		{
			n.bands[bd] = zp_add3(kSpace, zp_mul3(hue, step * (float)(bd + 1)));
			if (bd == 0)
			{
				n.drift[bd] = zp_v2(0, 0);
			}
			else
			{
				const float dy = zp_rng_range(&sr, -0.12f, 0.12f);
				const float dx = zp_rng_range(&sr, -0.16f, 0.16f);
				n.drift[bd] = zp_v2(dx, dy);
			}
		}
		/* A ragged ring of points, and the hull round them: a cloud that is lumpy but still one convex piece. */
		zp_list ring = {0};
		const int32_t points = 18;
		for (int32_t k = 0; k < points; ++k)
		{
			const float jitter_a = zp_rng_range(&sr, -0.3f, 0.3f);
			const float a = ZP_TAU * ((float)k + jitter_a) / (float)points;
			const float rad = zp_rng_range(&sr, 0.84f, 1.0f);
			vl_push(&ring, scratch, zp_mul2(zp_from_angle(a), rad));
		}
		if (scratch->failed || !convex_hull(&b, &ring))
		{
			return false;
		}
		n.first = (uint32_t)t->pts.len;
		n.count = (uint32_t)ring.len;
		for (size_t k = 0; k < ring.len; ++k)
		{
			pool_push(&b, vl_at(&ring, k));
		}
		if (arena->failed || !zp_list_append(&t->nebulae, arena, &n, sizeof n))
		{
			return false; /* the outline's points, or the cloud itself */
		}
	}
	return true;
}

/* The pieces a refusal leaves are not used: the caller sees false and restores the arena. */
bool zp_terrain_build(zp_terrain* t, const zp_field* f, const zp_level_spec* spec, dd_arena* arena, dd_arena* scratch)
{
	memset(t, 0, sizeof *t);
	const dd_arena_mark mark = dd_arena_save(scratch);
	const bool built = build_terrain(t, f, spec, arena, scratch) && !arena->failed && !scratch->failed;
	dd_arena_restore(scratch, mark);
	return built;
}

/* ---- Drawing ---------------------------------------------------------------------------------------------------------- */

/* The bore's colour for one band at one height. Deeper bands are darker and a little more saturated; lower in the planet the
   whole bore drifts from its own hue toward violet, so every height has its own copper line. */
static zp_vec4 bore_colour(const zp_terrain* t, int32_t level, float y, const zp_terrain_look* look)
{
	const float down = 1.0f - zp_saturatef(y / zp_maxf(1.0f, t->surface_y));
	const float k = (float)level / (float)(ZP_BORE_LEVELS - 1);
	const float hue = t->bore_hue.x + down * 0.11f + k * 0.02f;
	const float sat = t->bore_hue.y * (0.80f + 0.20f * k);
	const float val = t->bore_hue.z * (1.0f - 0.80f * powf(k, 0.8f)) * (0.82f + 0.18f * (1.0f - down));
	zp_vec3 c = zp_hsv(hue, sat, val);
	c = zp_lerp3(c, zp_mul3(zp_v3(0.75f, 0.12f, 0.05f), 1.0f - 0.6f * k), look->meltdown * 0.65f);
	return zp_ocs3(c, 1.0f);
}

/* How brightly the lamps fall on a point, and the colour they add: in four hard steps out from each lamp rather than a smooth
   falloff. */
static float lamps_at(const zp_lamp* lamps, size_t n, zp_vec2 p, zp_vec3* tint)
{
	float boost = 0.0f;
	for (size_t i = 0; i < n; ++i)
	{
		const zp_lamp* l = &lamps[i];
		const float d2 = zp_length_sq2(zp_sub2(p, l->pos));
		if (d2 >= l->radius * l->radius)
		{
			continue;
		}
		const float f = floorf((1.0f - sqrtf(d2) / l->radius) * 4.0f) * 0.25f;
		if (f <= 0.0f)
		{
			continue;
		}
		boost += f * zp_maxf(l->colour.x, zp_maxf(l->colour.y, l->colour.z));
		*tint = zp_add3(*tint, zp_mul3(l->colour, f));
	}
	return boost;
}

static const float kStops[7] = {-16.0f, -6.0f, 0.0f, 4.0f, 10.0f, 20.0f, 34.0f};

typedef struct zp_sky_frame
{
	float height, k, surface_y, cam_y;
} zp_sky_frame;

static float sky_screen_at(const zp_sky_frame* sf, float alt)
{
	return sf->height * 0.5f - (sf->surface_y + alt - sf->cam_y) * sf->k;
}

static float sky_thinness(float a)
{
	const float thin_below = kStops[1], thin_above = kStops[5], ceiling = kStops[6];
	if (a > thin_above)
	{
		return zp_saturatef((a - thin_above) / (ceiling - thin_above));
	}
	if (a < thin_below)
	{
		return zp_saturatef((thin_below - a) / (thin_below - kStops[0]));
	}
	return 0.0f;
}

static zp_vec4 sky_ramp(const zp_vec3* tones, zp_vec3 space, float alt)
{
	for (int32_t i = 0; i + 1 < 7; ++i)
	{
		if (alt < kStops[i + 1])
		{
			return zp_ocs3(zp_lerp3(tones[i], tones[i + 1],
			                        zp_saturatef((alt - kStops[i]) / (kStops[i + 1] - kStops[i]))),
			               1.0f);
		}
	}
	return zp_ocs3(space, 1.0f);
}

void zp_draw_sky(zp_renderer* r, const zp_terrain* t, float time)
{
	const float W = zp_renderer_width(r), H = zp_renderer_height(r);
	const zp_vec2* pool = (const zp_vec2*)t->pts.p;

	/* Space, with nebulae and stars far behind for parallax. Every cloud's outer band goes down first, then every middle one,
	   then the cores, so clouds that overlap merge into one bank rather than stacking. */
	zp_renderer_rect(r, 0.0f, 0.0f, W, H, zp_ocs3(kSpace, 1.0f));
	zp_list cloud = {0};
	for (int32_t b = 0; b < 3; ++b)
	{
		for (size_t ni = 0; ni < t->nebulae.len; ++ni)
		{
			const zp_nebula* n = &((const zp_nebula*)t->nebulae.p)[ni];
			const zp_vec2 s = zp_renderer_to_screen_depth(r, n->p, n->depth);
			const float rad = n->size * zp_renderer_scale_at(r, n->depth);
			if (s.x + rad < 0 || s.y + rad < 0 || s.x - rad > W || s.y - rad > H)
			{
				continue;
			}
			cloud.len = 0;
			const zp_vec2 c = zp_add2(s, zp_mul2(zp_v2(n->drift[b].x, -n->drift[b].y), rad));
			for (uint32_t k = 0; k < n->count; ++k)
			{
				vl_push(&cloud, r->scratch, zp_add2(c, zp_mul2(pool[n->first + k], rad * kNebulaBand[b])));
			}
			if (r->scratch->failed)
			{
				continue; /* refused: the frame goes without this cloud rather than drawing part of it */
			}
			zp_renderer_screen_poly(r, (const zp_vec2*)cloud.p, cloud.len, zp_fill_solid(zp_ocs3(n->bands[b], 1.0f)),
			                        zp_v4(0, 0, 0, 0), 0, false);
		}
	}
	for (size_t si = 0; si < t->stars.len; ++si)
	{
		const zp_star* s = &((const zp_star*)t->stars.p)[si];
		const zp_vec2 p = zp_renderer_to_screen_depth(r, s->p, s->depth);
		if (p.x < -4 || p.y < -4 || p.x > W + 4 || p.y > H + 4)
		{
			continue;
		}
		const float tw = 0.70f + 0.30f * sinf(time * 2.0f + s->p.x * 0.1f + s->p.y * 0.07f);
		const float px = s->depth < 120.0f ? 2.0f : 1.0f;
		const zp_vec4 c = zp_ocs3(zp_mul3(s->colour, tw * s->size), 1.0f);
		zp_renderer_rect(r, p.x, p.y, px, px, c);
		/* The nearest few get the four-point glint of a bright star. */
		if (s->depth < 80.0f && s->size > 0.9f)
		{
			const zp_vec4 arm = zp_with_alpha(c, 0.6f);
			zp_renderer_rect(r, p.x - 2.0f, p.y + 0.5f, 6.0f, 1.0f, arm);
			zp_renderer_rect(r, p.x + 0.5f, p.y - 2.0f, 1.0f, 6.0f, arm);
		}
	}

	/* The atmosphere: copper bands along the skyline, one palette colour per band of height, stepping rather than blending, with
	   the next colour dithered in over the last lines of each band like a raster split. It moves with the slice rather than with
	   the stars, and it fades below the skyline as well as above. Where it thins out at either end it is drawn on every second
	   line, then every third and fourth, so the stars and nebulae behind come through it a little at a time. */
	const zp_vec3 space = kSpace;
	const zp_vec3 tones[7] = {space,
	                          zp_lerp3(space, t->horizon, 0.35f),
	                          zp_mul3(t->horizon, 0.85f),
	                          zp_mul3(t->horizon, 0.58f),
	                          zp_mul3(zp_lerp3(t->horizon, zp_v3(0.10f, 0.06f, 0.24f), 0.7f), 0.5f),
	                          zp_v3(0.04f, 0.03f, 0.11f),
	                          space};
	zp_sky_frame sf;
	sf.height = H;
	sf.k = zp_renderer_scale(r);
	sf.surface_y = t->surface_y;
	sf.cam_y = zp_renderer_camera_centre(r).y;
	const float band = 1.5f, ceiling = kStops[6];
	const zp_vec4 empty = zp_ocs3(space, 1.0f);
	float alt = zp_maxf(kStops[0], floorf((sf.cam_y - H * 0.5f / sf.k - t->surface_y) / band) * band);
	float bottom = zp_minf(H, sky_screen_at(&sf, alt));
	zp_vec4 colour = sky_ramp(tones, space, alt);
	while (bottom > 0.0f && alt < ceiling)
	{
		float next = alt + band;
		zp_vec4 c = sky_ramp(tones, space, next);
		while (next < ceiling && c.x == colour.x && c.y == colour.y && c.z == colour.z)
		{
			next += band;
			c = sky_ramp(tones, space, next);
		}
		const float top = zp_maxf(0.0f, sky_screen_at(&sf, next));
		const bool blank = colour.x == empty.x && colour.y == empty.y && colour.z == empty.z;
		if (bottom > top && !blank)
		{
			if (sky_thinness(alt) <= 0.0f && sky_thinness(next) <= 0.0f)
			{
				zp_renderer_rect(r, 0.0f, top, W, bottom - top, colour);
				for (int32_t line = 1; line <= 3 && top + (float)line * 2.0f < bottom; ++line)
				{
					zp_renderer_rect(r, 0.0f, top + (float)line * 2.0f, W, 1.0f, c);
				}
			}
			else
			{
				for (int32_t y = (int32_t)ceilf(top); y < (int32_t)ceilf(bottom); ++y)
				{
					const float thin = sky_thinness(t->surface_y - sf.cam_y + (H * 0.5f - ((float)y + 0.5f)) / sf.k);
					const int32_t gap = thin <= 0.0f ? 1 : 2 + (int32_t)(thin * 2.999f);
					if (y % gap == 0)
					{
						zp_renderer_rect(r, 0.0f, (float)y, W, 1.0f, colour);
					}
				}
			}
		}
		bottom = top;
		alt = next;
		colour = c;
	}
}

static bool piece_overlaps(const zp_piece* p, zp_vec2 lo, zp_vec2 hi)
{
	return p->hi.x >= lo.x && p->lo.x <= hi.x;
}

static void draw_piece(zp_renderer* r, const zp_terrain* t, const zp_piece* p, zp_vec4 c)
{
	if (p->rect)
	{
		zp_renderer_box(r, p->lo, p->hi, c);
		return;
	}
	zp_renderer_poly(r, (const zp_vec2*)t->pts.p + p->first, p->count, zp_fill_solid(c), zp_v4(0, 0, 0, 0), 0, false);
}

/* Cuts a window's polygon down to the part inside a convex, counter clockwise window. */
static void clip_to_window(zp_list* poly, zp_list* scratch, const zp_vec2* window, size_t n, dd_arena* arena)
{
	for (size_t i = 0; i < n && poly->len >= 3; ++i)
	{
		const zp_vec2 a = window[i], e = zp_sub2(window[(i + 1) % n], a);
		scratch->len = 0;
		const size_t m = poly->len;
		for (size_t j = 0; j < m; ++j)
		{
			const zp_vec2 p = vl_at(poly, j), q = vl_at(poly, (j + 1) % m);
			const float dp = zp_cross2(e, zp_sub2(p, a)), dq = zp_cross2(e, zp_sub2(q, a));
			if (dp >= 0.0f)
			{
				vl_push(scratch, arena, p);
			}
			if ((dp >= 0.0f) != (dq >= 0.0f))
			{
				vl_push(scratch, arena, zp_lerp2(p, q, dp / (dp - dq)));
			}
		}
		swap_lists(poly, scratch);
	}
}

void zp_draw_terrain(zp_renderer* r, const zp_terrain* t, const zp_terrain_look* look)
{
	zp_vec2 lo, hi;
	zp_renderer_view_box(r, t->cell * 2.0f, &lo, &hi);
	const int32_t row0 = zp_maxi(0, (int32_t)floorf((lo.y - t->origin.y) / t->cell));
	const int32_t row1 = zp_mini(t->rows - 1, (int32_t)ceilf((hi.y - t->origin.y) / t->cell));
	const zp_vec2* pool = (const zp_vec2*)t->pts.p;
	const zp_piece* rock = (const zp_piece*)t->rock.p;

	/* The planet's top seen in perspective behind its front edge: a slice of a planet has a thickness. It is drawn first, so
	   where it falls behind the cut face the rock covers it. */
	const zp_vec4 top = zp_ocs3(zp_mul3(t->stone, 0.55f), 1.0f);
	for (size_t ri = 0; ri < t->surface.len; ++ri)
	{
		const zp_run* run = &((const zp_run*)t->surface.p)[ri];
		if (!zp_renderer_visible(r, run->lo, run->hi, kSkirt))
		{
			continue;
		}
		for (uint32_t i = 0; i + 1 < run->count; i += 2)
		{
			const zp_vec2 a = pool[run->first + i];
			const zp_vec2 b = pool[run->first + zp_min_sz((size_t)i + 2, (size_t)run->count - 1)];
			const zp_vec2 quad[4] = {zp_renderer_to_screen_depth(r, a, 0.0f), zp_renderer_to_screen_depth(r, b, 0.0f),
			                         zp_renderer_to_screen_depth(r, b, kSkirt),
			                         zp_renderer_to_screen_depth(r, a, kSkirt)};
			zp_renderer_screen_poly(r, quad, 4, zp_fill_solid(top), zp_v4(0, 0, 0, 0), 0, false);
		}
	}

	for (int32_t row = row0; row <= row1; ++row)
	{
		for (uint32_t i = t->rock_first[row]; i < t->rock_first[row + 1]; ++i)
		{
			if (piece_overlaps(&rock[i], lo, hi))
			{
				draw_piece(r, t, &rock[i], t->rim[row]);
			}
		}
	}

	/* The cut face is dead stone until something lights it: then each facet takes the light on its own, stepped, so a blast
	   throws the rock into relief one plane at a time. */
	if (t->facet_rows > 0)
	{
		const int32_t f0 = zp_maxi(0, (int32_t)floorf((lo.y - t->origin.y) / t->facet_pitch) - 1);
		const int32_t f1 = zp_mini(t->facet_rows - 1, (int32_t)ceilf((hi.y - t->origin.y) / t->facet_pitch) + 1);
		const zp_facet* facets = (const zp_facet*)t->facets.p;
		for (int32_t j = f0; j <= f1; ++j)
		{
			for (uint32_t i = t->facet_first[j]; i < t->facet_first[j + 1]; ++i)
			{
				const zp_facet* facet = &facets[i];
				if (facet->hi < lo.x || facet->lo > hi.x)
				{
					continue;
				}
				zp_vec4 c = facet->colour;
				if (look->lamp_count > 0)
				{
					zp_vec3 tint = zp_v3(0, 0, 0);
					const float boost = lamps_at(look->lamps, look->lamp_count, facet->centre, &tint);
					if (boost > 0.0f)
					{
						c = zp_ocs3(zp_add3(zp_mul3(zp_xyz4(c), 1.0f + zp_minf(boost, 3.0f) * 0.28f),
						                    zp_mul3(tint, 0.07f)),
						            1.0f);
					}
				}
				zp_renderer_poly(r, facet->p, (size_t)facet->n, zp_fill_solid(c), zp_v4(0, 0, 0, 0), 0, false);
			}
		}
	}

	for (int32_t k = 0; k < ZP_BORE_LEVELS; ++k)
	{
		const zp_piece* bore = (const zp_piece*)t->bore[k].p;
		for (int32_t row = row0; row <= row1; ++row)
		{
			if (t->bore_first[k][row] == t->bore_first[k][row + 1])
			{
				continue;
			}
			const zp_vec4 c = bore_colour(t, k, t->origin.y + ((float)row + 0.5f) * t->cell, look);
			for (uint32_t i = t->bore_first[k][row]; i < t->bore_first[k][row + 1]; ++i)
			{
				if (piece_overlaps(&bore[i], lo, hi))
				{
					draw_piece(r, t, &bore[i], c);
				}
			}
		}
	}

	/* Lamps pool over the bore: the open cave of each row they reach, drawn again with the lamp's light falling off across it,
	   cut to the lamp's reach so no pixel beyond it pays for the gradient. Only the strongest few are worth the redraw. */
	int32_t pools = 0;
	zp_vec2 window[kPoolSides];
	zp_list lit = {0}, clip_scratch = {0};
	const zp_piece* bore0 = (const zp_piece*)t->bore[0].p;
	for (size_t li = 0; li < look->lamp_count; ++li)
	{
		const zp_lamp* l = &look->lamps[li];
		const float strength = zp_maxf(l->colour.x, zp_maxf(l->colour.y, l->colour.z));
		if (strength < 0.25f || !zp_renderer_visible(r, l->pos, l->pos, l->radius) || ++pools > kBorePools)
		{
			continue;
		}
		const zp_vec3 hue = zp_div3(l->colour, strength);
		const zp_fill pool_fill = zp_fill_radial(l->pos, l->radius, zp_ocs3(hue, zp_minf(0.45f, strength * 0.16f)),
		                                         zp_ocs3(hue, 0.0f));
		const int32_t a = zp_maxi(row0, (int32_t)floorf((l->pos.y - l->radius - t->origin.y) / t->cell));
		const int32_t b = zp_mini(row1, (int32_t)ceilf((l->pos.y + l->radius - t->origin.y) / t->cell));
		const float outer = l->radius / cosf(ZP_PI / (float)kPoolSides);
		for (int32_t i = 0; i < kPoolSides; ++i)
		{
			window[i] = zp_add2(l->pos, zp_mul2(zp_from_angle(ZP_TAU * (float)i / (float)kPoolSides), outer));
		}
		for (int32_t row = a; row <= b; ++row)
		{
			for (uint32_t i = t->bore_first[0][row]; i < t->bore_first[0][row + 1]; ++i)
			{
				const zp_piece* p = &bore0[i];
				if (!piece_overlaps(p, lo, hi) || p->hi.x < l->pos.x - l->radius || p->lo.x > l->pos.x + l->radius)
				{
					continue;
				}
				lit.len = 0;
				for (uint32_t q = 0; q < p->count; ++q)
				{
					vl_push(&lit, r->scratch, pool[p->first + q]);
				}
				clip_to_window(&lit, &clip_scratch, window, kPoolSides, r->scratch);
				if (!r->scratch->failed && lit.len >= 3)
				{
					zp_renderer_poly(r, (const zp_vec2*)lit.p, lit.len, pool_fill, zp_v4(0, 0, 0, 0), 0, false);
				}
			}
		}
	}
}

/* Each contour is an outline with no fill: a band of constant width centred on the isoline, mitred at its corners, built without
   cutting anything into triangles. Only the stretches in view are drawn, each closed by a detour round a box well off the screen. */
static bool zp_in_box(zp_vec2 p, zp_vec2 lo, zp_vec2 hi)
{
	return p.x >= lo.x && p.x <= hi.x && p.y >= lo.y && p.y <= hi.y;
}

/* The side of the window's box a screen point lies beyond: top, right, bottom or left, by how far it is out. */
static int32_t zp_box_side(zp_vec2 p, float w, float h)
{
	const float out[4] = {-p.y, p.x - w, p.y - h, -p.x};
	int32_t best = 0;
	for (int32_t s = 1; s < 4; ++s)
	{
		if (out[s] > out[best])
		{
			best = s;
		}
	}
	return best;
}

static zp_vec2 zp_on_box(zp_vec2 p, int32_t s, float b, float w, float h)
{
	const float x = zp_clampf(p.x, -b, w + b), y = zp_clampf(p.y, -b, h + b);
	return s == 0 ? zp_v2(x, -b) : s == 1 ? zp_v2(w + b, y) : s == 2 ? zp_v2(x, h + b) : zp_v2(-b, y);
}

void zp_draw_boundary(zp_renderer* r, const zp_terrain* t, const zp_terrain_look* look)
{
	const float width = look->edge_width * zp_renderer_scale(r);
	const zp_vec4 none = zp_v4(0, 0, 0, 0);
	zp_vec2 lo, hi;
	zp_renderer_view_box(r, look->edge_width + t->cell, &lo, &hi);
	const float W = zp_renderer_width(r), H = zp_renderer_height(r), B = width + 16.0f;
	const zp_vec2 corner[4] = {zp_v2(W + B, -B), zp_v2(W + B, H + B), zp_v2(-B, H + B), zp_v2(-B, -B)};
	const zp_vec2* pool = (const zp_vec2*)t->pts.p;
	const zp_contour* contours = (const zp_contour*)t->boundary.p;
	zp_list span = {0};

	for (size_t ci = 0; ci < t->boundary.len; ++ci)
	{
		const zp_contour* c = &contours[ci];
		if (!zp_renderer_visible(r, c->lo, c->hi, look->edge_width))
		{
			continue;
		}
		const zp_vec2* pts = pool + c->first;
		const size_t n = c->count;
		size_t start = 0;
		while (start < n && zp_in_box(pts[start], lo, hi))
		{
			++start;
		}
		if (start == n)
		{
			zp_renderer_poly(r, pts, n, zp_fill_solid(none), look->edge, width, false);
			continue;
		}
		for (size_t k = 0; k < n;)
		{
			if (!zp_in_box(pts[(start + k) % n], lo, hi))
			{
				++k;
				continue;
			}
			span.len = 0;
			vl_push(&span, r->scratch, zp_renderer_to_screen(r, pts[(start + k + n - 1) % n]));
			for (; k < n && zp_in_box(pts[(start + k) % n], lo, hi); ++k)
			{
				vl_push(&span, r->scratch, zp_renderer_to_screen(r, pts[(start + k) % n]));
			}
			vl_push(&span, r->scratch, zp_renderer_to_screen(r, pts[(start + k) % n]));
			if (r->scratch->failed)
			{
				return; /* refused: the rest of the line is left out of this frame */
			}
			const int32_t from = zp_box_side(vl_at(&span, span.len - 1), W, H);
			const int32_t to = zp_box_side(vl_at(&span, 0), W, H);
			vl_push(&span, r->scratch, zp_on_box(vl_at(&span, span.len - 1), from, B, W, H));
			for (int32_t s = from; s != to; s = (s + 1) & 3)
			{
				vl_push(&span, r->scratch, corner[s]);
			}
			vl_push(&span, r->scratch, zp_on_box(vl_at(&span, 0), to, B, W, H));
			if (r->scratch->failed)
			{
				return;
			}
			zp_renderer_screen_poly(r, (const zp_vec2*)span.p, span.len, zp_fill_solid(none), look->edge, width, false);
		}
	}
}
