/* zpilot - os.h on Windows. */
#include "os.h"

#include <windows.h>

char zp_os_path_separator(void)
{
	return '\\';
}

bool zp_os_path_is_absolute(const char* path, size_t len)
{
	return (len >= 2 && path[1] == ':') || (len >= 1 && (path[0] == '\\' || path[0] == '/'));
}

bool zp_os_slash_switches(void)
{
	return true;
}

bool zp_os_lock_file(const sys_file* file, dd_error* error)
{
	OVERLAPPED region = {0};
	if (LockFileEx((HANDLE)file->native, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &region))
	{
		return true;
	}
	(void)dd_fail(error, DD_IO, dd_string_cstr("could not lock the profile sidecar"));
	return false;
}
