/* zpilot - the 2D renderer. A camera that pans and zooms over the play plane but never rotates, and the few primitives the game
   draws everything with: crisp polygons, gradients, glows, outlines and blocks, recorded into a draw list. */
#ifndef ZP_RENDERER_H
#define ZP_RENDERER_H

#include "common.h"
#include "libdesktop/base.h"
#include "libdesktop/draw/list.h"

/* An Amiga's palette registers held four bits a channel. Solid colours are snapped to that grid, which is most of what gives the
   screen its era. */
zp_vec4 zp_ocs(float r, float g, float b, float a);
zp_vec4 zp_ocs3(zp_vec3 c, float a);
/* 0xRRGGBB, snapped the same way. */
zp_vec4 zp_hex(uint32_t rgb, float a);
zp_vec4 zp_mix(zp_vec4 a, zp_vec4 b, float t);
zp_vec4 zp_scale_colour(zp_vec4 c, float k); /* brightness, alpha kept */
zp_vec4 zp_with_alpha(zp_vec4 c, float a);
/* Effects are authored brighter than white; this rolls them into range, the hottest going white rather than clipping one channel
   at a time. */
zp_vec4 zp_hot(zp_vec3 hdr, float a);

typedef enum zp_fill_kind
{
	ZP_FILL_SOLID,
	ZP_FILL_LINEAR,
	ZP_FILL_RADIAL
} zp_fill_kind;

/* What fills a shape. Its points are in the space the shape is given in - world units for the world calls, pixels for the
   screen ones - and the camera carries them with the shape. */
typedef struct zp_fill
{
	zp_fill_kind kind;
	zp_vec4 a, b;
	zp_vec2 from, to;
	float radius;
} zp_fill;

zp_fill zp_fill_solid(zp_vec4 c);
zp_fill zp_fill_linear(zp_vec2 from, zp_vec4 a, zp_vec2 to, zp_vec4 b);
zp_fill zp_fill_radial(zp_vec2 centre, float radius, zp_vec4 inner, zp_vec4 outer);

/* The camera and the recorder. A renderer lives in the game and is begun for each paint; its scratch arena holds the points of
   the shapes it records, and the paint that began it restores that arena when it has done. */
typedef struct zp_renderer
{
	draw_recorder* rec;
	dd_arena* scratch;
	ld_rect bounds;
	zp_vec2 half;
	zp_vec2 cam;
	float dist;
	float scale;
} zp_renderer;

/* Half the view's height per unit of distance between the camera and the play plane: a 50 degree lens. */
static const float ZP_VIEW_SLOPE = 0.4642f;

void zp_renderer_begin(zp_renderer* r, draw_recorder* rec, ld_rect bounds, dd_arena* scratch);
void zp_renderer_end(zp_renderer* r);

static inline float zp_renderer_width(const zp_renderer* r)
{
	return (float)(r->bounds.right - r->bounds.left);
}
static inline float zp_renderer_height(const zp_renderer* r)
{
	return (float)(r->bounds.bottom - r->bounds.top);
}

/* The camera stands `distance` in front of the plane, centred on `centre`. Distance only zooms the plane; it also sets how much
   slower things behind the plane slide by. */
void zp_renderer_set_camera(zp_renderer* r, zp_vec2 centre, float distance);
static inline zp_vec2 zp_renderer_camera_centre(const zp_renderer* r)
{
	return r->cam;
}
static inline float zp_renderer_scale(const zp_renderer* r)
{
	return r->scale; /* pixels per world unit on the plane */
}
static inline float zp_renderer_scale_at(const zp_renderer* r, float depth)
{
	return r->scale * r->dist / (r->dist + depth);
}
static inline zp_vec2 zp_renderer_to_screen(const zp_renderer* r, zp_vec2 world)
{
	return zp_v2(r->half.x + (world.x - r->cam.x) * r->scale, r->half.y - (world.y - r->cam.y) * r->scale);
}
/* A point `depth` units behind the plane (in front of it if negative), in perspective. */
zp_vec2 zp_renderer_to_screen_depth(const zp_renderer* r, zp_vec2 world, float depth);
static inline zp_vec2 zp_renderer_to_world(const zp_renderer* r, zp_vec2 screen)
{
	return zp_v2(r->cam.x + (screen.x - r->half.x) / r->scale, r->cam.y - (screen.y - r->half.y) / r->scale);
}
/* The plane's visible box, grown by margin world units. */
void zp_renderer_view_box(const zp_renderer* r, float margin, zp_vec2* lo, zp_vec2* hi);
bool zp_renderer_visible(const zp_renderer* r, zp_vec2 lo, zp_vec2 hi, float margin);

/* World space: points in world units, y up. Borders are in pixels, so an outline stays one crisp pixel at every zoom. */
void zp_renderer_poly(zp_renderer* r, const zp_vec2* pts, size_t n, zp_fill fill, zp_vec4 border, float border_px,
                      bool smooth);
/* A soft disc that fades to nothing at its rim. */
void zp_renderer_glow(zp_renderer* r, zp_vec2 centre, float radius, zp_vec4 colour);
void zp_renderer_ring(zp_renderer* r, zp_vec2 centre, float radius, float width_px, zp_vec4 colour, int32_t segments);
void zp_renderer_line(zp_renderer* r, zp_vec2 a, zp_vec2 b, float width_px, zp_vec4 colour);
void zp_renderer_block(zp_renderer* r, zp_vec2 centre, float size_px, zp_vec4 colour);
/* An axis aligned box, covering exactly the pixels a crisp polygon of the same corners would, at a fifth of the cost. */
void zp_renderer_box(zp_renderer* r, zp_vec2 lo, zp_vec2 hi, zp_vec4 colour);

/* Screen space: pixels from the canvas's top left, y down. */
void zp_renderer_rect(zp_renderer* r, float x, float y, float w, float h, zp_vec4 colour);
void zp_renderer_screen_poly(zp_renderer* r, const zp_vec2* pts, size_t n, zp_fill fill, zp_vec4 border,
                             float border_px, bool smooth);
void zp_renderer_screen_line(zp_renderer* r, zp_vec2 a, zp_vec2 b, float width, zp_vec4 colour);
void zp_renderer_clip(zp_renderer* r, float x, float y, float w, float h);
void zp_renderer_unclip(zp_renderer* r);

#endif
