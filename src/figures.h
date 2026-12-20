/* zpilot - every made and natural shape that lives on the play plane, generated here in code: the made figures, the ship and the
   orb. No sprites, no bitmaps. The figures are built once, into fixed storage. */
#ifndef ZP_FIGURES_H
#define ZP_FIGURES_H

#include "common.h"
#include "renderer.h"

/* The one key light, from the upper left of the play plane: the direction it comes from, not normalised. */
zp_vec2 zp_light_dir(void);

typedef enum zp_shade
{
	ZP_SHADE_FLAT,  /* one colour */
	ZP_SHADE_METAL, /* made: graded across by the key light, with a glint */
	ZP_SHADE_GLOW,  /* emits: a hot core out to its colour at the rim */
	ZP_SHADE_ROCK   /* natural: faceted from its centre, in the planet's stone */
} zp_shade;

/* A figure's parts are at most this many, and a part at most this many points (the largest, a well's ring, has 18). */
enum
{
	ZP_FIG_PARTS = 4,
	ZP_FIG_PTS = 20
};

typedef struct zp_part
{
	zp_vec2 pts[ZP_FIG_PTS]; /* local, y up, counter clockwise */
	uint8_t count;
	zp_vec4 colour;
	uint8_t shade; /* zp_shade */
	bool accent;   /* takes the instance's live colour: lamps, cores */
	bool outline;  /* a dark pixel rim, so it reads against the rock */
} zp_part;

/* A made or natural thing as polygons in its own frame: the drawing, not the collision shape, which is the physics'. */
typedef struct zp_figure
{
	zp_part parts[ZP_FIG_PARTS];
	uint8_t count;
} zp_figure;

/* What changes per instance and per frame. */
typedef struct zp_look
{
	zp_vec4 accent;
	float flash; /* a hit, toward white */
	float alpha;
	zp_vec4 rock; /* the planet's stone, for natural parts */
} zp_look;

void zp_draw_figure(zp_renderer* r, const zp_figure* s, zp_vec2 pos, float angle, zp_vec2 scale, const zp_look* look);
/* The ship: one lathed hull with three fins grown out of it, seen side on. It rolls about its long axis. */
void zp_draw_ship(zp_renderer* r, zp_vec2 pos, float angle, float roll, float scale, float heat, const zp_look* look);
/* The orb: a sphere whose equator band and its marks turn as it spins. */
void zp_draw_orb(zp_renderer* r, zp_vec2 pos, float spin, float glow);

zp_figure zp_build_pedestal(void);
zp_figure zp_build_fuel_cell(void);
zp_figure zp_build_turret_base(void);
zp_figure zp_build_turret_barrel(void);
zp_figure zp_build_factory(void);
zp_figure zp_build_factory_core(void);
zp_figure zp_build_mine(void);
zp_figure zp_build_drone(void);
zp_figure zp_build_well_ring(void);
zp_figure zp_build_well_core(void);
zp_figure zp_build_relic(void);
/* Physics props, built at unit size and scaled per instance, so one figure covers every drum, crate and slab the generator
   asks for. */
zp_figure zp_build_tank(void);
zp_figure zp_build_crate(void);
zp_figure zp_build_boulder(void);
zp_figure zp_build_slab(void);

#endif
