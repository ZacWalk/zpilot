/* zpilot - the placement on Linux and macOS: the client area's position and size in points, and whether it is maximised,
   as the text "x y width height maximised" under window_placement. */
#include "placement.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "libdesktop/platform/app.h"
#include "libdesktop/sys/settings.h"

static const char kPlacementName[] = "window_placement";

/* The scale of the primary screen, which a place read from the settings is taken at. */
static double primary_scale(void)
{
	pf_monitor primary[1];
	size_t count = 0;
	pf_monitor_slice slice = {primary, 1};
	const dd_status status = pf_monitors(slice, &count);
	return (status == DD_OK || status == DD_TOO_SMALL) && count != 0 && primary[0].scale > 0.0 ? primary[0].scale : 1.0;
}

/* A coordinate or size, in pixels or points, is held within this either way: the settings may hold nine digits, which a
   scale above one takes past int32_t, and an edge is a position plus a size. Far off every screen still, so libdesktop's
   bounds handling brings the window back as it does any other place off the desktop. */
static const double kPlacementLimit = (double)(1 << 28);

static int32_t rounded(double value)
{
	value = isnan(value)               ? 0.0
	        : value < -kPlacementLimit ? -kPlacementLimit
	        : value > kPlacementLimit  ? kPlacementLimit
	                                   : value;
	return (int32_t)(value < 0.0 ? value - 0.5 : value + 0.5);
}

static int32_t to_pixels(int32_t points, double scale)
{
	return rounded((double)points * scale);
}

static int32_t to_points(double pixels, double scale)
{
	return rounded(pixels / scale);
}

/* The next whole number in text from *at, after any spaces: a sign and up to nine digits. False where there is none. */
static bool read_int(const char* text, size_t len, size_t* at, int32_t* out)
{
	size_t i = *at;
	while (i < len && (text[i] == ' ' || text[i] == '\t'))
	{
		++i;
	}
	bool negative = false;
	if (i < len && (text[i] == '-' || text[i] == '+'))
	{
		negative = text[i] == '-';
		++i;
	}
	const size_t first = i;
	int32_t value = 0;
	while (i < len && text[i] >= '0' && text[i] <= '9' && i - first < 9)
	{
		value = value * 10 + (int32_t)(text[i] - '0');
		++i;
	}
	if (i == first)
	{
		return false;
	}
	*out = negative ? -value : value;
	*at = i;
	return true;
}

bool zp_placement_read(pf_placement* out)
{
	sys_settings* settings = pf_settings();
	if (settings == NULL)
	{
		return false;
	}
	char storage[256];
	dd_string value = {NULL, 0};
	size_t needed = 0;
	if (sys_settings_get_text(settings, dd_string_cstr(""), dd_string_cstr(kPlacementName),
	                          dd_slice_u8_make((uint8_t*)storage, sizeof storage), &value, &needed) != DD_OK ||
	    value.len >= sizeof storage)
	{
		return false;
	}
	const char* text = (const char*)value.p;
	int32_t fields[5] = {0, 0, 0, 0, 0};
	size_t at = 0;
	for (size_t i = 0; i < 5; ++i)
	{
		if (!read_int(text, value.len, &at, &fields[i]))
		{
			return false;
		}
	}
	if (fields[2] <= 0 || fields[3] <= 0)
	{
		return false;
	}
	const double scale = primary_scale();
	out->bounds.left = to_pixels(fields[0], scale);
	out->bounds.top = to_pixels(fields[1], scale);
	out->bounds.right = out->bounds.left + to_pixels(fields[2], scale);
	out->bounds.bottom = out->bounds.top + to_pixels(fields[3], scale);
	out->maximised = fields[4] != 0;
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
	pf_monitor screen;
	const double scale = zp_monitor_on(placement->bounds, &screen) && screen.scale > 0.0 ? screen.scale : 1.0;
	const ld_rect client = placement->bounds;
	char text[64];
	snprintf(text, sizeof text, "%d %d %d %d %d", (int)to_points(client.left, scale), (int)to_points(client.top, scale),
	         (int)to_points((double)client.right - (double)client.left, scale),
	         (int)to_points((double)client.bottom - (double)client.top, scale), placement->maximised ? 1 : 0);
	(void)sys_settings_set_text(settings, dd_string_cstr(""), dd_string_cstr(kPlacementName), dd_string_cstr(text));
}
