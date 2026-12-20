/* zpilot - the stroke font: each glyph a list of strokes in a unit box, drawn as bars and quads. The coordinates are the game's. */
#include "font.h"
#include "field.h"

#include <string.h>

typedef struct zp_stroke
{
	float x0, y0, x1, y1;
} zp_stroke;

static const zp_stroke gA[] = {{0, 0, .5f, 1}, {.5f, 1, 1, 0}, {.15f, .3f, .85f, .3f}};
static const zp_stroke gB[] = {{0, 0, 0, 1},         {0, 1, .8f, 1},      {.8f, 1, 1, .8f}, {1, .8f, .8f, .55f},
                               {.8f, .55f, 0, .55f}, {.8f, .55f, 1, .3f}, {1, .3f, .8f, 0}, {.8f, 0, 0, 0}};
static const zp_stroke gC[] = {{1, .85f, .75f, 1}, {.75f, 1, .25f, 1}, {.25f, 1, 0, .75f}, {0, .75f, 0, .25f},
                               {0, .25f, .25f, 0}, {.25f, 0, .75f, 0}, {.75f, 0, 1, .15f}};
static const zp_stroke gD[] = {{0, 0, 0, 1},     {0, 1, .7f, 1},   {.7f, 1, 1, .7f},
                               {1, .7f, 1, .3f}, {1, .3f, .7f, 0}, {.7f, 0, 0, 0}};
static const zp_stroke gE[] = {{1, 1, 0, 1}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, .5f, .7f, .5f}};
static const zp_stroke gF[] = {{1, 1, 0, 1}, {0, 1, 0, 0}, {0, .55f, .7f, .55f}};
static const zp_stroke gG[] = {{1, .85f, .75f, 1}, {.75f, 1, .25f, 1}, {.25f, 1, 0, .75f},
                               {0, .75f, 0, .25f}, {0, .25f, .25f, 0}, {.25f, 0, .8f, 0},
                               {.8f, 0, 1, .2f},   {1, .2f, 1, .45f},  {1, .45f, .55f, .45f}};
static const zp_stroke gH[] = {{0, 0, 0, 1}, {1, 0, 1, 1}, {0, .5f, 1, .5f}};
static const zp_stroke gI[] = {{.2f, 1, .8f, 1}, {.5f, 1, .5f, 0}, {.2f, 0, .8f, 0}};
static const zp_stroke gJ[] = {{.8f, 1, .8f, .25f}, {.8f, .25f, .6f, 0}, {.6f, 0, .25f, 0}, {.25f, 0, 0, .25f}};
static const zp_stroke gK[] = {{0, 0, 0, 1}, {1, 1, 0, .45f}, {.35f, .62f, 1, 0}};
static const zp_stroke gL[] = {{0, 1, 0, 0}, {0, 0, 1, 0}};
static const zp_stroke gM[] = {{0, 0, 0, 1}, {0, 1, .5f, .45f}, {.5f, .45f, 1, 1}, {1, 1, 1, 0}};
static const zp_stroke gN[] = {{0, 0, 0, 1}, {0, 1, 1, 0}, {1, 0, 1, 1}};
static const zp_stroke gO[] = {{.25f, 1, .75f, 1}, {.75f, 1, 1, .75f}, {1, .75f, 1, .25f}, {1, .25f, .75f, 0},
                               {.75f, 0, .25f, 0}, {.25f, 0, 0, .25f}, {0, .25f, 0, .75f}, {0, .75f, .25f, 1}};
static const zp_stroke gP[] = {{0, 0, 0, 1},
                               {0, 1, .8f, 1},
                               {.8f, 1, 1, .8f},
                               {1, .8f, .8f, .55f},
                               {.8f, .55f, 0, .55f}};
static const zp_stroke gQ[] = {{.25f, 1, .75f, 1}, {.75f, 1, 1, .75f}, {1, .75f, 1, .25f},
                               {1, .25f, .75f, 0}, {.75f, 0, .25f, 0}, {.25f, 0, 0, .25f},
                               {0, .25f, 0, .75f}, {0, .75f, .25f, 1}, {.6f, .28f, 1, -.05f}};
static const zp_stroke gR[] = {{0, 0, 0, 1},        {0, 1, .8f, 1},       {.8f, 1, 1, .8f},
                               {1, .8f, .8f, .55f}, {.8f, .55f, 0, .55f}, {.45f, .55f, 1, 0}};
static const zp_stroke gS[] = {{1, .85f, .75f, 1},  {.75f, 1, .25f, 1},    {.25f, 1, 0, .8f},
                               {0, .8f, .2f, .56f}, {.2f, .56f, .8f, .5f}, {.8f, .5f, 1, .25f},
                               {1, .25f, .75f, 0},  {.75f, 0, .25f, 0},    {.25f, 0, 0, .15f}};
static const zp_stroke gT[] = {{0, 1, 1, 1}, {.5f, 1, .5f, 0}};
static const zp_stroke gU[] = {{0, 1, 0, .25f},
                               {0, .25f, .25f, 0},
                               {.25f, 0, .75f, 0},
                               {.75f, 0, 1, .25f},
                               {1, .25f, 1, 1}};
static const zp_stroke gV[] = {{0, 1, .5f, 0}, {.5f, 0, 1, 1}};
static const zp_stroke gW[] = {{0, 1, .2f, 0}, {.2f, 0, .5f, .6f}, {.5f, .6f, .8f, 0}, {.8f, 0, 1, 1}};
static const zp_stroke gX[] = {{0, 0, 1, 1}, {0, 1, 1, 0}};
static const zp_stroke gY[] = {{0, 1, .5f, .5f}, {1, 1, .5f, .5f}, {.5f, .5f, .5f, 0}};
static const zp_stroke gZ[] = {{0, 1, 1, 1}, {1, 1, 0, 0}, {0, 0, 1, 0}};

static const zp_stroke g0[] = {{.25f, 1, .75f, 1}, {.75f, 1, 1, .75f}, {1, .75f, 1, .25f},
                               {1, .25f, .75f, 0}, {.75f, 0, .25f, 0}, {.25f, 0, 0, .25f},
                               {0, .25f, 0, .75f}, {0, .75f, .25f, 1}, {.15f, .2f, .85f, .8f}};
static const zp_stroke g1[] = {{.2f, .8f, .5f, 1}, {.5f, 1, .5f, 0}, {.2f, 0, .8f, 0}};
static const zp_stroke g2[] = {{0, .8f, .25f, 1},
                               {.25f, 1, .75f, 1},
                               {.75f, 1, 1, .75f},
                               {1, .75f, 0, 0},
                               {0, 0, 1, 0}};
static const zp_stroke g3[] = {{0, 1, 1, 1},       {1, 1, .5f, .52f},  {.5f, .52f, 1, .28f},
                               {1, .28f, .75f, 0}, {.75f, 0, .25f, 0}, {.25f, 0, 0, .15f}};
static const zp_stroke g4[] = {{.75f, 0, .75f, 1}, {.75f, 1, 0, .35f}, {0, .35f, 1, .35f}};
static const zp_stroke g5[] = {{1, 1, 0, 1},      {0, 1, 0, .55f},   {0, .55f, .7f, .55f}, {.7f, .55f, 1, .35f},
                               {1, .35f, 1, .2f}, {1, .2f, .75f, 0}, {.75f, 0, .2f, 0},    {.2f, 0, 0, .15f}};
static const zp_stroke g6[] = {{.9f, .9f, .6f, 1}, {.6f, 1, .2f, 1},    {.2f, 1, 0, .7f},
                               {0, .7f, 0, .25f},  {0, .25f, .25f, 0},  {.25f, 0, .7f, 0},
                               {.7f, 0, 1, .25f},  {1, .25f, .7f, .5f}, {.7f, .5f, 0, .5f}};
static const zp_stroke g7[] = {{0, 1, 1, 1}, {1, 1, .35f, 0}};
static const zp_stroke g8[] = {{.25f, 1, .75f, 1}, {.75f, 1, 1, .75f}, {1, .75f, 1, .25f},
                               {1, .25f, .75f, 0}, {.75f, 0, .25f, 0}, {.25f, 0, 0, .25f},
                               {0, .25f, 0, .75f}, {0, .75f, .25f, 1}, {.05f, .5f, .95f, .5f}};
static const zp_stroke g9[] = {{.1f, .1f, .4f, 0}, {.4f, 0, .8f, 0},    {.8f, 0, 1, .3f},
                               {1, .3f, 1, .75f},  {1, .75f, .75f, 1},  {.75f, 1, .3f, 1},
                               {.3f, 1, 0, .75f},  {0, .75f, .3f, .5f}, {.3f, .5f, 1, .5f}};

/* A short upright bar, as the dots of ! and ? are, so a full stop never reads as a comma. */
static const zp_stroke gDot[] = {{.5f, .12f, .5f, .02f}};
static const zp_stroke gComma[] = {{.55f, .14f, .3f, -.12f}};
static const zp_stroke gColon[] = {{.38f, .62f, .62f, .62f}, {.38f, .18f, .62f, .18f}};
static const zp_stroke gDash[] = {{.1f, .5f, .9f, .5f}};
static const zp_stroke gPlus[] = {{.1f, .5f, .9f, .5f}, {.5f, .12f, .5f, .88f}};
static const zp_stroke gSlash[] = {{0, 0, 1, 1}};
static const zp_stroke gBang[] = {{.5f, 1, .5f, .3f}, {.5f, .12f, .5f, .02f}};
static const zp_stroke gQuery[] = {{0, .8f, .25f, 1},       {.25f, 1, .7f, 1},     {.7f, 1, .95f, .75f},
                                   {.95f, .75f, .5f, .45f}, {.5f, .45f, .5f, .3f}, {.5f, .14f, .5f, .04f}};
static const zp_stroke gPct[] = {{0, 0, 1, 1},
                                 {0, .78f, .22f, 1},
                                 {.22f, 1, 0, .78f},
                                 {.78f, 0, 1, .22f},
                                 {1, .22f, .78f, 0}};
static const zp_stroke gLP[] = {{.7f, 1, .3f, .7f}, {.3f, .7f, .3f, .3f}, {.3f, .3f, .7f, 0}};
static const zp_stroke gRP[] = {{.3f, 1, .7f, .7f}, {.7f, .7f, .7f, .3f}, {.7f, .3f, .3f, 0}};
static const zp_stroke gLT[] = {{.8f, 1, .2f, .5f}, {.2f, .5f, .8f, 0}};
static const zp_stroke gGT[] = {{.2f, 1, .8f, .5f}, {.8f, .5f, .2f, 0}};
static const zp_stroke gStar[] = {{.5f, .15f, .5f, .85f}, {.12f, .32f, .88f, .68f}, {.88f, .32f, .12f, .68f}};
static const zp_stroke gEq[] = {{.1f, .66f, .9f, .66f}, {.1f, .34f, .9f, .34f}};
static const zp_stroke gUnd[] = {{0, 0, 1, 0}};

/* The glyphs by the character they draw. */
typedef struct zp_glyph_entry
{
	char c;
	const zp_stroke* s;
	size_t n;
} zp_glyph_entry;

static const zp_glyph_entry kGlyphs[] = {
	{'A', gA, sizeof gA / sizeof gA[0]},
	{'B', gB, sizeof gB / sizeof gB[0]},
	{'C', gC, sizeof gC / sizeof gC[0]},
	{'D', gD, sizeof gD / sizeof gD[0]},
	{'E', gE, sizeof gE / sizeof gE[0]},
	{'F', gF, sizeof gF / sizeof gF[0]},
	{'G', gG, sizeof gG / sizeof gG[0]},
	{'H', gH, sizeof gH / sizeof gH[0]},
	{'I', gI, sizeof gI / sizeof gI[0]},
	{'J', gJ, sizeof gJ / sizeof gJ[0]},
	{'K', gK, sizeof gK / sizeof gK[0]},
	{'L', gL, sizeof gL / sizeof gL[0]},
	{'M', gM, sizeof gM / sizeof gM[0]},
	{'N', gN, sizeof gN / sizeof gN[0]},
	{'O', gO, sizeof gO / sizeof gO[0]},
	{'P', gP, sizeof gP / sizeof gP[0]},
	{'Q', gQ, sizeof gQ / sizeof gQ[0]},
	{'R', gR, sizeof gR / sizeof gR[0]},
	{'S', gS, sizeof gS / sizeof gS[0]},
	{'T', gT, sizeof gT / sizeof gT[0]},
	{'U', gU, sizeof gU / sizeof gU[0]},
	{'V', gV, sizeof gV / sizeof gV[0]},
	{'W', gW, sizeof gW / sizeof gW[0]},
	{'X', gX, sizeof gX / sizeof gX[0]},
	{'Y', gY, sizeof gY / sizeof gY[0]},
	{'Z', gZ, sizeof gZ / sizeof gZ[0]},
	{'0', g0, sizeof g0 / sizeof g0[0]},
	{'1', g1, sizeof g1 / sizeof g1[0]},
	{'2', g2, sizeof g2 / sizeof g2[0]},
	{'3', g3, sizeof g3 / sizeof g3[0]},
	{'4', g4, sizeof g4 / sizeof g4[0]},
	{'5', g5, sizeof g5 / sizeof g5[0]},
	{'6', g6, sizeof g6 / sizeof g6[0]},
	{'7', g7, sizeof g7 / sizeof g7[0]},
	{'8', g8, sizeof g8 / sizeof g8[0]},
	{'9', g9, sizeof g9 / sizeof g9[0]},
	{'.', gDot, sizeof gDot / sizeof gDot[0]},
	{',', gComma, sizeof gComma / sizeof gComma[0]},
	{':', gColon, sizeof gColon / sizeof gColon[0]},
	{'-', gDash, sizeof gDash / sizeof gDash[0]},
	{'+', gPlus, sizeof gPlus / sizeof gPlus[0]},
	{'/', gSlash, sizeof gSlash / sizeof gSlash[0]},
	{'!', gBang, sizeof gBang / sizeof gBang[0]},
	{'?', gQuery, sizeof gQuery / sizeof gQuery[0]},
	{'%', gPct, sizeof gPct / sizeof gPct[0]},
	{'(', gLP, sizeof gLP / sizeof gLP[0]},
	{')', gRP, sizeof gRP / sizeof gRP[0]},
	{'<', gLT, sizeof gLT / sizeof gLT[0]},
	{'>', gGT, sizeof gGT / sizeof gGT[0]},
	{'*', gStar, sizeof gStar / sizeof gStar[0]},
	{'=', gEq, sizeof gEq / sizeof gEq[0]},
	{'_', gUnd, sizeof gUnd / sizeof gUnd[0]},
};

/* The strokes of a character, upper case for a lower case letter; none for a character the font does not have. */
static const zp_glyph_entry* lookup_glyph(char c)
{
	if (c >= 'a' && c <= 'z')
	{
		c = (char)(c - 'a' + 'A');
	}
	for (size_t i = 0; i < sizeof kGlyphs / sizeof kGlyphs[0]; ++i)
	{
		if (kGlyphs[i].c == c)
		{
			return &kGlyphs[i];
		}
	}
	return NULL;
}

/* One stroke in screen space: its ends, square capped by half its width so the corners of a glyph close without a seam. */
typedef struct zp_bar
{
	zp_vec2 a, b;
	float h;
	bool square; /* runs along an axis, so it is a plain rectangle */
} zp_bar;

static void text_bars(const char* text, zp_vec2 top_left, float size, float width, float spacing, zp_list* out,
                      dd_arena* a)
{
	out->len = 0;
	float x = top_left.x;
	const float w = size * (spacing - 0.14f);
	for (const char* p = text; *p; ++p, x += size * spacing)
	{
		const zp_glyph_entry* g = lookup_glyph(*p);
		if (g == NULL)
		{
			continue;
		}
		for (size_t i = 0; i < g->n; ++i)
		{
			const zp_stroke s = g->s[i];
			zp_bar bar;
			bar.a = zp_v2(x + s.x0 * w, top_left.y + (1.0f - s.y0) * size);
			bar.b = zp_v2(x + s.x1 * w, top_left.y + (1.0f - s.y1) * size);
			bar.h = width * 0.5f;
			bar.square = s.x0 == s.x1 || s.y0 == s.y1;
			/* Refused, the text stops short; the frame arena's failed flag reports it. */
			if (!zp_list_append(out, a, &bar, sizeof bar))
			{
				return;
			}
		}
	}
}

static void draw_bar(zp_renderer* r, const zp_bar* bar, zp_vec2 offset, zp_fill fill)
{
	const zp_vec2 a = zp_add2(bar->a, offset), b = zp_add2(bar->b, offset);
	if (bar->square && fill.kind == ZP_FILL_SOLID)
	{
		const float x0 = zp_minf(a.x, b.x) - bar->h, y0 = zp_minf(a.y, b.y) - bar->h;
		zp_renderer_rect(r, x0, y0, fabsf(b.x - a.x) + bar->h * 2.0f, fabsf(b.y - a.y) + bar->h * 2.0f, fill.a);
		return;
	}
	zp_vec2 d = zp_sub2(b, a);
	const float len = zp_length2(d);
	d = len > 1e-4f ? zp_div2(d, len) : zp_v2(1, 0);
	const zp_vec2 n = zp_mul2(zp_perp2(d), bar->h), e = zp_mul2(d, bar->h);
	const zp_vec2 quad[4] = {zp_add2(zp_sub2(a, e), n), zp_add2(zp_add2(b, e), n), zp_sub2(zp_add2(b, e), n),
	                         zp_sub2(zp_sub2(a, e), n)};
	zp_renderer_screen_poly(r, quad, 4, fill, zp_v4(0, 0, 0, 0), 0, false);
}

static void draw_bars(zp_renderer* r, const zp_list* bars, zp_vec2 offset, zp_fill fill)
{
	for (size_t i = 0; i < bars->len; ++i)
	{
		draw_bar(r, &((const zp_bar*)bars->p)[i], offset, fill);
	}
}

float zp_glyph_text_width(const char* text, float size, float spacing)
{
	return (float)strlen(text) * size * spacing;
}

void zp_draw_glyph_text(zp_renderer* r, const char* text, zp_vec2 top_left, float size, zp_vec4 colour, float thickness,
                        float spacing, bool shadow)
{
	/* Hairline strokes vanish over bright rock, so every glyph gets a floor of width on top of whatever the caller asked for. */
	const float width = thickness * 1.2f + 0.8f;
	zp_list bars = {0};
	text_bars(text, top_left, size, width, spacing, &bars, r->scratch);
	if (shadow)
	{
		/* The shadow drops down and right, one pixel for every dozen of height. */
		const float drop = zp_maxf(1.0f, roundf(size / 12.0f));
		const zp_fill shade = zp_fill_solid(zp_v4(0.0f, 0.0f, 0.04f, colour.w * 0.85f));
		draw_bars(r, &bars, zp_v2(drop, drop), shade);
	}
	draw_bars(r, &bars, zp_v2(0, 0), zp_fill_solid(colour));
}

void zp_draw_glyph_text_centred(zp_renderer* r, const char* text, zp_vec2 centre_top, float size, zp_vec4 colour,
                                float thickness, float spacing, bool shadow)
{
	const float w = zp_glyph_text_width(text, size, spacing);
	zp_draw_glyph_text(r, text, zp_v2(centre_top.x - w * 0.5f, centre_top.y), size, colour, thickness, spacing, shadow);
}

void zp_draw_chrome_text_centred(zp_renderer* r, const char* text, zp_vec2 centre_top, float size, float thickness,
                                 float spacing)
{
	const float text_w = zp_glyph_text_width(text, size, spacing);
	const zp_vec2 top_left = zp_v2(centre_top.x - text_w * 0.5f, centre_top.y);
	const float outline = zp_maxf(2.0f, roundf(thickness * 0.35f));
	zp_list bars = {0};

	/* The outline is every stroke grown, drawn first, so the letters read as one cut-out shape rather than as strokes laid over
	   each other. */
	text_bars(text, top_left, size, thickness + outline * 2.0f, spacing, &bars, r->scratch);
	const float drop = zp_maxf(2.0f, roundf(size / 18.0f));
	draw_bars(r, &bars, zp_v2(drop, drop), zp_fill_solid(zp_v4(0.0f, 0.0f, 0.0f, 0.7f)));
	draw_bars(r, &bars, zp_v2(0, 0), zp_fill_solid(zp_hex(0x0A0820, 1.0f)));

	text_bars(text, top_left, size, thickness, spacing, &bars, r->scratch);
	const float pad = thickness;
	const float top = top_left.y - pad, bottom = top_left.y + size + pad;
	const float horizon = top_left.y + size * 0.54f;
	const float left = top_left.x - pad, wide = text_w + pad * 2.0f;
	zp_renderer_clip(r, left, top, wide, horizon - top);
	const zp_fill sky = zp_fill_linear(zp_v2(0, top), zp_hex(0xF0F8FF, 1.0f), zp_v2(0, horizon),
	                                   zp_hex(0x2050B0, 1.0f));
	draw_bars(r, &bars, zp_v2(0, 0), sky);
	zp_renderer_unclip(r);
	zp_renderer_clip(r, left, horizon, wide, bottom - horizon);
	const zp_fill ground = zp_fill_linear(zp_v2(0, horizon), zp_hex(0x402010, 1.0f), zp_v2(0, bottom),
	                                      zp_hex(0xFFE070, 1.0f));
	draw_bars(r, &bars, zp_v2(0, 0), ground);
	zp_renderer_unclip(r);
}

void zp_draw_glyph_text_world(zp_renderer* r, const char* text, zp_vec2 centre, float size, zp_vec4 colour,
                              float thickness, float spacing)
{
	float x = centre.x - zp_glyph_text_width(text, size, spacing) * 0.5f;
	const float w = size * (spacing - 0.14f);
	const float h = thickness * 0.5f;
	for (const char* p = text; *p; ++p, x += size * spacing)
	{
		const zp_glyph_entry* g = lookup_glyph(*p);
		if (g == NULL)
		{
			continue;
		}
		for (size_t i = 0; i < g->n; ++i)
		{
			const zp_stroke s = g->s[i];
			const zp_vec2 a = zp_v2(x + s.x0 * w, centre.y + (s.y0 - 0.5f) * size);
			const zp_vec2 b = zp_v2(x + s.x1 * w, centre.y + (s.y1 - 0.5f) * size);
			const zp_vec2 d = zp_normalize2(zp_sub2(b, a));
			const zp_vec2 n = zp_mul2(zp_perp2(d), h), e = zp_mul2(d, h);
			const zp_vec2 quad[4] = {zp_sub2(zp_sub2(a, e), n), zp_sub2(zp_add2(b, e), n), zp_add2(zp_add2(b, e), n),
			                         zp_add2(zp_sub2(a, e), n)};
			zp_renderer_poly(r, quad, 4, zp_fill_solid(colour), zp_v4(0, 0, 0, 0), 0, false);
		}
	}
}
