/* zpilot - the planet slice: the rock, the bore and the cut face, cut from one grid, with the sky, the stars and the boundary.
   Built once per planet into the level's arena. Every list is flat: a row's pieces are the run of the list its first index names. */
#ifndef ZP_TERRAIN_H
#define ZP_TERRAIN_H

#include "common.h"
#include "field.h"
#include "renderer.h"

enum
{
	ZP_BORE_LEVELS = 7
};

/* A convex piece of the slice, in world units: its points are a run of the terrain's point pool. */
typedef struct zp_piece
{
	zp_vec2 lo, hi;
	uint32_t first, count;
	bool rect; /* axis aligned, so it is drawn as a plain rectangle */
} zp_piece;

/* A facet of the cut face: up to four points of the pool, held inline. */
typedef struct zp_facet
{
	zp_vec2 p[4];
	int32_t n;
	zp_vec4 colour; /* unlit */
	zp_vec2 centre; /* where lamps are measured from */
	float lo, hi;   /* x extent */
} zp_facet;

/* One contour of the collision boundary, closed, with its points a run of the pool. */
typedef struct zp_contour
{
	zp_vec2 lo, hi; /* of the part on the map */
	uint32_t first, count;
} zp_contour;

/* A stretch of the boundary along the planet's edge against the sky. */
typedef struct zp_run
{
	zp_vec2 lo, hi;
	uint32_t first, count;
} zp_run;

typedef struct zp_star
{
	zp_vec2 p;
	float depth, size;
	zp_vec3 colour;
} zp_star;

typedef struct zp_nebula
{
	zp_vec2 p;
	float depth, size;
	zp_vec3 bands[3];
	zp_vec2 drift[3];
	uint32_t first, count; /* its convex outline, in the pool, unit size */
} zp_nebula;

/* A lamp: something in the fiction giving off light, its intensity folded into its colour. */
typedef struct zp_lamp
{
	zp_vec2 pos;
	float radius;
	zp_vec3 colour;
} zp_lamp;

/* The slice, built once per planet. */
typedef struct zp_terrain
{
	int32_t rows;
	float cell;
	zp_vec2 origin;
	int32_t facet_rows;
	float facet_pitch;

	zp_list pts;                          /* zp_vec2: every piece, contour, run and outline point */
	zp_list rock;                         /* zp_piece, row by row */
	uint32_t* rock_first;                 /* rows + 1: the rock of row r is rock[first[r] .. first[r + 1]) */
	zp_list bore[ZP_BORE_LEVELS];         /* zp_piece, row by row, per level */
	uint32_t* bore_first[ZP_BORE_LEVELS]; /* rows + 1 each */
	zp_vec4* rim;                         /* rows: the rock seen at the cut edge */
	zp_list facets;                       /* zp_facet, row by row */
	uint32_t* facet_first;                /* facet_rows + 1 */
	zp_list boundary;                     /* zp_contour */
	zp_list surface;                      /* zp_run */
	zp_list stars;                        /* zp_star */
	zp_list nebulae;                      /* zp_nebula */

	zp_vec3 strata[4]; /* the stones its layers are cut from */
	zp_vec3 stone;     /* the commonest of them, for boulders and the skirt */
	zp_vec3 bore_hue;  /* hue, saturation and value of the bore at its wall */
	zp_vec3 horizon;   /* the atmosphere's glow along the skyline */
	float surface_y;
} zp_terrain;

/* Per-frame state the slice is drawn with. */
typedef struct zp_terrain_look
{
	float time;
	float meltdown; /* the factory going: the bore washes red */
	zp_vec4 edge;   /* the boundary line */
	float edge_width;
	const zp_lamp* lamps;
	size_t lamp_count;
} zp_terrain_look;

/* Builds the slice of f into t, in arena. scratch holds the build's grids and lists and is restored before it returns. False
   where an arena refuses: t is partly built and must not be used, and the caller restores arena. */
bool zp_terrain_build(zp_terrain* t, const zp_field* f, const zp_level_spec* spec, dd_arena* arena, dd_arena* scratch);

void zp_draw_sky(zp_renderer* r, const zp_terrain* t, float time);
/* Lamps light the cut face facet by facet and pool over the bore; the sky takes no light. */
void zp_draw_terrain(zp_renderer* r, const zp_terrain* t, const zp_terrain_look* look);
/* Drawn after the lamps, so no light ever tints or dims the line the player flies against. */
void zp_draw_boundary(zp_renderer* r, const zp_terrain* t, const zp_terrain_look* look);

#endif
