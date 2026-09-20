/* zpilot - the pilot record on disk. Its format and its failure messages are the game's own; the file is published through
   libdesktop's temporary-file helper, so a save is all or nothing. */
#include "profile.h"
#include "files.h"
#include "os.h"
#include <stdio.h>
#include <string.h>

#include "libdesktop/platform/app.h"
#include "libdesktop/sys/file.h"
#include "libdesktop/sys/info.h"
#include "libdesktop/sys/known.h"
#include "libdesktop/sys/listing.h"
#include "libdesktop/sys/log.h"
#include "libdesktop/sys/path.h"
#include "libdesktop/sys/transfer.h"

enum
{
	ZP_PROFILE_MAGIC = 0x5A50524Fu, /* 'ZPRO' */
	ZP_PROFILE_FILE_VERSION = 2,
	ZP_PROFILE_HEADER_BYTES = 4 * 4,
	ZP_PROFILE_RECORD_BYTES = 12,
	ZP_PROFILE_FILE_BYTES = ZP_PROFILE_HEADER_BYTES + ZP_PROFILE_RECORD_BYTES * ZP_PLANET_COUNT,
	ZP_PROFILE_PATH_CAP = 4096
};

/* Set on the UI thread before the record writer starts (src/writer.c) and unchanged while it runs, so its strand reads
   them without a lock. */
static char g_folder[ZP_PROFILE_PATH_CAP];
static size_t g_folder_len;
static char g_test_root[ZP_PROFILE_PATH_CAP];
static size_t g_test_root_len;
static bool g_read_only;

static dd_string sys_string_of(const char* s, size_t n)
{
	dd_string out = {(const uint8_t*)s, n};
	return out;
}

static void copy_path(char* dst, size_t* len, const char* src)
{
	const size_t n = src ? strlen(src) : 0;
	if (n >= ZP_PROFILE_PATH_CAP)
	{
		*len = 0;
		dst[0] = '\0';
		return;
	}
	memcpy(dst, src, n);
	dst[n] = '\0';
	*len = n;
}

void zp_profile_use_folder(const char* folder)
{
	copy_path(g_folder, &g_folder_len, folder);
}

void zp_profile_read_only(bool read_only)
{
	g_read_only = read_only;
}

void zp_profile_use_test_root(const char* root)
{
	copy_path(g_test_root, &g_test_root_len, root);
}

int32_t zp_medal_for(int32_t percent)
{
	if (percent >= 90)
	{
		return ZP_MEDAL_GOLD;
	}
	if (percent >= 70)
	{
		return ZP_MEDAL_SILVER;
	}
	if (percent >= 40)
	{
		return ZP_MEDAL_BRONZE;
	}
	return ZP_MEDAL_NONE;
}

/* The detail is cut to 200 bytes, which keeps the whole line within its buffer. */
static void profile_error(const char* operation, const char* detail)
{
	char message[512];
	if (detail && detail[0])
	{
		snprintf(message, sizeof message, "profile %s failed (%.200s)", operation, detail);
	}
	else
	{
		snprintf(message, sizeof message, "profile %s failed", operation);
	}
	sys_log_write(pf_log(), SYS_LOG_MESSAGE, dd_string_cstr("zpilot"), dd_string_cstr(message));
}

/* The profile file's path: in the -profile folder, else under the test root or the roaming application-data folder's zpilot (or the
   legacy z-pilot) folder. False when there is no folder to keep it in. */
static bool profile_path(char* out, size_t cap, size_t* out_len, bool legacy)
{
	if (g_folder_len > 0)
	{
		const int n = snprintf(out, cap, "%s%cprofile.dat", g_folder, zp_os_path_separator());
		if (n < 0 || (size_t)n >= cap)
		{
			return false;
		}
		*out_len = (size_t)n;
		return true;
	}

	char root[ZP_PROFILE_PATH_CAP];
	size_t root_len = 0;
	if (g_test_root_len > 0)
	{
		memcpy(root, g_test_root, g_test_root_len);
		root_len = g_test_root_len;
	}
	else
	{
		dd_string folder;
		dd_error error;
		memset(&error, 0, sizeof error);
		const dd_status st = sys_known_folder_path(SYS_KNOWN_ROAMING_APP_DATA,
		                                           dd_slice_u8_make((uint8_t*)root, sizeof root - 1), &folder, &error);
		if (st != DD_OK || folder.len == 0 || folder.len >= sizeof root - 1)
		{
			profile_error("path", "roaming application-data folder unavailable");
			return false;
		}
		memmove(root, folder.p, folder.len);
		root_len = folder.len;
	}

	const int n = snprintf(out, cap, "%.*s%c%s%cprofile.dat", (int)root_len, root, zp_os_path_separator(),
	                       legacy ? "z-pilot" : "zpilot", zp_os_path_separator());
	if (n < 0 || (size_t)n >= cap)
	{
		return false;
	}
	*out_len = (size_t)n;
	return true;
}

static bool path_absent(const char* path, size_t len)
{
	sys_path_state state;
	memset(&state, 0, sizeof state);
	return sys_path_state_get(dd_string_make((const uint8_t*)path, len), &state, NULL) == DD_OK &&
	       state.presence == SYS_PRESENCE_NOT_FOUND;
}

static void put_u32(uint8_t* p, uint32_t v)
{
	p[0] = (uint8_t)(v & 0xFF);
	p[1] = (uint8_t)((v >> 8) & 0xFF);
	p[2] = (uint8_t)((v >> 16) & 0xFF);
	p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static uint32_t get_u32(const uint8_t* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put_record(uint8_t* p, const zp_planet_record* r)
{
	p[0] = r->attempted;
	p[1] = r->completed;
	p[2] = r->medal;
	p[3] = r->relics;
	p[4] = r->best_score;
	p[5] = 0;
	p[6] = 0;
	p[7] = 0;
	put_u32(p + 8, r->attempts);
}

static void get_record(const uint8_t* p, zp_planet_record* r)
{
	r->attempted = p[0];
	r->completed = p[1];
	r->medal = p[2];
	r->relics = p[3];
	r->best_score = p[4];
	r->pad[0] = r->pad[1] = r->pad[2] = 0;
	r->attempts = get_u32(p + 8);
}

static bool load_profile(zp_profile* p)
{
	memset(p->rows, 0, sizeof p->rows);

	char path[ZP_PROFILE_PATH_CAP];
	size_t path_len = 0;
	if (!profile_path(path, sizeof path, &path_len, false))
	{
		profile_error("read", "profile path unavailable");
		return false;
	}

	const sys_open_mode read_mode = {SYS_ACCESS_READ, SYS_OPEN_EXISTING, SYS_SHARE_ALL, 0, false};
	sys_file file;
	memset(&file, 0, sizeof file);
	dd_error error;
	memset(&error, 0, sizeof error);
	dd_status st = sys_file_open(sys_string_of(path, path_len), read_mode, &file, &error);
	if (st != DD_OK && path_absent(path, path_len) && g_folder_len == 0)
	{
		if (!profile_path(path, sizeof path, &path_len, true))
		{
			profile_error("read", "legacy profile path unavailable");
			return false;
		}
		memset(&error, 0, sizeof error);
		st = sys_file_open(sys_string_of(path, path_len), read_mode, &file, &error);
	}
	if (st != DD_OK)
	{
		if (path_absent(path, path_len))
		{
			return true;
		}
		profile_error("read", error.text);
		return false;
	}

	uint64_t size = 0;
	st = sys_file_size(&file, &size, &error);
	if (st != DD_OK || size < ZP_PROFILE_FILE_BYTES)
	{
		sys_file_close(&file);
		profile_error("read", st == DD_OK ? "profile is shorter than its record format" : error.text);
		return st == DD_OK;
	}

	uint8_t bytes[ZP_PROFILE_FILE_BYTES];
	size_t offset = 0;
	while (offset < sizeof bytes)
	{
		size_t got = 0;
		dd_slice_u8 out = {bytes + offset, sizeof bytes - offset};
		if (sys_file_read_at(&file, offset, out, &got, NULL) != DD_OK || got == 0)
		{
			break;
		}
		offset += got;
	}
	sys_file_close(&file);
	if (offset != sizeof bytes)
	{
		profile_error("read", "profile read was incomplete");
		return false;
	}

	const uint32_t magic = get_u32(bytes + 0);
	const uint32_t ver = get_u32(bytes + 4);
	const uint32_t gen = get_u32(bytes + 8);
	const uint32_t count = get_u32(bytes + 12);
	/* A generator change means the saved planets no longer exist. Rather than show scores against caverns nobody can play, start the
	   log again. */
	if (magic != ZP_PROFILE_MAGIC || ver != ZP_PROFILE_FILE_VERSION || gen != ZP_GEN_VERSION ||
	    count != (uint32_t)ZP_PLANET_COUNT)
	{
		return true;
	}

	/* Only Submit writes a record, so anything it could never produce means the file was damaged. Keep what can be trusted rather than
	   show a card at 255%. */
	for (int32_t i = 0; i < ZP_PLANET_COUNT; ++i)
	{
		zp_planet_record r;
		get_record(bytes + ZP_PROFILE_HEADER_BYTES + (size_t)i * ZP_PROFILE_RECORD_BYTES, &r);
		r.attempted = r.attempted ? 1 : 0;
		r.completed = r.completed ? 1 : 0;
		r.best_score = (uint8_t)(r.best_score < 100 ? r.best_score : 100);
		r.medal = (uint8_t)zp_medal_for(r.best_score);
		r.relics = (uint8_t)(r.relics < 3 ? r.relics : 3);
		p->rows[i] = r;
	}
	return true;
}

void zp_profile_load(zp_profile* p)
{
	(void)load_profile(p);
}

static bool profile_lock(char* path, size_t cap, size_t* path_len, sys_file* lock)
{
	static const char suffix[] = ".lock";
	if (!profile_path(path, cap - sizeof suffix + 1, path_len, false))
	{
		profile_error("save", "profile path unavailable");
		return false;
	}
	/* The folder the file lives in: everything before its last separator. */
	const char* last = strrchr(path, zp_os_path_separator());
	const size_t folder_len = last ? (size_t)(last - path) : 0;
	char message[512];
	if (!zp_folder_make(path, folder_len, message, sizeof message))
	{
		profile_error("directory creation", message);
		return false;
	}
	/* Lock a stable sidecar, not the record that atomic publication replaces. Never unlink the sidecar. */
	memcpy(path + *path_len, suffix, sizeof suffix);
	const sys_open_mode mode = {SYS_ACCESS_WRITE, SYS_OPEN_OR_CREATE, SYS_SHARE_READ | SYS_SHARE_WRITE, 0, false};
	dd_error error = {0};
	const dd_status status = sys_file_open(sys_string_of(path, *path_len + sizeof suffix - 1), mode, lock, &error);
	path[*path_len] = '\0';
	if (status != DD_OK || !zp_os_lock_file(lock, &error))
	{
		profile_error("lock", error.text);
		sys_file_close(lock);
		return false;
	}
	return true;
}

static bool save_profile(const zp_profile* p, const char* path, size_t path_len)
{
	uint8_t bytes[ZP_PROFILE_FILE_BYTES];
	put_u32(bytes + 0, ZP_PROFILE_MAGIC);
	put_u32(bytes + 4, ZP_PROFILE_FILE_VERSION);
	put_u32(bytes + 8, ZP_GEN_VERSION);
	put_u32(bytes + 12, (uint32_t)ZP_PLANET_COUNT);
	for (int32_t i = 0; i < ZP_PLANET_COUNT; ++i)
	{
		put_record(bytes + ZP_PROFILE_HEADER_BYTES + (size_t)i * ZP_PROFILE_RECORD_BYTES, &p->rows[i]);
	}

	/* A save is all or nothing: the new file is written beside the old, flushed, and moved over it. */
	char message[512];
	if (!zp_file_publish(path, path_len, bytes, sizeof bytes, message, sizeof message))
	{
		profile_error("save", message);
		return false;
	}
	return true;
}

uint32_t zp_profile_apply(zp_profile* p, int32_t planet, int32_t percent, int32_t relics, bool completed)
{
	zp_planet_record* r = zp_profile_at(p, planet);
	uint32_t improved = ZP_IMPROVED_NONE;
	r->attempted = 1;
	if (r->attempts < UINT32_MAX)
	{
		++r->attempts;
	}
	if (completed)
	{
		r->completed = 1;
	}
	if (percent > (int32_t)r->best_score)
	{
		r->best_score = (uint8_t)zp_clampf((float)percent, 0.0f, 100.0f);
		r->medal = (uint8_t)zp_medal_for(r->best_score);
		improved |= ZP_IMPROVED_SCORE;
	}
	if (relics > (int32_t)r->relics)
	{
		r->relics = (uint8_t)relics;
		improved |= ZP_IMPROVED_RELICS;
	}
	return improved;
}

void zp_profile_absorb(zp_profile* p, const zp_profile* counted)
{
	for (int32_t i = 0; i < ZP_PLANET_COUNT; ++i)
	{
		const zp_planet_record* c = &counted->rows[i];
		if (c->attempts == 0)
		{
			continue;
		}
		zp_planet_record* r = &p->rows[i];
		const uint64_t attempts = (uint64_t)r->attempts + c->attempts;
		r->attempted = 1;
		r->attempts = attempts > UINT32_MAX ? UINT32_MAX : (uint32_t)attempts;
		if (c->completed)
		{
			r->completed = 1;
		}
		if (c->best_score > r->best_score)
		{
			r->best_score = c->best_score;
			r->medal = (uint8_t)zp_medal_for(r->best_score);
		}
		if (c->relics > r->relics)
		{
			r->relics = c->relics;
		}
	}
}

bool zp_profile_submit(zp_profile* p, int32_t planet, int32_t percent, int32_t relics, bool completed, bool* read)
{
	*read = false;
	if (g_read_only)
	{
		(void)zp_profile_apply(p, planet, percent, relics, completed);
		return true;
	}

	char path[ZP_PROFILE_PATH_CAP];
	size_t path_len = 0;
	sys_file lock = {0};
	if (!profile_lock(path, sizeof path, &path_len, &lock))
	{
		(void)zp_profile_apply(p, planet, percent, relics, completed);
		return false;
	}

	zp_profile latest;
	const bool loaded = load_profile(&latest);
	if (loaded)
	{
		*p = latest;
		*read = true;
	}
	(void)zp_profile_apply(p, planet, percent, relics, completed);
	const bool saved = loaded && save_profile(p, path, path_len);
	sys_file_close(&lock);
	return saved;
}

zp_planet_record* zp_profile_at(zp_profile* p, int32_t i)
{
	const int32_t c = i < 0 ? 0 : (i >= ZP_PLANET_COUNT ? ZP_PLANET_COUNT - 1 : i);
	return &p->rows[c];
}

const zp_planet_record* zp_profile_at_c(const zp_profile* p, int32_t i)
{
	const int32_t c = i < 0 ? 0 : (i >= ZP_PLANET_COUNT ? ZP_PLANET_COUNT - 1 : i);
	return &p->rows[c];
}

int32_t zp_profile_total_percent(const zp_profile* p)
{
	int32_t sum = 0;
	for (int32_t i = 0; i < ZP_PLANET_COUNT; ++i)
	{
		sum += p->rows[i].best_score;
	}
	return sum;
}

int32_t zp_profile_medal_count(const zp_profile* p, int32_t at_least)
{
	int32_t n = 0;
	for (int32_t i = 0; i < ZP_PLANET_COUNT; ++i)
	{
		if ((int32_t)p->rows[i].medal >= at_least)
		{
			++n;
		}
	}
	return n;
}

bool zp_profile_row_unlocked(const zp_profile* p, int32_t row)
{
	if (row <= 0)
	{
		return true;
	}
	if (row >= ZP_PLANET_ROWS)
	{
		return false;
	}
	int32_t cleared = 0;
	for (int32_t i = 0; i < ZP_PLANET_COLS; ++i)
	{
		if (p->rows[(row - 1) * ZP_PLANET_COLS + i].completed)
		{
			++cleared;
		}
	}
	/* Four of seven: enough to prove competence, loose enough that one nasty planet never becomes a wall. */
	return cleared >= 4;
}
