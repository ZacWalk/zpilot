/* zpilot - the game's platform-specific path conventions and file locking. */
#ifndef ZP_OS_H
#define ZP_OS_H

#include <stdbool.h>
#include <stddef.h>

#include "libdesktop/sys/file.h"

/* The separator the game writes between a folder and a name: '\\' on Windows, '/' elsewhere. */
char zp_os_path_separator(void);

/* Whether the first len bytes of path name a place from the root: on Windows a drive's letter or a leading slash of
   either kind, elsewhere a leading '/'. */
bool zp_os_path_is_absolute(const char* path, size_t len);

/* Whether a '/' starts a switch, as it does where paths are Windows'. */
bool zp_os_slash_switches(void);

/* Waits for exclusive use of an open lock file. Closing the file releases the lock, even on process exit. */
bool zp_os_lock_file(const sys_file* file, dd_error* error);

#endif
