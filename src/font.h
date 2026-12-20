/* zpilot - stroke vector font. Glyphs are line segments, drawn as crisp quads over a hard drop shadow, the way a 16-bit title card
   was lettered. */
#ifndef ZP_FONT_H
#define ZP_FONT_H

#include "renderer.h"

/* Screen space, y down, from the top left of the first glyph. Text on a panel needs no shadow; text laid straight over the world
   takes one. */
void zp_draw_glyph_text(zp_renderer* r, const char* text, zp_vec2 top_left, float size, zp_vec4 colour, float thickness,
                        float spacing, bool shadow);
void zp_draw_glyph_text_centred(zp_renderer* r, const char* text, zp_vec2 centre_top, float size, zp_vec4 colour,
                                float thickness, float spacing, bool shadow);
/* Demo-scene chrome: a copper sky over a gold horizon across the letters, cut out of a dark outline. */
void zp_draw_chrome_text_centred(zp_renderer* r, const char* text, zp_vec2 centre_top, float size, float thickness,
                                 float spacing);
/* World space, y up, centred on centre. The stencilled labels on the props. */
void zp_draw_glyph_text_world(zp_renderer* r, const char* text, zp_vec2 centre, float size, zp_vec4 colour,
                              float thickness, float spacing);
float zp_glyph_text_width(const char* text, float size, float spacing);

#endif
