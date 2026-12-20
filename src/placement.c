/* zpilot - the screens a placement is measured against, the same on every system. */
#include "placement.h"

enum
{
	ZP_MAX_MONITORS = 16
};

static int64_t rect_overlap(ld_rect a, ld_rect b)
{
	const int64_t width = (int64_t)(a.right < b.right ? a.right : b.right) - (a.left > b.left ? a.left : b.left);
	const int64_t height = (int64_t)(a.bottom < b.bottom ? a.bottom : b.bottom) - (a.top > b.top ? a.top : b.top);
	return width > 0 && height > 0 ? width * height : 0;
}

/* The squared distance between two rectangles: 0 where they touch or overlap. */
static int64_t rect_gap(ld_rect a, ld_rect b)
{
	int64_t dx = (int64_t)b.left - a.right;
	if ((int64_t)a.left - b.right > dx)
	{
		dx = (int64_t)a.left - b.right;
	}
	if (dx < 0)
	{
		dx = 0;
	}
	int64_t dy = (int64_t)b.top - a.bottom;
	if ((int64_t)a.top - b.bottom > dy)
	{
		dy = (int64_t)a.top - b.bottom;
	}
	if (dy < 0)
	{
		dy = 0;
	}
	return dx * dx + dy * dy;
}

bool zp_monitor_on(ld_rect rect, pf_monitor* out)
{
	pf_monitor monitors[ZP_MAX_MONITORS];
	size_t count = 0;
	pf_monitor_slice slice = {monitors, ZP_MAX_MONITORS};
	const dd_status status = pf_monitors(slice, &count);
	if ((status != DD_OK && status != DD_TOO_SMALL) || count == 0)
	{
		return false;
	}
	if (count > ZP_MAX_MONITORS)
	{
		count = ZP_MAX_MONITORS;
	}
	size_t best = count;
	int64_t best_overlap = 0;
	for (size_t i = 0; i < count; ++i)
	{
		const int64_t overlap = rect_overlap(rect, monitors[i].bounds);
		if (overlap > best_overlap)
		{
			best_overlap = overlap;
			best = i;
		}
	}
	if (best == count)
	{
		int64_t best_gap = 0;
		for (size_t i = 0; i < count; ++i)
		{
			const int64_t gap = rect_gap(rect, monitors[i].bounds);
			if (best == count || gap < best_gap)
			{
				best_gap = gap;
				best = i;
			}
		}
	}
	*out = monitors[best];
	return true;
}
