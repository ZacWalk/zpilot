/* zpilot - the 2D renderer over libdesktop's draw list. Every call here records into the recorder the paint began with. */
#include "renderer.h"

#include <string.h>

/* An Amiga's palette registers held four bits: snapped to fifteenths, half away from zero, as roundf does. */
static float zp_snap4(float v)
{
	return roundf(zp_saturatef(v) * 15.0f) / 15.0f;
}

static float zp_roll(float v)
{
	return 1.0f - expf(-1.1f * zp_maxf(0.0f, v));
}

static ld_rect rect_of(int32_t left, int32_t top, int32_t right, int32_t bottom)
{
	ld_rect r;
	r.left = left;
	r.top = top;
	r.right = right;
	r.bottom = bottom;
	return r;
}

zp_vec4 zp_ocs(float r, float g, float b, float a)
{
	return zp_v4(zp_snap4(r), zp_snap4(g), zp_snap4(b), zp_saturatef(a));
}

zp_vec4 zp_ocs3(zp_vec3 c, float a)
{
	return zp_ocs(c.x, c.y, c.z, a);
}

zp_vec4 zp_hex(uint32_t rgb, float a)
{
	return zp_ocs((float)((rgb >> 16) & 0xFF) / 255.0f, (float)((rgb >> 8) & 0xFF) / 255.0f,
	              (float)(rgb & 0xFF) / 255.0f, a);
}

zp_vec4 zp_mix(zp_vec4 a, zp_vec4 b, float t)
{
	return zp_lerp4(a, b, zp_saturatef(t));
}

zp_vec4 zp_scale_colour(zp_vec4 c, float k)
{
	return zp_v4(c.x * k, c.y * k, c.z * k, c.w);
}

zp_vec4 zp_with_alpha(zp_vec4 c, float a)
{
	return zp_v4(c.x, c.y, c.z, a);
}

zp_vec4 zp_hot(zp_vec3 hdr, float a)
{
	return zp_v4(zp_roll(hdr.x), zp_roll(hdr.y), zp_roll(hdr.z), zp_saturatef(a));
}

zp_fill zp_fill_solid(zp_vec4 c)
{
	zp_fill f;
	memset(&f, 0, sizeof f);
	f.a = c;
	f.b = c;
	return f;
}

zp_fill zp_fill_linear(zp_vec2 from, zp_vec4 a, zp_vec2 to, zp_vec4 b)
{
	zp_fill f;
	memset(&f, 0, sizeof f);
	f.kind = ZP_FILL_LINEAR;
	f.a = a;
	f.b = b;
	f.from = from;
	f.to = to;
	return f;
}

zp_fill zp_fill_radial(zp_vec2 centre, float radius, zp_vec4 inner, zp_vec4 outer)
{
	zp_fill f;
	memset(&f, 0, sizeof f);
	f.kind = ZP_FILL_RADIAL;
	f.a = inner;
	f.b = outer;
	f.from = centre;
	f.radius = radius;
	return f;
}

void zp_renderer_begin(zp_renderer* r, draw_recorder* rec, ld_rect bounds, dd_arena* scratch)
{
	r->rec = rec;
	r->scratch = scratch;
	r->bounds = bounds;
	r->half = zp_v2((float)(bounds.right - bounds.left) * 0.5f, (float)(bounds.bottom - bounds.top) * 0.5f);
	zp_renderer_set_camera(r, r->cam, r->dist);
}

void zp_renderer_end(zp_renderer* r)
{
	r->rec = NULL;
}

void zp_renderer_set_camera(zp_renderer* r, zp_vec2 centre, float distance)
{
	r->cam = centre;
	r->dist = zp_maxf(1.0f, distance);
	r->scale = zp_maxf(1.0f, r->half.y) / (r->dist * ZP_VIEW_SLOPE);
}

zp_vec2 zp_renderer_to_screen_depth(const zp_renderer* r, zp_vec2 world, float depth)
{
	const float k = zp_renderer_scale_at(r, depth);
	return zp_v2(r->half.x + (world.x - r->cam.x) * k, r->half.y - (world.y - r->cam.y) * k);
}

void zp_renderer_view_box(const zp_renderer* r, float margin, zp_vec2* lo, zp_vec2* hi)
{
	const float hw = r->half.x / r->scale + margin, hh = r->half.y / r->scale + margin;
	*lo = zp_v2(r->cam.x - hw, r->cam.y - hh);
	*hi = zp_v2(r->cam.x + hw, r->cam.y + hh);
}

bool zp_renderer_visible(const zp_renderer* r, zp_vec2 lo, zp_vec2 hi, float margin)
{
	zp_vec2 vlo, vhi;
	zp_renderer_view_box(r, margin, &vlo, &vhi);
	return hi.x >= vlo.x && lo.x <= vhi.x && hi.y >= vlo.y && lo.y <= vhi.y;
}

/* ---- Recording ------------------------------------------------------------------------------------------------------ */

static draw_color to_colour(zp_vec4 c)
{
	draw_color d;
	d.r = zp_saturatef(c.x);
	d.g = zp_saturatef(c.y);
	d.b = zp_saturatef(c.z);
	d.a = zp_saturatef(c.w);
	return d;
}

static ld_pointf out_point(const zp_renderer* r, zp_vec2 screen)
{
	ld_pointf p;
	p.x = (float)r->bounds.left + screen.x;
	p.y = (float)r->bounds.top + screen.y;
	return p;
}

/* The paint of a fill, in the target's pixels: world fills are carried through the camera with their shape. */
static draw_paint to_paint(const zp_renderer* r, zp_fill f, bool world)
{
	switch (f.kind)
	{
	case ZP_FILL_LINEAR:
	{
		zp_vec2 from = world ? zp_renderer_to_screen(r, f.from) : f.from;
		zp_vec2 to = world ? zp_renderer_to_screen(r, f.to) : f.to;
		return draw_paint_linear(out_point(r, from), to_colour(f.a), out_point(r, to), to_colour(f.b));
	}
	case ZP_FILL_RADIAL:
	{
		zp_vec2 at = world ? zp_renderer_to_screen(r, f.from) : f.from;
		float radius = f.radius * (world ? r->scale : 1.0f);
		return draw_paint_radial(out_point(r, at), radius, to_colour(f.a), to_colour(f.b));
	}
	case ZP_FILL_SOLID: return draw_paint_solid(to_colour(f.a));
	}
	return draw_paint_solid(to_colour(f.a));
}

/* pts holds the outline already in the target's pixels. */
static void emit(zp_renderer* r, const ld_pointf* pts, size_t n, zp_fill fill, bool world, zp_vec4 border,
                 float border_px, bool smooth)
{
	if (r->rec == NULL || n < 3)
	{
		return;
	}
	draw_polygon_style style;
	memset(&style, 0, sizeof style);
	style.fill = to_paint(r, fill, world);
	style.crisp = !smooth;
	if (border.w > 0.0f && border_px > 0.0f)
	{
		style.border = to_colour(border);
		style.border_width = border_px;
	}
	draw_pointf_view outline;
	outline.p = pts;
	outline.len = n;
	draw_list_polygon(r->rec, outline, &style);
}

/* Points, already mapped to the target's pixels by `map`, into the scratch arena; NULL where it refuses, which leaves the shape
   out and the arena's failed flag set. */
static ld_pointf* scratch_out(zp_renderer* r, size_t n)
{
	return dd_arena_array(r->scratch, n, sizeof(ld_pointf), 4);
}

void zp_renderer_poly(zp_renderer* r, const zp_vec2* pts, size_t n, zp_fill fill, zp_vec4 border, float border_px,
                      bool smooth)
{
	if (r->rec == NULL || n < 3)
	{
		return;
	}
	ld_pointf* out = scratch_out(r, n);
	if (out == NULL)
	{
		return;
	}
	for (size_t i = 0; i < n; ++i)
	{
		out[i] = out_point(r, zp_renderer_to_screen(r, pts[i]));
	}
	emit(r, out, n, fill, true, border, border_px, smooth);
}

void zp_renderer_glow(zp_renderer* r, zp_vec2 centre, float radius, zp_vec4 colour)
{
	if (radius <= 0.0f || colour.w <= 0.0f)
	{
		return;
	}
	const zp_vec2 c = zp_renderer_to_screen(r, centre);
	const float rad = radius * r->scale;
	if (c.x + rad < 0 || c.y + rad < 0 || c.x - rad > zp_renderer_width(r) || c.y - rad > zp_renderer_height(r))
	{
		return;
	}
	/* An octagon around the circle: the gradient is transparent past its rim. */
	const float k = rad * 1.0824f;
	ld_pointf* out = scratch_out(r, 8);
	if (out == NULL)
	{
		return;
	}
	for (int i = 0; i < 8; ++i)
	{
		const float a = ZP_TAU * ((float)i + 0.5f) / 8.0f;
		out[i] = out_point(r, zp_v2(c.x + cosf(a) * k, c.y + sinf(a) * k));
	}
	emit(r, out, 8, zp_fill_radial(c, rad, colour, zp_with_alpha(colour, 0.0f)), false, zp_v4(0, 0, 0, 0), 0, false);
}

void zp_renderer_ring(zp_renderer* r, zp_vec2 centre, float radius, float width_px, zp_vec4 colour, int32_t segments)
{
	if (radius <= 0.0f || colour.w <= 0.0f || width_px <= 0.0f)
	{
		return;
	}
	const zp_vec2 c = zp_renderer_to_screen(r, centre);
	const float rad = radius * r->scale;
	if (c.x + rad < -width_px || c.y + rad < -width_px || c.x - rad > zp_renderer_width(r) + width_px ||
	    c.y - rad > zp_renderer_height(r) + width_px)
	{
		return;
	}
	ld_pointf* out = scratch_out(r, (size_t)segments);
	if (out == NULL)
	{
		return;
	}
	for (int32_t i = 0; i < segments; ++i)
	{
		const float a = ZP_TAU * (float)i / (float)segments;
		out[i] = out_point(r, zp_v2(c.x + cosf(a) * rad, c.y + sinf(a) * rad));
	}
	emit(r, out, (size_t)segments, zp_fill_solid(zp_v4(0, 0, 0, 0)), false, colour, width_px, false);
}

void zp_renderer_line(zp_renderer* r, zp_vec2 a, zp_vec2 b, float width_px, zp_vec4 colour)
{
	zp_renderer_screen_line(r, zp_renderer_to_screen(r, a), zp_renderer_to_screen(r, b), width_px, colour);
}

void zp_renderer_block(zp_renderer* r, zp_vec2 centre, float size_px, zp_vec4 colour)
{
	const zp_vec2 c = zp_renderer_to_screen(r, centre);
	const float h = zp_maxf(0.5f, size_px * 0.5f);
	zp_renderer_rect(r, c.x - h, c.y - h, h * 2.0f, h * 2.0f, colour);
}

void zp_renderer_box(zp_renderer* r, zp_vec2 lo, zp_vec2 hi, zp_vec4 colour)
{
	if (r->rec == NULL || colour.w <= 0.0f)
	{
		return;
	}
	/* A crisp polygon fills the pixels whose centres are inside it, its left and top edges included; so does this, so the two
	   tile without a seam. */
	const zp_vec2 a = zp_renderer_to_screen(r, zp_v2(lo.x, hi.y)), b = zp_renderer_to_screen(r, zp_v2(hi.x, lo.y));
	const int32_t l = (int32_t)ceilf(a.x - 0.5f), t = (int32_t)ceilf(a.y - 0.5f);
	const int32_t rt = (int32_t)ceilf(b.x - 0.5f), btm = (int32_t)ceilf(b.y - 0.5f);
	if (rt <= l || btm <= t || rt < 0 || btm < 0 || l > r->bounds.right - r->bounds.left ||
	    t > r->bounds.bottom - r->bounds.top)
	{
		return;
	}
	draw_list_fill_rect(r->rec,
	                    rect_of(r->bounds.left + l, r->bounds.top + t, r->bounds.left + rt, r->bounds.top + btm),
	                    to_colour(colour));
}

void zp_renderer_rect(zp_renderer* r, float x, float y, float w, float h, zp_vec4 colour)
{
	if (r->rec == NULL || colour.w <= 0.0f || w <= 0.0f || h <= 0.0f)
	{
		return;
	}
	const int32_t l = (int32_t)floorf(x + 0.5f), t = (int32_t)floorf(y + 0.5f);
	const int32_t rt = zp_maxi(l + 1, (int32_t)floorf(x + w + 0.5f));
	const int32_t b = zp_maxi(t + 1, (int32_t)floorf(y + h + 0.5f));
	if (rt < 0 || b < 0 || l > r->bounds.right - r->bounds.left || t > r->bounds.bottom - r->bounds.top)
	{
		return;
	}
	draw_list_fill_rect(r->rec, rect_of(r->bounds.left + l, r->bounds.top + t, r->bounds.left + rt, r->bounds.top + b),
	                    to_colour(colour));
}

void zp_renderer_screen_poly(zp_renderer* r, const zp_vec2* pts, size_t n, zp_fill fill, zp_vec4 border,
                             float border_px, bool smooth)
{
	if (r->rec == NULL || n < 3)
	{
		return;
	}
	ld_pointf* out = scratch_out(r, n);
	if (out == NULL)
	{
		return;
	}
	for (size_t i = 0; i < n; ++i)
	{
		out[i] = out_point(r, pts[i]);
	}
	emit(r, out, n, fill, false, border, border_px, smooth);
}

void zp_renderer_screen_line(zp_renderer* r, zp_vec2 a, zp_vec2 b, float width, zp_vec4 colour)
{
	if (colour.w <= 0.0f || width <= 0.0f)
	{
		return;
	}
	zp_vec2 d = zp_sub2(b, a);
	const float len = zp_length2(d);
	d = len > 1e-4f ? zp_div2(d, len) : zp_v2(1, 0);
	const float h = width * 0.5f;
	const zp_vec2 n = zp_mul2(zp_perp2(d), h), e = zp_mul2(d, h);
	const zp_vec2 quad[4] = {zp_add2(zp_sub2(a, e), n), zp_sub2(zp_add2(b, e), zp_neg2(n)), zp_sub2(zp_add2(b, e), n),
	                         zp_sub2(zp_sub2(a, e), n)};
	zp_renderer_screen_poly(r, quad, 4, zp_fill_solid(colour), zp_v4(0, 0, 0, 0), 0, false);
}

void zp_renderer_clip(zp_renderer* r, float x, float y, float w, float h)
{
	if (r->rec == NULL)
	{
		return;
	}
	draw_list_clip_push(r->rec, rect_of(r->bounds.left + (int32_t)floorf(x), r->bounds.top + (int32_t)floorf(y),
	                                    r->bounds.left + (int32_t)ceilf(x + w), r->bounds.top + (int32_t)ceilf(y + h)));
}

void zp_renderer_unclip(zp_renderer* r)
{
	if (r->rec != NULL)
	{
		draw_list_clip_pop(r->rec);
	}
}
