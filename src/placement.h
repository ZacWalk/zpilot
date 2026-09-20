/* zpilot - the window's placement, kept in the application's settings under the platform's own name for it: on Windows
   the WINDOWPLACEMENT bytes the system gives (window_rect), elsewhere the client area's position and size in points
   (window_placement). placement_win.c and placement_posix.c each keep one; CMake builds the one for the system. */
#ifndef ZP_PLACEMENT_H
#define ZP_PLACEMENT_H

#include <stdbool.h>

#include "libdesktop/platform/system.h"
#include "libdesktop/platform/window.h"

/* The placement the settings keep, for a window about to open. False where there is none, or it is not one. */
bool zp_placement_read(pf_placement* out);

/* Keeps placement - where a window stands, or where a maximised one returns to - in the settings. */
void zp_placement_save(const pf_placement* placement);

/* The screen a rectangle is on most of, or else the one nearest it: where Windows' MonitorFromRect puts a window. False
   where no screen is known. */
bool zp_monitor_on(ld_rect rect, pf_monitor* out);

#endif
