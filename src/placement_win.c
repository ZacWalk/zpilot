/* zpilot - the placement on Windows: the 44 bytes of a WINDOWPLACEMENT, under window_rect, as the game has always kept
   them. */
#include "placement.h"

#include <string.h>

#include "libdesktop/platform/app.h"
#include "libdesktop/sys/settings.h"

static const char kPlacementName[] = "window_rect";

enum
{
	ZP_PLACEMENT_BYTES = 44, /* sizeof(WINDOWPLACEMENT) on 64-bit Windows */
	ZP_SW_SHOWNORMAL = 1,
	ZP_SW_SHOWMAXIMIZED = 3,
	ZP_SW_SHOW = 5
};

static uint32_t get_u32(const uint8_t* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put_u32(uint8_t* p, uint32_t value)
{
	p[0] = (uint8_t)value;
	p[1] = (uint8_t)(value >> 8);
	p[2] = (uint8_t)(value >> 16);
	p[3] = (uint8_t)(value >> 24);
}

/* Windows stores the place in workspace coordinates: the screen's, less the work area's offset on the screen it is on. */
static void workspace_offset(ld_rect rect, int32_t* dx, int32_t* dy)
{
	pf_monitor screen;
	*dx = 0;
	*dy = 0;
	if (!zp_monitor_on(rect, &screen))
	{
		return;
	}
	*dx = screen.work.left - screen.bounds.left;
	*dy = screen.work.top - screen.bounds.top;
}

bool zp_placement_read(pf_placement* out)
{
	sys_settings* settings = pf_settings();
	if (settings == NULL)
	{
		return false;
	}
	uint8_t storage[ZP_PLACEMENT_BYTES];
	dd_view_u8 value = {NULL, 0};
	size_t needed = 0;
	if (sys_settings_get_bytes(settings, dd_string_cstr(""), dd_string_cstr(kPlacementName),
	                           dd_slice_u8_make(storage, sizeof storage), &value, &needed) != DD_OK ||
	    value.len != ZP_PLACEMENT_BYTES || get_u32(value.p) != ZP_PLACEMENT_BYTES)
	{
		return false;
	}
	uint32_t show = get_u32(value.p + 8);
	if (show != ZP_SW_SHOWNORMAL && show != ZP_SW_SHOWMAXIMIZED && show != ZP_SW_SHOW)
	{
		show = ZP_SW_SHOWNORMAL;
	}
	const int32_t left = (int32_t)get_u32(value.p + 28);
	const int32_t top = (int32_t)get_u32(value.p + 32);
	const int32_t right = (int32_t)get_u32(value.p + 36);
	const int32_t bottom = (int32_t)get_u32(value.p + 40);
	if (left >= right || top >= bottom)
	{
		return false;
	}
	int32_t dx = 0;
	int32_t dy = 0;
	workspace_offset((ld_rect){left, top, right, bottom}, &dx, &dy);
	out->bounds.left = left + dx;
	out->bounds.top = top + dy;
	out->bounds.right = right + dx;
	out->bounds.bottom = bottom + dy;
	out->maximised = show == ZP_SW_SHOWMAXIMIZED;
	out->valid = true;
	return true;
}

void zp_placement_save(const pf_placement* placement)
{
	sys_settings* settings = pf_settings();
	if (settings == NULL)
	{
		return;
	}
	uint8_t bytes[ZP_PLACEMENT_BYTES];
	memset(bytes, 0, sizeof bytes);
	/* The restore rectangle in the workspace coordinates that GetWindowPlacement gives. */
	int32_t dx = 0;
	int32_t dy = 0;
	workspace_offset(placement->bounds, &dx, &dy);
	const ld_rect rect = {placement->bounds.left - dx, placement->bounds.top - dy, placement->bounds.right - dx,
	                      placement->bounds.bottom - dy};
	put_u32(bytes + 0, ZP_PLACEMENT_BYTES);
	put_u32(bytes + 8, placement->maximised ? (uint32_t)ZP_SW_SHOWMAXIMIZED : (uint32_t)ZP_SW_SHOWNORMAL);
	put_u32(bytes + 12, UINT32_MAX); /* the minimised and maximised positions a window never had */
	put_u32(bytes + 16, UINT32_MAX);
	put_u32(bytes + 20, UINT32_MAX);
	put_u32(bytes + 24, UINT32_MAX);
	put_u32(bytes + 28, (uint32_t)rect.left);
	put_u32(bytes + 32, (uint32_t)rect.top);
	put_u32(bytes + 36, (uint32_t)rect.right);
	put_u32(bytes + 40, (uint32_t)rect.bottom);
	(void)sys_settings_set_bytes(settings, dd_string_cstr(""), dd_string_cstr(kPlacementName),
	                             dd_view_u8_make(bytes, sizeof bytes));
}
