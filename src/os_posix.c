/* zpilot - os.h on Linux and macOS. */
#include "os.h"

#include <errno.h>
#include <string.h>
#include <sys/file.h>

char zp_os_path_separator(void)
{
	return '/';
}

bool zp_os_path_is_absolute(const char* path, size_t len)
{
	return len >= 1 && path[0] == '/';
}

bool zp_os_slash_switches(void)
{
	return false;
}

bool zp_os_lock_file(const sys_file* file, dd_error* error)
{
	const int fd = (int)(file->native - 1);
	while (flock(fd, LOCK_EX) != 0)
	{
		if (errno != EINTR)
		{
			(void)dd_fail(error, DD_IO, dd_string_cstr(strerror(errno)));
			return false;
		}
	}
	return true;
}
