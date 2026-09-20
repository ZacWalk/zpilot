/* zpilot - procedural planet: a signed field (positive = rock) carved to an archetype, plus the blueprint of everything that
   hangs, floats or is bolted inside it. One planet index maps to exactly one cavern, forever.

   A field's grid and its lists live in the level's arena: nothing here allocates on its own. */
#ifndef ZP_FIELD_H
#define ZP_FIELD_H

#include "common.h"
#include "libdesktop/base.h"

/* Bump whenever generation changes shape. Saved scores refer to caverns built by a specific generator, so the profile is
   discarded when this moves. */
enum
{
	ZP_GEN_VERSION = 7
};

/* The planet grid: one row per star system, seven planets across. */
enum
{
	ZP_PLANET_COLS = 7,
	ZP_PLANET_ROWS = 5,
	ZP_PLANET_COUNT = ZP_PLANET_COLS * ZP_PLANET_ROWS
};

typedef enum zp_archetype
{
	ZP_ARCH_SHAFT = 0, /* narrow vertical drop, precision braking */
	ZP_ARCH_CHAIN,     /* wide rooms joined by tight necks */
	ZP_ARCH_SILO,      /* one big chamber, everything visible at once */
	ZP_ARCH_TWIN,      /* two routes down, one fast and one safe */
	ZP_ARCH_GALLERY,   /* wide horizontal sweep with ledges */
	ZP_ARCH_FORTRESS,  /* a defended objective, the puzzle is the approach */
	ZP_ARCH_PENDULUM,  /* built around swinging the orb through chokepoints */
	ZP_ARCH_POWDERKEG, /* dense explosives, the chain reaction is the solution */
	ZP_ARCH_COUNT
} zp_archetype;

typedef enum zp_prop_kind
{
	ZP_PROP_TANK = 0, /* volatile drum: shoot it and everything nearby moves */
	ZP_PROP_CRATE,    /* inert, pushable, stacks */
	ZP_PROP_BOULDER,  /* heavy, usually hanging until something jars it loose */
	ZP_PROP_STRUT,    /* the frame a tank sits on */
	ZP_PROP_PLATFORM, /* long slab on a hinge - topples or seesaws */
	ZP_PROP_KIND_COUNT
} zp_prop_kind;

typedef enum zp_prop_anchor
{
	ZP_ANCHOR_FREE = 0, /* loose, gravity only */
	ZP_ANCHOR_PIN,      /* pinned to the rock, can be torn off */
	ZP_ANCHOR_STRUTS,   /* held up by breakable legs */
	ZP_ANCHOR_SHELF     /* hinged at the wall, propped at the far end */
} zp_prop_anchor;

typedef struct zp_prop_spec
{
	int32_t kind;
	int32_t anchor;
	zp_vec2 pos;
	zp_vec2 anchor_point;
	zp_vec2 anchor_point2; /* shelves: where the outer prop meets rock */
	float ang;
	float half_w, half_h; /* boxes */
	float radius;         /* circles */
	float break_impulse;
	float density;
	bool signature; /* part of this planet's one authored moment */
} zp_prop_spec;

typedef struct zp_level_spec
{
	int32_t index;
	uint32_t seed;
	int32_t archetype;
	int32_t row, col;

	float gravity;
	float darkness; /* 1 = world only visible near the ship */

	int32_t turret_count;
	int32_t mine_count;
	int32_t drone_count;
	int32_t well_count; /* attractors */
	int32_t repulsor_count;
	int32_t fuel_count;
	int32_t tank_count;
	int32_t crate_count;
	int32_t boulder_count;
	int32_t platform_count;
	int32_t relic_count;
	int32_t reactor_hits;

	/* Hazards arrive weak and grow into themselves: 0 means absent, otherwise 0.45 on the planet that introduces them rising
	   to 1 several planets later. */
	float mine_strength;
	float drone_strength;
	float well_strength;
	/* How hard the chain and pendulum archetypes are allowed to pinch their necks. Low early, so a tight squeeze is a late-game
	   problem. */
	float pinch;

	float tunnel_radius;
	float bullet_speed;
	float fire_interval;

	const char* archetype_name;
	char name[20];
} zp_level_spec;

typedef struct zp_turret_site
{
	zp_vec2 pos;
	zp_vec2 normal;
} zp_turret_site;

/* Signed strength: positive pulls in, negative shoves away. */
typedef struct zp_well_site
{
	zp_vec2 pos;
	float strength;
	float radius;
} zp_well_site;

/* A growable list of records in an arena. Its records are reached by index; a pointer to one lasts only until the next push. */
typedef struct zp_list
{
	void* p;
	size_t len;
	size_t cap;
} zp_list;

/* Appends one zeroed record of elem bytes to l, growing it in the arena; the record's index is *index. Where the arena refuses,
   returns NULL with the arena's `failed` set and l unchanged. A run of pushes may be checked once, through `failed`, after the
   run, provided nothing between reads the lists' lengths; spare capacity can still take a push after a refusal. */
void* zp_list_push(zp_list* l, dd_arena* arena, size_t elem, size_t* index);
/* Appends a copy of the elem bytes at record; false where the arena refuses, as zp_list_push. */
bool zp_list_append(zp_list* l, dd_arena* arena, const void* record, size_t elem);

zp_level_spec zp_level_spec_for(int32_t index);
const char* zp_archetype_name(int32_t archetype);
const char* zp_medal_name(int32_t medal);

typedef struct zp_field
{
	int32_t nx, ny;
	float cell;
	zp_vec2 min, max;
	float* v;       /* nx * ny: the signed field */
	float* base;    /* nx * ny: the terrain before the tunnels were carved */
	float* passage; /* nx * ny: the largest inscribed passage radius per cell */

	zp_list path;   /* zp_vec2: the spine's nodes */
	zp_list radii;  /* float: the spine's radii, one per node */
	zp_list rooms;  /* zp_vec2 */
	zp_list room_r; /* float */

	float surface_base, surf_amp;
	float entrance_x, entrance_y;

	/* Blueprint results. */
	zp_vec2 start_pos;
	zp_vec2 orb_pos;
	zp_vec2 reactor_pos;
	float escape_y;
	zp_list fuel_pos;     /* zp_vec2 */
	zp_list fuel_normal;  /* zp_vec2 */
	zp_list relic_pos;    /* zp_vec2 */
	zp_list relic_normal; /* zp_vec2 */
	zp_vec2 orb_normal;
	zp_vec2 reactor_normal;
	zp_list turrets;   /* zp_turret_site */
	zp_list mine_pos;  /* zp_vec2 */
	zp_list drone_pos; /* zp_vec2 */
	zp_list wells;     /* zp_well_site */
	zp_list props;     /* zp_prop_spec */
} zp_field;

/* Generates the full-resolution field of spec: its grid, lists and blueprint, in `arena`. `scratch` holds what the call needs
   only while it runs and is restored before it returns. False where an arena refuses: the field is partly built and must not be
   used, and the caller restores `arena`. */
bool zp_field_generate(zp_field* f, const zp_level_spec* spec, dd_arena* arena, dd_arena* scratch);
/* The coarse field the planet cards are drawn from: the same seed and carving on 3-unit cells against 2, without props. False
   where an arena refuses, as zp_field_generate. */
bool zp_field_generate_coarse(zp_field* f, const zp_level_spec* spec, dd_arena* arena, dd_arena* scratch);
/* Whether the ship can fly from the start to the orb and to the factory, and the orb out to the exit, over the open space it flies
   with: the check a generated blueprint must pass. False also where scratch refuses; the caller tells that from scratch's
   failed. */
bool zp_field_flyable(const zp_field* f, dd_arena* scratch);

float zp_field_sample(const zp_field* f, zp_vec2 p);
zp_vec2 zp_field_gradient(const zp_field* f, zp_vec2 p);
static inline bool zp_field_solid(const zp_field* f, zp_vec2 p)
{
	return zp_field_sample(f, p) > 0.0f;
}
/* True when no point of the segment from a to b is solid, as zp_field_solid reads the field. The walk is exact: it visits each
   grid cell the segment crosses and tests the bilinear field over the piece inside it, so a wall thinner than a cell cannot be
   stepped over. Line of sight and blasts both use it. */
bool zp_field_segment_clear(const zp_field* f, zp_vec2 a, zp_vec2 b);
/* Cheap sphere cast used by ship, pod and bullet collision. */
bool zp_field_sphere_hit(const zp_field* f, zp_vec2 p, float radius, zp_vec2* normal_out, float* depth_out);
float zp_field_at(const zp_field* f, int32_t x, int32_t y);
float zp_field_at_base(const zp_field* f, int32_t x, int32_t y);
/* Radius of the largest passage the point sits inside: what lets the cave be modelled as a half pipe instead of a bowl. */
float zp_field_radius_at(const zp_field* f, int32_t x, int32_t y);
/* Projects a point onto the nearest cave wall and returns the outward normal, so anything mounted reads as bolted to the 2D
   boundary. */
bool zp_field_snap_to_wall(const zp_field* f, zp_vec2 from, float standoff, zp_vec2* pos, zp_vec2* normal);
static inline zp_vec2 zp_field_cell_centre(const zp_field* f, int32_t x, int32_t y)
{
	return zp_v2(f->min.x + (float)x * f->cell, f->min.y + (float)y * f->cell);
}

/* 1 where the cavern is open, 0 in rock: the planet card, w by h. */
void zp_field_raster_thumb(const zp_field* f, uint8_t* out, int32_t w, int32_t h);

#endif
