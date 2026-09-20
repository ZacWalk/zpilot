/* zpilot's test fixtures: the run's own folder, and the walk that removes it (fixture.h). */
#include "fixture.h"

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "libdesktop/sys/file.h"
#include "libdesktop/sys/info.h"
#include "libdesktop/sys/listing.h"
#include "libdesktop/sys/path.h"
#include "libdesktop/sys/time.h"
#include "os.h"

enum
{
	ZP_TEST_NAME_CAP = 1024
};

static const char kRunPrefix[] = "zpilot-test-";
static const int64_t kStaleAge = INT64_C(864000000000); /* a day, in sys's 100 ns units */
static char g_run[ZP_TEST_PATH_CAP];
static size_t g_run_len;
static uint32_t g_seq;

static dd_string string_of(const char* s, size_t n)
{
	return dd_string_make((const uint8_t*)s, n);
}

size_t zp_test_join(char* out, size_t cap, const char* base, size_t base_len, const char* name)
{
	const size_t name_len = strlen(name);
	if (base_len + 1 + name_len + 1 > cap)
	{
		return 0;
	}
	memcpy(out, base, base_len);
	out[base_len] = zp_os_path_separator();
	memcpy(out + base_len + 1, name, name_len);
	out[base_len + 1 + name_len] = '\0';
	return base_len + 1 + name_len;
}

/* Removes path and all it holds, depth first: true when it is gone, as when it was never there. Each pass opens the
   folder again and takes its first entry, since removing one changes what is listed. */
static bool remove_tree(const char* path, size_t len)
{
	for (;;)
	{
		sys_dir_iter it;
		sys_dir_entry entry;
		uint8_t name[ZP_TEST_NAME_CAP];
		char child[ZP_TEST_PATH_CAP];
		size_t count = 0;
		size_t child_len = 0;
		bool folder = false;
		memset(&it, 0, sizeof it);
		memset(&entry, 0, sizeof entry);
		dd_status status = sys_dir_open(string_of(path, len), &it, NULL);
		if (status == DD_NOT_FOUND)
		{
			return true;
		}
		if (status == DD_NOT_DIRECTORY)
		{
			return sys_path_delete(string_of(path, len), NULL) == DD_OK;
		}
		if (status != DD_OK)
		{
			return false;
		}
		status = sys_dir_next(&it, (sys_dir_entries){&entry, 1}, dd_slice_u8_make(name, sizeof name), &count, NULL);
		if (status == DD_OK && count == 1)
		{
			child_len = zp_test_join(child, sizeof child, path, len, (const char*)entry.name.p);
			folder = entry.info.kind == SYS_KIND_DIRECTORY;
		}
		sys_dir_close(&it);
		if (status != DD_OK)
		{
			return false;
		}
		if (count == 0)
		{
			return sys_dir_remove(string_of(path, len), NULL) == DD_OK;
		}
		if (child_len == 0)
		{
			return false;
		}
		const bool removed = folder ? remove_tree(child, child_len)
		                            : sys_path_delete(string_of(child, child_len), NULL) == DD_OK;
		if (!removed)
		{
			return false;
		}
	}
}

/* Removes the folders of runs a day old or more that were killed before they could remove their own. */
static void remove_stale_runs(const char* temp, size_t temp_len)
{
	const int64_t now = sys_utc_now();
	sys_dir_iter it;
	memset(&it, 0, sizeof it);
	if (sys_dir_open(string_of(temp, temp_len), &it, NULL) != DD_OK)
	{
		return;
	}
	for (;;)
	{
		sys_dir_entry entry;
		uint8_t name[ZP_TEST_NAME_CAP];
		char path[ZP_TEST_PATH_CAP];
		size_t count = 0;
		memset(&entry, 0, sizeof entry);
		if (sys_dir_next(&it, (sys_dir_entries){&entry, 1}, dd_slice_u8_make(name, sizeof name), &count, NULL) !=
		        DD_OK ||
		    count == 0)
		{
			break;
		}
		if (entry.info.kind == SYS_KIND_DIRECTORY && entry.name.len > sizeof kRunPrefix - 1 &&
		    memcmp(entry.name.p, kRunPrefix, sizeof kRunPrefix - 1) == 0 && entry.info.modified != SYS_TIME_UNSET &&
		    now - entry.info.modified >= kStaleAge)
		{
			const size_t path_len = zp_test_join(path, sizeof path, temp, temp_len, (const char*)entry.name.p);
			/* A folder that cannot go now is left for a later run. */
			if (path_len != 0)
			{
				(void)remove_tree(path, path_len);
			}
		}
	}
	sys_dir_close(&it);
}

/* The run's folder, made when a test first asks for it. */
static bool run_folder(dd_test* t)
{
	if (g_run_len != 0)
	{
		return true;
	}
	char temp_text[ZP_TEST_PATH_CAP];
	dd_string temp = {NULL, 0};
	uint8_t resolved_text[ZP_TEST_PATH_CAP];
	dd_string resolved = {NULL, 0};
	if (!DD_EXPECT_OK(t, sys_folder_path(SYS_FOLDER_TEMP, dd_slice_u8_make((uint8_t*)temp_text, sizeof temp_text),
	                                     &temp, NULL)) ||
	    !DD_EXPECT_OK(t,
	                  sys_path_canonical(temp, dd_slice_u8_make(resolved_text, sizeof resolved_text), &resolved, NULL)))
	{
		return false;
	}
	remove_stale_runs((const char*)resolved.p, resolved.len);
	char leaf[96];
	(void)snprintf(leaf, sizeof leaf, "%s%" PRId64 "-%" PRIu32, kRunPrefix, sys_utc_now(), sys_process_id());
	const size_t len = zp_test_join(g_run, sizeof g_run, (const char*)resolved.p, resolved.len, leaf);
	if (!DD_EXPECT(t, len != 0) || !DD_EXPECT_OK(t, sys_dir_create(string_of(g_run, len), NULL)))
	{
		g_run[0] = '\0';
		return false;
	}
	g_run_len = len;
	return true;
}

bool zp_test_dir(dd_test* t, const char* name, char* out, size_t cap, size_t* len)
{
	if (!run_folder(t))
	{
		return false;
	}
	char leaf[128];
	++g_seq;
	(void)snprintf(leaf, sizeof leaf, "%s-%" PRIu32, name, g_seq);
	const size_t n = zp_test_join(out, cap, g_run, g_run_len, leaf);
	if (!DD_EXPECT(t, n != 0) || !DD_EXPECT_OK(t, sys_dir_create(string_of(out, n), NULL)))
	{
		return false;
	}
	*len = n;
	return true;
}

bool zp_test_folder_end(void)
{
	const bool removed = g_run_len == 0 || remove_tree(g_run, g_run_len);
	g_run[0] = '\0';
	g_run_len = 0;
	return removed;
}
