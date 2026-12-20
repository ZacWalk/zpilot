/* zpilot - the command line's switches, as the game has always read them. */
#include "args.h"

#include <string.h>

#include "os.h"

static char lower(char c)
{
	return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

/* Whether the first n bytes of a and b match without regard to ASCII case, a being at least n bytes long. */
static bool equal_n(const char* a, const char* b, size_t n)
{
	for (size_t i = 0; i < n; ++i)
	{
		if (lower(a[i]) != lower(b[i]))
		{
			return false;
		}
	}
	return true;
}

bool zp_profile_switch(const char* argument, const char** folder, size_t* folder_len)
{
	static const char kName[] = "profile";
	const size_t name_len = sizeof kName - 1;
	const size_t n = strlen(argument);
	const bool slash = zp_os_slash_switches() && n > 0 && argument[0] == '/';
	if (!slash && (n == 0 || argument[0] != '-'))
	{
		return false;
	}
	size_t at = (n >= 2 && argument[0] == '-' && argument[1] == '-') ? 2 : 1;
	if (slash)
	{
		at = 1;
	}
	if (n < at + name_len || !equal_n(argument + at, kName, name_len))
	{
		return false;
	}
	at += name_len;
	if (at == n)
	{
		*folder = argument + n;
		*folder_len = 0;
		return true;
	}
	if (argument[at] != ':' && argument[at] != '=')
	{
		return false;
	}
	*folder = argument + at + 1;
	*folder_len = n - at - 1;
	return true;
}

bool zp_has_switch(int argc, char** argv, const char* name)
{
	const size_t n = strlen(name);
	for (int i = 1; i < argc; ++i)
	{
		if (strlen(argv[i]) == n && equal_n(argv[i], name, n))
		{
			return true;
		}
	}
	return false;
}
