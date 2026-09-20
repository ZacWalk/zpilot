/* zpilot's record tests: the pilot's record on disk - the legacy folder read and never written, a corrupt record that does
   not resurrect old progress, unrelated files kept, a failed publish keeping the live record, an isolated folder, a
   non-ASCII folder, a read-only session saving nothing, a failed replacement keeping its destination - and the -profile
   switch. Each case keeps its files in a folder of its own, which stands for the user's data folder. */
#include <stdint.h>
#include <string.h>

#include "args.h"
#include "dd_test.h"
#include "files.h"
#include "fixture.h"
#include "libdesktop/sys/path.h"
#include "profile.h"
#include "zpilot_tests.h"

enum
{
	kFileCap = 4096
};

typedef struct zp_record_fixture
{
	char root[ZP_TEST_PATH_CAP]; /* stands for the user's data folder */
	size_t root_len;
	char legacy[ZP_TEST_PATH_CAP]; /* the legacy z-pilot folder, and its record */
	size_t legacy_len;
	char legacy_file[ZP_TEST_PATH_CAP];
	char current[ZP_TEST_PATH_CAP]; /* the zpilot folder, and its record */
	size_t current_len;
	char current_file[ZP_TEST_PATH_CAP];
	uint8_t original[kFileCap]; /* the legacy record's bytes, as seeded */
	size_t original_len;
} zp_record_fixture;

static zp_record_fixture fixture;

static bool fixture_open(dd_test* t, const char* name)
{
	memset(&fixture, 0, sizeof fixture);
	if (!zp_test_dir(t, name, fixture.root, sizeof fixture.root, &fixture.root_len))
	{
		return false;
	}
	fixture.legacy_len = zp_test_join(fixture.legacy, sizeof fixture.legacy, fixture.root, fixture.root_len, "z-pilot");
	fixture.current_len = zp_test_join(fixture.current, sizeof fixture.current, fixture.root, fixture.root_len,
	                                   "zpilot");
	const bool joined = fixture.legacy_len != 0 && fixture.current_len != 0 &&
	                    zp_test_join(fixture.legacy_file, sizeof fixture.legacy_file, fixture.legacy,
	                                 fixture.legacy_len, "profile.dat") != 0 &&
	                    zp_test_join(fixture.current_file, sizeof fixture.current_file, fixture.current,
	                                 fixture.current_len, "profile.dat") != 0;
	zp_profile_use_test_root(fixture.root);
	zp_profile_use_folder("");
	zp_profile_read_only(false);
	return DD_EXPECT(t, joined);
}

static void fixture_close(void)
{
	zp_profile_use_folder("");
	zp_profile_read_only(false);
	zp_profile_use_test_root("");
}

static bool file_is_bytes(dd_test* t, const char* path, const uint8_t* expected, size_t count)
{
	uint8_t buffer[kFileCap];
	size_t read = 0;
	return DD_EXPECT(t, zp_file_read(path, strlen(path), buffer, sizeof buffer, &read)) && read == count &&
	       (count == 0 || memcmp(buffer, expected, count) == 0);
}

static bool file_is(dd_test* t, const char* path, const char* text)
{
	return file_is_bytes(t, path, (const uint8_t*)text, strlen(text));
}

static bool write_text(dd_test* t, const char* path, const char* text)
{
	char message[512];
	return DD_EXPECT(t,
	                 zp_file_publish(path, strlen(path), (const uint8_t*)text, strlen(text), message, sizeof message));
}

static bool make_current_folder(dd_test* t)
{
	return DD_EXPECT(t, zp_folder_make(fixture.current, fixture.current_len, NULL, 0) ||
	                        zp_path_is_folder(fixture.current, fixture.current_len));
}

static bool submit(zp_profile* p, int32_t score, int32_t relics, bool completed)
{
	bool read;
	return zp_profile_submit(p, 0, score, relics, completed, &read);
}

/* A legacy record with progress on the first planet, its bytes kept to show it is never changed. */
static bool seed_legacy(dd_test* t)
{
	zp_profile_use_folder(fixture.legacy);
	zp_profile saved;
	memset(&saved, 0, sizeof saved);
	const bool ok = submit(&saved, 73, 2, true);
	zp_profile_use_folder("");
	return DD_EXPECT(t, ok) &&
	       DD_EXPECT(t, zp_file_read(fixture.legacy_file, strlen(fixture.legacy_file), fixture.original,
	                                 sizeof fixture.original, &fixture.original_len));
}

static bool legacy_unchanged(dd_test* t)
{
	return file_is_bytes(t, fixture.legacy_file, fixture.original, fixture.original_len);
}

static void legacy_record_is_read_not_written(dd_test* t)
{
	if (!fixture_open(t, "legacy") || !seed_legacy(t))
	{
		fixture_close();
		return;
	}
	zp_profile migrated;
	zp_profile_load(&migrated);
	DD_EXPECT(t, migrated.rows[0].best_score == 73 && migrated.rows[0].relics == 2 && migrated.rows[0].completed == 1);
	DD_EXPECT(t, !zp_path_exists(fixture.current, fixture.current_len));
	DD_EXPECT(t, submit(&migrated, 88, 3, true));
	DD_EXPECT(t, legacy_unchanged(t));
	DD_EXPECT(t, zp_path_exists(fixture.current_file, strlen(fixture.current_file)));
	zp_profile current;
	zp_profile_load(&current);
	DD_EXPECT(t, current.rows[0].best_score == 88 && current.rows[0].relics == 3);
	fixture_close();
}

static void corrupt_record_does_not_resurrect_legacy(dd_test* t)
{
	if (!fixture_open(t, "corrupt") || !seed_legacy(t) || !make_current_folder(t) ||
	    !write_text(t, fixture.current_file, "invalid"))
	{
		fixture_close();
		return;
	}
	zp_profile current;
	zp_profile_load(&current);
	DD_EXPECT(t, current.rows[0].best_score == 0);
	fixture_close();
}

static void publish_keeps_unrelated_files(dd_test* t)
{
	char stray[ZP_TEST_PATH_CAP];
	if (!fixture_open(t, "stray") || !make_current_folder(t) ||
	    !DD_EXPECT(t,
	               zp_test_join(stray, sizeof stray, fixture.current, fixture.current_len, "profile.dat.bak") != 0) ||
	    !write_text(t, stray, "keep this unrelated file"))
	{
		fixture_close();
		return;
	}
	zp_profile current;
	memset(&current, 0, sizeof current);
	DD_EXPECT(t, submit(&current, 77, 1, false));
	DD_EXPECT(t, file_is(t, stray, "keep this unrelated file"));
	fixture_close();
}

static void failed_publish_keeps_live_record(dd_test* t)
{
	static const sys_atomic_test_failure kFailures[] = {SYS_ATOMIC_TEST_OPEN, SYS_ATOMIC_TEST_WRITE,
	                                                    SYS_ATOMIC_TEST_FLUSH, SYS_ATOMIC_TEST_COMMIT};
	if (!fixture_open(t, "publish") || !make_current_folder(t) || !write_text(t, fixture.current_file, "invalid"))
	{
		fixture_close();
		return;
	}
	zp_profile current;
	memset(&current, 0, sizeof current);
	/* A stage that collides is retried, and the record is replaced. */
	sys_test_set_atomic_file_failure(SYS_ATOMIC_TEST_STAGE_COLLISION);
	const bool saved = submit(&current, 77, 1, false);
	sys_test_set_atomic_file_failure(SYS_ATOMIC_TEST_NONE);
	DD_EXPECT(t, saved);
	uint8_t buffer[kFileCap];
	size_t read = 0;
	DD_EXPECT(t, zp_file_read(fixture.current_file, strlen(fixture.current_file), buffer, sizeof buffer, &read) &&
	                 !(read == strlen("invalid") && memcmp(buffer, "invalid", read) == 0));
	for (size_t i = 0; i < sizeof kFailures / sizeof kFailures[0]; ++i)
	{
		if (!write_text(t, fixture.current_file, "invalid"))
		{
			break;
		}
		sys_test_set_atomic_file_failure(kFailures[i]);
		const bool saved_with_failure = submit(&current, 77, 1, false);
		sys_test_set_atomic_file_failure(SYS_ATOMIC_TEST_NONE);
		DD_EXPECT(t, !saved_with_failure);
		DD_EXPECT(t, file_is(t, fixture.current_file, "invalid"));
	}
	fixture_close();
}

static void isolated_folder_keeps_its_own_record(dd_test* t)
{
	char isolated[ZP_TEST_PATH_CAP];
	char isolated_file[ZP_TEST_PATH_CAP];
	if (!fixture_open(t, "isolated") || !seed_legacy(t) || !make_current_folder(t) ||
	    !write_text(t, fixture.current_file, "invalid"))
	{
		fixture_close();
		return;
	}
	const size_t isolated_len = zp_test_join(isolated, sizeof isolated, fixture.root, fixture.root_len, "capture");
	if (!DD_EXPECT(t, isolated_len != 0 && zp_test_join(isolated_file, sizeof isolated_file, isolated, isolated_len,
	                                                    "profile.dat") != 0))
	{
		fixture_close();
		return;
	}
	zp_profile_use_folder(isolated);
	zp_profile current;
	zp_profile_load(&current);
	DD_EXPECT(t, current.rows[0].best_score == 0);
	DD_EXPECT(t, submit(&current, 42, 1, false));
	DD_EXPECT(t, zp_path_exists(isolated_file, strlen(isolated_file)));
	DD_EXPECT(t, file_is(t, fixture.current_file, "invalid"));
	DD_EXPECT(t, legacy_unchanged(t));
	fixture_close();
}

static void non_ascii_folder_is_kept(dd_test* t)
{
	char folder[ZP_TEST_PATH_CAP];
	char file[ZP_TEST_PATH_CAP];
	if (!fixture_open(t, "unicode"))
	{
		fixture_close();
		return;
	}
	const size_t folder_len = zp_test_join(folder, sizeof folder, fixture.root, fixture.root_len, "capture-\xC3\xA9");
	if (!DD_EXPECT(t, folder_len != 0 && zp_test_join(file, sizeof file, folder, folder_len, "profile.dat") != 0))
	{
		fixture_close();
		return;
	}
	zp_profile_use_folder(folder);
	zp_profile record;
	memset(&record, 0, sizeof record);
	DD_EXPECT(t, submit(&record, 51, 1, false));
	DD_EXPECT(t, zp_path_exists(file, strlen(file)));
	fixture_close();
}

static void read_only_record_saves_nothing(dd_test* t)
{
	char session[ZP_TEST_PATH_CAP];
	if (!fixture_open(t, "session"))
	{
		fixture_close();
		return;
	}
	const size_t session_len = zp_test_join(session, sizeof session, fixture.root, fixture.root_len, "session");
	if (!DD_EXPECT(t, session_len != 0))
	{
		fixture_close();
		return;
	}
	zp_profile_use_folder(session);
	zp_profile_read_only(true);
	zp_profile flown;
	memset(&flown, 0, sizeof flown);
	DD_EXPECT(t, submit(&flown, 64, 1, true));
	DD_EXPECT(t, flown.rows[0].attempts == 1);
	zp_profile_read_only(false);
	DD_EXPECT(t, !zp_path_exists(session, session_len));
	fixture_close();
}

static void failed_replacement_keeps_destination(dd_test* t)
{
	if (!fixture_open(t, "replace") || !seed_legacy(t) || !make_current_folder(t) ||
	    !DD_EXPECT(t, zp_folder_make(fixture.current_file, strlen(fixture.current_file), NULL, 0)))
	{
		fixture_close();
		return;
	}
	zp_profile current;
	zp_profile_load(&current);
	DD_EXPECT(t, current.rows[0].best_score == 0);
	DD_EXPECT(t, !submit(&current, 99, 3, true));
	DD_EXPECT(t, zp_path_is_folder(fixture.current_file, strlen(fixture.current_file)));
	DD_EXPECT(t, legacy_unchanged(t));
	fixture_close();
}

/* An attempt reports whether it bettered the score, the relics or both, so a relic-only run can be named as such. */
static void apply_reports_score_and_relics_apart(dd_test* t)
{
	zp_profile p;
	memset(&p, 0, sizeof p);
	DD_EXPECT_EQ_U64(t, ZP_IMPROVED_SCORE, zp_profile_apply(&p, 0, 40, 0, false));
	DD_EXPECT_EQ_U64(t, ZP_IMPROVED_RELICS, zp_profile_apply(&p, 0, 30, 2, false));
	DD_EXPECT_EQ_U64(t, ZP_IMPROVED_SCORE | ZP_IMPROVED_RELICS, zp_profile_apply(&p, 0, 50, 3, true));
	DD_EXPECT_EQ_U64(t, ZP_IMPROVED_NONE, zp_profile_apply(&p, 0, 50, 3, false));
}

/* Attempts counted apart and absorbed into a record read later give the record that counting them in order would have: the counts
   add, and the best scores and relics keep the larger. */
static void counted_attempts_absorb_as_applied(dd_test* t)
{
	zp_profile disk, direct, counted, merged;
	memset(&disk, 0, sizeof disk);
	memset(&counted, 0, sizeof counted);
	(void)zp_profile_apply(&disk, 0, 30, 1, false);
	direct = disk;
	(void)zp_profile_apply(&direct, 0, 60, 0, true);
	(void)zp_profile_apply(&direct, 0, 20, 2, false);
	(void)zp_profile_apply(&direct, 3, 10, 0, false);
	(void)zp_profile_apply(&counted, 0, 60, 0, true);
	(void)zp_profile_apply(&counted, 0, 20, 2, false);
	(void)zp_profile_apply(&counted, 3, 10, 0, false);
	merged = disk;
	zp_profile_absorb(&merged, &counted);
	for (int32_t i = 0; i < ZP_PLANET_COUNT; ++i)
	{
		const zp_planet_record* want = zp_profile_at_c(&direct, i);
		const zp_planet_record* got = zp_profile_at_c(&merged, i);
		DD_EXPECT_EQ_U64(t, want->attempts, got->attempts);
		DD_EXPECT(t, want->attempted == got->attempted && want->completed == got->completed);
		DD_EXPECT(t, want->best_score == got->best_score && want->medal == got->medal && want->relics == got->relics);
	}
}

static const dd_test_case kRecordCases[] = {
	{"legacy_record_is_read_not_written", legacy_record_is_read_not_written},
	{"corrupt_record_does_not_resurrect_legacy", corrupt_record_does_not_resurrect_legacy},
	{"publish_keeps_unrelated_files", publish_keeps_unrelated_files},
	{"failed_publish_keeps_live_record", failed_publish_keeps_live_record},
	{"isolated_folder_keeps_its_own_record", isolated_folder_keeps_its_own_record},
	{"non_ascii_folder_is_kept", non_ascii_folder_is_kept},
	{"read_only_record_saves_nothing", read_only_record_saves_nothing},
	{"failed_replacement_keeps_destination", failed_replacement_keeps_destination},
	{"apply_reports_score_and_relics_apart", apply_reports_score_and_relics_apart},
	{"counted_attempts_absorb_as_applied", counted_attempts_absorb_as_applied},
};

const dd_test_suite zp_record_suite = {"record", kRecordCases, sizeof kRecordCases / sizeof kRecordCases[0]};

/* ---- The -profile switch --------------------------------------------------------------------------------------------- */

static bool switch_names(const char* argument, const char* folder)
{
	const char* named = NULL;
	size_t length = 0;
	if (!zp_profile_switch(argument, &named, &length))
	{
		return false;
	}
	return length == strlen(folder) && (length == 0 || memcmp(named, folder, length) == 0);
}

static bool switch_is_named(const char* argument)
{
	const char* named = NULL;
	size_t length = 0;
	return zp_profile_switch(argument, &named, &length);
}

static void switch_names_its_folder(dd_test* t)
{
	DD_EXPECT(t, switch_names("-profile:pilot", "pilot"));
	DD_EXPECT(t, switch_names("--PROFILE=pilot", "pilot"));
}

static void switch_without_folder_names_none(dd_test* t)
{
	DD_EXPECT(t, switch_names("-profile:", ""));
	DD_EXPECT(t, switch_names("-profile", ""));
}

static void other_arguments_name_no_profile(dd_test* t)
{
	DD_EXPECT(t, !switch_is_named("-profiles:pilot"));
	DD_EXPECT(t, !switch_is_named("profile:pilot"));
	DD_EXPECT(t, !switch_is_named("-mcp"));
}

static const dd_test_case kSwitchCases[] = {
	{"names_its_folder", switch_names_its_folder},
	{"without_folder_names_none", switch_without_folder_names_none},
	{"other_arguments_name_no_profile", other_arguments_name_no_profile},
};

const dd_test_suite zp_switch_suite = {"switch", kSwitchCases, sizeof kSwitchCases / sizeof kSwitchCases[0]};
