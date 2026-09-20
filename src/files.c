/* zpilot - the files the game writes, through libdesktop's sys: a folder made where it is missing, and bytes published as a
   file all or nothing - written beside the old file, flushed, and moved over it. */
#include "files.h"

#include <stdio.h>
#include <string.h>

#include "libdesktop/sys/file.h"
#include "libdesktop/sys/listing.h"
#include "libdesktop/sys/path.h"
#include "libdesktop/sys/transfer.h"

static dd_string string_of(const char* s, size_t n)
{
	dd_string out = {(const uint8_t*)s, n};
	return out;
}

static void copy_message(char* message, size_t cap, const char* text)
{
	if (cap > 0)
	{
		snprintf(message, cap, "%s", text ? text : "");
	}
}

static bool path_state(const char* path, size_t len, sys_path_state* state)
{
	memset(state, 0, sizeof *state);
	return sys_path_state_get(dd_string_make((const uint8_t*)path, len), state, NULL) == DD_OK;
}

bool zp_path_exists(const char* path, size_t len)
{
	sys_path_state state;
	return path_state(path, len, &state) && state.presence == SYS_PRESENCE_FOUND;
}

bool zp_path_is_folder(const char* path, size_t len)
{
	sys_path_state state;
	return path_state(path, len, &state) && state.presence == SYS_PRESENCE_FOUND &&
	       (state.flags & SYS_STATE_DIRECTORY) != 0;
}

bool zp_folder_make(const char* path, size_t len, char* message, size_t cap)
{
	dd_error error;
	memset(&error, 0, sizeof error);
	if (sys_dir_create_chain(dd_string_make((const uint8_t*)path, len), &error) == DD_OK)
	{
		return true;
	}
	if (zp_path_is_folder(path, len))
	{
		return true;
	}
	copy_message(message, cap, error.text);
	return false;
}

bool zp_file_read(const char* path, size_t len, uint8_t* out, size_t cap, size_t* count)
{
	const sys_open_mode mode = {SYS_ACCESS_READ, SYS_OPEN_EXISTING, SYS_SHARE_ALL, 0, false};
	sys_file file;
	memset(&file, 0, sizeof file);
	dd_error error;
	memset(&error, 0, sizeof error);
	if (sys_file_open(string_of(path, len), mode, &file, &error) != DD_OK)
	{
		return false;
	}
	uint64_t size = 0;
	bool ok = sys_file_size(&file, &size, NULL) == DD_OK && size <= cap;
	size_t got = 0;
	while (ok && got < size)
	{
		size_t done = 0;
		dd_slice_u8 slice = {out + got, (size_t)size - got};
		if (sys_file_read_at(&file, got, slice, &done, NULL) != DD_OK || done == 0)
		{
			ok = false;
			break;
		}
		got += done;
	}
	sys_file_close(&file);
	if (ok && count)
	{
		*count = got;
	}
	return ok;
}

bool zp_file_publish(const char* path, size_t len, const uint8_t* bytes, size_t count, char* message, size_t cap)
{
	char temp[4096];
	dd_string temp_name;
	sys_file file;
	dd_error open_error;
	memset(&file, 0, sizeof file);
	memset(&open_error, 0, sizeof open_error);
	if (len + 5 > sizeof temp)
	{
		copy_message(message, cap, "path too long");
		return false;
	}
	if (sys_temp_file_beside(dd_string_make((const uint8_t*)path, len), dd_string_cstr(".tmp"),
	                         dd_slice_u8_make((uint8_t*)temp, sizeof temp), &temp_name, &file, &open_error) != DD_OK)
	{
		copy_message(message, cap, open_error.text);
		return false;
	}
	bool ok = true;
	size_t written = 0;
	dd_error write_error;
	memset(&write_error, 0, sizeof write_error);
	while (written < count)
	{
		size_t done = 0;
		dd_view_u8 view = {bytes + written, count - written};
		if (sys_file_write_at(&file, written, view, &done, &write_error) != DD_OK || done == 0)
		{
			ok = false;
			break;
		}
		written += done;
	}
	if (ok && sys_file_flush(&file, &write_error) != DD_OK)
	{
		ok = false;
	}
	sys_file_close(&file);
	const dd_string temp_path = string_of(temp, temp_name.len);
	if (!ok)
	{
		copy_message(message, cap, write_error.text);
		sys_path_delete(temp_path, NULL);
		return false;
	}
	dd_error move_error;
	memset(&move_error, 0, sizeof move_error);
	if (sys_path_replace(temp_path, string_of(path, len), &move_error) != DD_OK)
	{
		copy_message(message, cap, move_error.text);
		sys_path_delete(temp_path, NULL);
		return false;
	}
	return true;
}
