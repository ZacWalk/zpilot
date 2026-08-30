#include "Font.h"

#include <cstring>
#include <vector>

namespace zp
{

	struct Stroke
	{
		float x0, y0, x1, y1;
	};

#define G(name, ...) static const Stroke name[] = {__VA_ARGS__};

	G(gA, {0, 0, .5f, 1}, {.5f, 1, 1, 0}, {.15f, .3f, .85f, .3f})
	G(gB, {0, 0, 0, 1}, {0, 1, .8f, 1}, {.8f, 1, 1, .8f}, {1, .8f, .8f, .55f}, {.8f, .55f, 0, .55f},
	  {.8f, .55f, 1, .3f}, {1, .3f, .8f, 0}, {.8f, 0, 0, 0})
	G(gC, {1, .85f, .75f, 1}, {.75f, 1, .25f, 1}, {.25f, 1, 0, .75f}, {0, .75f, 0, .25f}, {0, .25f, .25f, 0},
	  {.25f, 0, .75f, 0}, {.75f, 0, 1, .15f})
	G(gD, {0, 0, 0, 1}, {0, 1, .7f, 1}, {.7f, 1, 1, .7f}, {1, .7f, 1, .3f}, {1, .3f, .7f, 0}, {.7f, 0, 0, 0})
	G(gE, {1, 1, 0, 1}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, .5f, .7f, .5f})
	G(gF, {1, 1, 0, 1}, {0, 1, 0, 0}, {0, .55f, .7f, .55f})
	G(gG, {1, .85f, .75f, 1}, {.75f, 1, .25f, 1}, {.25f, 1, 0, .75f}, {0, .75f, 0, .25f}, {0, .25f, .25f, 0},
	  {.25f, 0, .8f, 0}, {.8f, 0, 1, .2f}, {1, .2f, 1, .45f}, {1, .45f, .55f, .45f})
	G(gH, {0, 0, 0, 1}, {1, 0, 1, 1}, {0, .5f, 1, .5f})
	G(gI, {.2f, 1, .8f, 1}, {.5f, 1, .5f, 0}, {.2f, 0, .8f, 0})
	G(gJ, {.8f, 1, .8f, .25f}, {.8f, .25f, .6f, 0}, {.6f, 0, .25f, 0}, {.25f, 0, 0, .25f})
	G(gK, {0, 0, 0, 1}, {1, 1, 0, .45f}, {.35f, .62f, 1, 0})
	G(gL, {0, 1, 0, 0}, {0, 0, 1, 0})
	G(gM, {0, 0, 0, 1}, {0, 1, .5f, .45f}, {.5f, .45f, 1, 1}, {1, 1, 1, 0})
	G(gN, {0, 0, 0, 1}, {0, 1, 1, 0}, {1, 0, 1, 1})
	G(gO, {.25f, 1, .75f, 1}, {.75f, 1, 1, .75f}, {1, .75f, 1, .25f}, {1, .25f, .75f, 0}, {.75f, 0, .25f, 0},
	  {.25f, 0, 0, .25f}, {0, .25f, 0, .75f}, {0, .75f, .25f, 1})
	G(gP, {0, 0, 0, 1}, {0, 1, .8f, 1}, {.8f, 1, 1, .8f}, {1, .8f, .8f, .55f}, {.8f, .55f, 0, .55f})
	G(gQ, {.25f, 1, .75f, 1}, {.75f, 1, 1, .75f}, {1, .75f, 1, .25f}, {1, .25f, .75f, 0}, {.75f, 0, .25f, 0},
	  {.25f, 0, 0, .25f}, {0, .25f, 0, .75f}, {0, .75f, .25f, 1}, {.6f, .28f, 1, -.05f})
	G(gR, {0, 0, 0, 1}, {0, 1, .8f, 1}, {.8f, 1, 1, .8f}, {1, .8f, .8f, .55f}, {.8f, .55f, 0, .55f}, {.45f, .55f, 1, 0})
	G(gS, {1, .85f, .75f, 1}, {.75f, 1, .25f, 1}, {.25f, 1, 0, .8f}, {0, .8f, .2f, .56f}, {.2f, .56f, .8f, .5f},
	  {.8f, .5f, 1, .25f}, {1, .25f, .75f, 0}, {.75f, 0, .25f, 0}, {.25f, 0, 0, .15f})
	G(gT, {0, 1, 1, 1}, {.5f, 1, .5f, 0})
	G(gU, {0, 1, 0, .25f}, {0, .25f, .25f, 0}, {.25f, 0, .75f, 0}, {.75f, 0, 1, .25f}, {1, .25f, 1, 1})
	G(gV, {0, 1, .5f, 0}, {.5f, 0, 1, 1})
	G(gW, {0, 1, .2f, 0}, {.2f, 0, .5f, .6f}, {.5f, .6f, .8f, 0}, {.8f, 0, 1, 1})
	G(gX, {0, 0, 1, 1}, {0, 1, 1, 0})
	G(gY, {0, 1, .5f, .5f}, {1, 1, .5f, .5f}, {.5f, .5f, .5f, 0})
	G(gZ, {0, 1, 1, 1}, {1, 1, 0, 0}, {0, 0, 1, 0})

	G(g0, {.25f, 1, .75f, 1}, {.75f, 1, 1, .75f}, {1, .75f, 1, .25f}, {1, .25f, .75f, 0}, {.75f, 0, .25f, 0},
	  {.25f, 0, 0, .25f}, {0, .25f, 0, .75f}, {0, .75f, .25f, 1}, {.15f, .2f, .85f, .8f})
	G(g1, {.2f, .8f, .5f, 1}, {.5f, 1, .5f, 0}, {.2f, 0, .8f, 0})
	G(g2, {0, .8f, .25f, 1}, {.25f, 1, .75f, 1}, {.75f, 1, 1, .75f}, {1, .75f, 0, 0}, {0, 0, 1, 0})
	G(g3, {0, 1, 1, 1}, {1, 1, .5f, .52f}, {.5f, .52f, 1, .28f}, {1, .28f, .75f, 0}, {.75f, 0, .25f, 0},
	  {.25f, 0, 0, .15f})
	G(g4, {.75f, 0, .75f, 1}, {.75f, 1, 0, .35f}, {0, .35f, 1, .35f})
	G(g5, {1, 1, 0, 1}, {0, 1, 0, .55f}, {0, .55f, .7f, .55f}, {.7f, .55f, 1, .35f}, {1, .35f, 1, .2f},
	  {1, .2f, .75f, 0}, {.75f, 0, .2f, 0}, {.2f, 0, 0, .15f})
	G(g6, {.9f, .9f, .6f, 1}, {.6f, 1, .2f, 1}, {.2f, 1, 0, .7f}, {0, .7f, 0, .25f}, {0, .25f, .25f, 0},
	  {.25f, 0, .7f, 0}, {.7f, 0, 1, .25f}, {1, .25f, .7f, .5f}, {.7f, .5f, 0, .5f})
	G(g7, {0, 1, 1, 1}, {1, 1, .35f, 0})
	G(g8, {.25f, 1, .75f, 1}, {.75f, 1, 1, .75f}, {1, .75f, 1, .25f}, {1, .25f, .75f, 0}, {.75f, 0, .25f, 0},
	  {.25f, 0, 0, .25f}, {0, .25f, 0, .75f}, {0, .75f, .25f, 1}, {.05f, .5f, .95f, .5f})
	G(g9, {.1f, .1f, .4f, 0}, {.4f, 0, .8f, 0}, {.8f, 0, 1, .3f}, {1, .3f, 1, .75f}, {1, .75f, .75f, 1},
	  {.75f, 1, .3f, 1}, {.3f, 1, 0, .75f}, {0, .75f, .3f, .5f}, {.3f, .5f, 1, .5f})

	// A short upright bar, as the dots of ! and ? are, so a full stop never reads as a comma.
	G(gDot, {.5f, .12f, .5f, .02f})
	G(gComma, {.55f, .14f, .3f, -.12f})
	G(gColon, {.38f, .62f, .62f, .62f}, {.38f, .18f, .62f, .18f})
	G(gDash, {.1f, .5f, .9f, .5f})
	G(gPlus, {.1f, .5f, .9f, .5f}, {.5f, .12f, .5f, .88f})
	G(gSlash, {0, 0, 1, 1})
	G(gBang, {.5f, 1, .5f, .3f}, {.5f, .12f, .5f, .02f})
	G(gQuery, {0, .8f, .25f, 1}, {.25f, 1, .7f, 1}, {.7f, 1, .95f, .75f}, {.95f, .75f, .5f, .45f},
	  {.5f, .45f, .5f, .3f}, {.5f, .14f, .5f, .04f})
	G(gPct, {0, 0, 1, 1}, {0, .78f, .22f, 1}, {.22f, 1, 0, .78f}, {.78f, 0, 1, .22f}, {1, .22f, .78f, 0})
	G(gLP, {.7f, 1, .3f, .7f}, {.3f, .7f, .3f, .3f}, {.3f, .3f, .7f, 0})
	G(gRP, {.3f, 1, .7f, .7f}, {.7f, .7f, .7f, .3f}, {.7f, .3f, .3f, 0})
	G(gLT, {.8f, 1, .2f, .5f}, {.2f, .5f, .8f, 0})
	G(gGT, {.2f, 1, .8f, .5f}, {.8f, .5f, .2f, 0})
	G(gStar, {.5f, .15f, .5f, .85f}, {.12f, .32f, .88f, .68f}, {.88f, .32f, .12f, .68f})
	G(gEq, {.1f, .66f, .9f, .66f}, {.1f, .34f, .9f, .34f})
	G(gUnd, {0, 0, 1, 0})

#undef G

	struct Glyph
	{
		const Stroke* s;
		int n;
	};

	static Glyph LookupGlyph(char c)
	{
		if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
		switch (c)
		{
		case 'A': return {gA, std::size(gA)};
		case 'B': return {gB, std::size(gB)};
		case 'C': return {gC, std::size(gC)};
		case 'D': return {gD, std::size(gD)};
		case 'E': return {gE, std::size(gE)};
		case 'F': return {gF, std::size(gF)};
		case 'G': return {gG, std::size(gG)};
		case 'H': return {gH, std::size(gH)};
		case 'I': return {gI, std::size(gI)};
		case 'J': return {gJ, std::size(gJ)};
		case 'K': return {gK, std::size(gK)};
		case 'L': return {gL, std::size(gL)};
		case 'M': return {gM, std::size(gM)};
		case 'N': return {gN, std::size(gN)};
		case 'O': return {gO, std::size(gO)};
		case 'P': return {gP, std::size(gP)};
		case 'Q': return {gQ, std::size(gQ)};
		case 'R': return {gR, std::size(gR)};
		case 'S': return {gS, std::size(gS)};
		case 'T': return {gT, std::size(gT)};
		case 'U': return {gU, std::size(gU)};
		case 'V': return {gV, std::size(gV)};
		case 'W': return {gW, std::size(gW)};
		case 'X': return {gX, std::size(gX)};
		case 'Y': return {gY, std::size(gY)};
		case 'Z': return {gZ, std::size(gZ)};
		case '0': return {g0, std::size(g0)};
		case '1': return {g1, std::size(g1)};
		case '2': return {g2, std::size(g2)};
		case '3': return {g3, std::size(g3)};
		case '4': return {g4, std::size(g4)};
		case '5': return {g5, std::size(g5)};
		case '6': return {g6, std::size(g6)};
		case '7': return {g7, std::size(g7)};
		case '8': return {g8, std::size(g8)};
		case '9': return {g9, std::size(g9)};
		case '.': return {gDot, std::size(gDot)};
		case ',': return {gComma, std::size(gComma)};
		case ':': return {gColon, std::size(gColon)};
		case '-': return {gDash, std::size(gDash)};
		case '+': return {gPlus, std::size(gPlus)};
		case '/': return {gSlash, std::size(gSlash)};
		case '!': return {gBang, std::size(gBang)};
		case '?': return {gQuery, std::size(gQuery)};
		case '%': return {gPct, std::size(gPct)};
		case '(': return {gLP, std::size(gLP)};
		case ')': return {gRP, std::size(gRP)};
		case '<': return {gLT, std::size(gLT)};
		case '>': return {gGT, std::size(gGT)};
		case '*': return {gStar, std::size(gStar)};
		case '=': return {gEq, std::size(gEq)};
		case '_': return {gUnd, std::size(gUnd)};
		default: return {nullptr, 0};
		}
	}

	// One stroke in screen space: its ends, square capped by half its width so the
	// corners of a glyph close without a seam.
	struct Bar
	{
		Vec2 a, b;
		float h;
		bool square; // runs along an axis, so it is a plain rectangle
	};

	static void TextBars(const char* text, Vec2 topLeft, float size, float width, float spacing, std::vector<Bar>& out)
	{
		out.clear();
		float x = topLeft.x;
		const float w = size * (spacing - 0.14f);
		for (const char* p = text; *p; ++p, x += size * spacing)
		{
			Glyph g = LookupGlyph(*p);
			if (!g.s) continue;
			for (int i = 0; i < g.n; ++i)
			{
				const Stroke& s = g.s[i];
				const Vec2 a(x + s.x0 * w, topLeft.y + (1.0f - s.y0) * size);
				const Vec2 b(x + s.x1 * w, topLeft.y + (1.0f - s.y1) * size);
				out.push_back({a, b, width * 0.5f, s.x0 == s.x1 || s.y0 == s.y1});
			}
		}
	}

	static void DrawBar(Renderer& r, const Bar& bar, Vec2 offset, const Fill& fill)
	{
		const Vec2 a = bar.a + offset, b = bar.b + offset;
		if (bar.square && fill.kind == Fill::SOLID)
		{
			const float x0 = std::min(a.x, b.x) - bar.h, y0 = std::min(a.y, b.y) - bar.h;
			r.Rect(x0, y0, fabsf(b.x - a.x) + bar.h * 2.0f, fabsf(b.y - a.y) + bar.h * 2.0f, fill.a);
			return;
		}
		Vec2 d = b - a;
		const float len = length(d);
		d = len > 1e-4f ? d / len : Vec2(1, 0);
		const Vec2 n = perp(d) * bar.h, e = d * bar.h;
		const Vec2 quad[4] = {a - e + n, b + e + n, b + e - n, a - e - n};
		r.ScreenPoly(quad, fill);
	}

	static std::vector<Bar>& Bars()
	{
		static std::vector<Bar> bars;
		return bars;
	}

	float GlyphTextWidth(const char* text, float size, float spacing)
	{
		return (float)strlen(text) * size * spacing;
	}

	void DrawGlyphText(Renderer& r, const char* text, Vec2 topLeft, float size, Vec4 colour, float thickness,
	                   float spacing, bool shadow)
	{
		// Hairline strokes vanish over bright rock, so every glyph gets a floor of
		// width on top of whatever the caller asked for.
		const float width = thickness * 1.2f + 0.8f;
		auto& bars = Bars();
		TextBars(text, topLeft, size, width, spacing, bars);
		if (shadow)
		{
			// The shadow drops down and right, one pixel for every dozen of height.
			const float drop = std::max(1.0f, std::round(size / 12.0f));
			const Fill shade = Fill::Solid(Vec4(0.0f, 0.0f, 0.04f, colour.w * 0.85f));
			for (const Bar& bar : bars) DrawBar(r, bar, {drop, drop}, shade);
		}
		const Fill ink = Fill::Solid(colour);
		for (const Bar& bar : bars) DrawBar(r, bar, {0, 0}, ink);
	}

	void DrawGlyphTextCentred(Renderer& r, const char* text, Vec2 centreTop, float size, Vec4 colour, float thickness,
	                          float spacing, bool shadow)
	{
		float w = GlyphTextWidth(text, size, spacing);
		DrawGlyphText(r, text, {centreTop.x - w * 0.5f, centreTop.y}, size, colour, thickness, spacing, shadow);
	}

	void DrawChromeTextCentred(Renderer& r, const char* text, Vec2 centreTop, float size, float thickness,
	                           float spacing)
	{
		const float textW = GlyphTextWidth(text, size, spacing);
		const Vec2 topLeft(centreTop.x - textW * 0.5f, centreTop.y);
		const float outline = std::max(2.0f, std::round(thickness * 0.35f));
		auto& bars = Bars();

		// The outline is every stroke grown, drawn first, so the letters read as one
		// cut-out shape rather than as strokes laid over each other.
		TextBars(text, topLeft, size, thickness + outline * 2.0f, spacing, bars);
		const float drop = std::max(2.0f, std::round(size / 18.0f));
		for (const Bar& bar : bars) DrawBar(r, bar, {drop, drop}, Fill::Solid(Vec4(0.0f, 0.0f, 0.0f, 0.7f)));
		for (const Bar& bar : bars) DrawBar(r, bar, {0, 0}, Fill::Solid(Hex(0x0A0820)));

		TextBars(text, topLeft, size, thickness, spacing, bars);
		const float pad = thickness;
		const float top = topLeft.y - pad, bottom = topLeft.y + size + pad;
		const float horizon = topLeft.y + size * 0.54f;
		const float left = topLeft.x - pad, wide = textW + pad * 2.0f;
		r.Clip(left, top, wide, horizon - top);
		const Fill sky = Fill::Linear({0, top}, Hex(0xF0F8FF), {0, horizon}, Hex(0x2050B0));
		for (const Bar& bar : bars) DrawBar(r, bar, {0, 0}, sky);
		r.Unclip();
		r.Clip(left, horizon, wide, bottom - horizon);
		const Fill ground = Fill::Linear({0, horizon}, Hex(0x402010), {0, bottom}, Hex(0xFFE070));
		for (const Bar& bar : bars) DrawBar(r, bar, {0, 0}, ground);
		r.Unclip();
	}

	void DrawGlyphTextWorld(Renderer& r, const char* text, Vec2 centre, float size, Vec4 colour, float thickness,
	                        float spacing)
	{
		float x = centre.x - GlyphTextWidth(text, size, spacing) * 0.5f;
		const float w = size * (spacing - 0.14f);
		const float h = thickness * 0.5f;
		for (const char* p = text; *p; ++p, x += size * spacing)
		{
			Glyph g = LookupGlyph(*p);
			if (!g.s) continue;
			for (int i = 0; i < g.n; ++i)
			{
				const Stroke& s = g.s[i];
				Vec2 a(x + s.x0 * w, centre.y + (s.y0 - 0.5f) * size);
				Vec2 b(x + s.x1 * w, centre.y + (s.y1 - 0.5f) * size);
				Vec2 d = normalize(b - a);
				const Vec2 n = perp(d) * h, e = d * h;
				const Vec2 quad[4] = {a - e - n, b + e - n, b + e + n, a - e + n};
				r.Poly(quad, Fill::Solid(colour));
			}
		}
	}

} // namespace zp
