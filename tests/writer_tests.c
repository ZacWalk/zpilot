/* zpilot's writer tests: the record's saves and the screenshots run on the writer's strand, in order, and what each came
   to comes back through the sink - the field's view in the game, a recorder here. A refused post frees what it carried,
   a refused result block sends its note instead, a refused pool leaves a writer that refuses every job, and the
   screenshots that wait at once are bounded. Each case keeps its record and pictures in a folder of its own. */
#include <stdint.h>
#include <string.h>

#include "dd_test.h"
#include "files.h"
#include "fixture.h"
#include "libdesktop/sys/sync.h"
#include "profile.h"
#include "writer.h"
#include "zpilot_tests.h"

enum
{
	kHeardCap = 16,
	kWaitMs = 10000,
	kGeneration = 7,
	kPngCap = 4096
};

/* A result the sink heard. */
typedef struct zp_heard
{
	uint64_t token;
	uint64_t generation;
	uint32_t attempt;
	uint8_t saved;
	bool well_formed;
	uint32_t record_attempts; /* a result's record: its first planet's attempts */
} zp_heard;

/* The sink's side: what it heard, in order, and how it answers. The strand calls it; the case reads it once the writer
   has stopped. */
typedef struct zp_recorder
{
	sys_mutex lock;
	const dd_allocator* alloc;
	zp_heard heard[kHeardCap];
	uint32_t count;
	dd_status refuse; /* what both posts answer: DD_OK, or a refusal */
	bool hold;        /* the next post waits until release is set, having set entered */
	sys_event entered;
	sys_event release;
} zp_recorder;

static zp_recorder recorder;
static sys_mutex tally_lock;
static char folder[ZP_TEST_PATH_CAP];
static size_t folder_len;

static void lock_tally(void* ctx)
{
	sys_mutex_lock_exclusive(ctx);
}

static void unlock_tally(void* ctx)
{
	sys_mutex_unlock_exclusive(ctx);
}

static void hear(const zp_heard* heard)
{
	sys_mutex_lock_exclusive(&recorder.lock);
	if (recorder.count < kHeardCap)
	{
		recorder.heard[recorder.count] = *heard;
	}
	++recorder.count;
	sys_mutex_unlock_exclusive(&recorder.lock);
}

static dd_status sink_post(void* ctx, uint64_t token, uint64_t generation, dd_view_u8 payload)
{
	(void)ctx;
	if (recorder.hold)
	{
		recorder.hold = false;
		sys_event_set(&recorder.entered);
		(void)sys_event_wait(&recorder.release, kWaitMs);
	}
	if (recorder.refuse != DD_OK)
	{
		return recorder.refuse;
	}
	zp_heard heard;
	memset(&heard, 0, sizeof heard);
	heard.token = token;
	heard.generation = generation;
	if (token == ZP_POST_RECORD_NOTE && payload.len == sizeof(zp_record_note))
	{
		zp_record_note note;
		memcpy(&note, payload.p, sizeof note);
		heard.attempt = note.attempt.number;
		heard.saved = note.saved;
		heard.well_formed = true;
	}
	else if (token == ZP_POST_SHOT && payload.len == sizeof(zp_shot_note))
	{
		zp_shot_note note;
		memcpy(&note, payload.p, sizeof note);
		heard.saved = note.saved;
		heard.well_formed = true;
	}
	hear(&heard);
	return DD_OK;
}

/* A block heard is the receiver's: it is freed here, as the platform frees one once its view has heard it. */
static dd_status sink_post_block(void* ctx, uint64_t token, uint64_t generation, const dd_block* block)
{
	(void)ctx;
	if (recorder.refuse != DD_OK)
	{
		return recorder.refuse;
	}
	zp_heard heard;
	memset(&heard, 0, sizeof heard);
	heard.token = token;
	heard.generation = generation;
	const dd_view_u8 bytes = dd_view_u8_make((const uint8_t*)block, block->size);
	if (token == ZP_POST_RECORD && block->size == sizeof(zp_record_result) &&
	    dd_block_check(bytes, ZP_RECORD_MAGIC, ZP_RECORD_VERSION) != NULL)
	{
		const zp_record_result* result = (const zp_record_result*)(const void*)block;
		heard.attempt = result->attempt.number;
		heard.saved = result->saved;
		heard.record_attempts = result->profile.rows[0].attempts;
		heard.well_formed = true;
	}
	hear(&heard);
	dd_block_free(block, recorder.alloc);
	return DD_OK;
}

static zp_writer_sink recorder_sink(const dd_allocator* alloc)
{
	const zp_writer_sink sink = {NULL, sink_post, sink_post_block, alloc};
	return sink;
}

/* The case's folder, where its record is kept; the tally locked, as the strand allocates from it too. */
static bool case_open(dd_test* t, const char* name)
{
	t->tally.lock = lock_tally;
	t->tally.unlock = unlock_tally;
	t->tally.lock_ctx = &tally_lock;
	memset(&recorder, 0, sizeof recorder);
	recorder.alloc = t->alloc;
	if (!zp_test_dir(t, name, folder, sizeof folder, &folder_len))
	{
		return false;
	}
	zp_profile_use_test_root(folder);
	zp_profile_use_folder(folder);
	zp_profile_read_only(false);
	return true;
}

static void case_close(void)
{
	sys_event_destroy(&recorder.entered);
	sys_event_destroy(&recorder.release);
	zp_profile_use_folder("");
	zp_profile_use_test_root("");
}

static bool heard_is(dd_test* t, uint32_t i, uint64_t token, uint32_t attempt, bool saved)
{
	const zp_heard* h = &recorder.heard[i];
	return DD_EXPECT(t, i < recorder.count && i < kHeardCap) && DD_EXPECT(t, h->well_formed && h->token == token) &&
	       DD_EXPECT(t, h->generation == kGeneration && h->attempt == attempt && (h->saved != 0) == saved);
}

static zp_attempt attempt_of(uint32_t number, int32_t percent)
{
	zp_attempt a;
	memset(&a, 0, sizeof a);
	a.number = number;
	a.percent = percent;
	return a;
}

/* A picture of a few pixels, to be written as name in the case's folder. */
static zp_picture* small_picture(dd_test* t, const char* name)
{
	char path[ZP_TEST_PATH_CAP];
	if (!DD_EXPECT(t, zp_test_join(path, sizeof path, folder, folder_len, name) != 0))
	{
		return NULL;
	}
	zp_picture* picture = zp_picture_make(t->alloc, path, 4, 3);
	if (!DD_EXPECT(t, picture != NULL))
	{
		return NULL;
	}
	const dd_image_slice slice = zp_picture_slice(picture);
	for (int32_t y = 0; y < slice.height; ++y)
	{
		for (int32_t x = 0; x < slice.width; ++x)
		{
			uint8_t* px = slice.pixels + (ptrdiff_t)y * slice.stride + (ptrdiff_t)x * 4;
			px[0] = (uint8_t)(x * 60);
			px[1] = (uint8_t)(y * 80);
			px[2] = 200;
			px[3] = 255;
		}
	}
	return picture;
}

static bool is_png(dd_test* t, const char* name)
{
	static const uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
	char path[ZP_TEST_PATH_CAP];
	uint8_t bytes[kPngCap];
	size_t count = 0;
	return DD_EXPECT(t, zp_test_join(path, sizeof path, folder, folder_len, name) != 0) &&
	       DD_EXPECT(t, zp_file_read(path, strlen(path), bytes, sizeof bytes, &count)) &&
	       DD_EXPECT(t, count > sizeof kSignature && memcmp(bytes, kSignature, sizeof kSignature) == 0);
}

static void saves_run_in_order(dd_test* t)
{
	if (!case_open(t, "order"))
	{
		case_close();
		return;
	}
	const uint64_t live = t->tally.live_count;
	const zp_writer_sink sink = recorder_sink(t->alloc);
	zp_writer writer;
	dd_error error;
	memset(&error, 0, sizeof error);
	if (DD_EXPECT(t, zp_writer_start(&writer, t->alloc, &sink, &error)))
	{
		for (uint32_t i = 1; i <= 3; ++i)
		{
			const zp_attempt attempt = attempt_of(i, (int32_t)(10 * i));
			DD_EXPECT(t, zp_writer_record(&writer, &attempt, kGeneration));
		}
		zp_writer_stop(&writer);
		DD_EXPECT(t, recorder.count == 3);
		for (uint32_t i = 0; i < 3 && i < recorder.count; ++i)
		{
			if (heard_is(t, i, ZP_POST_RECORD, i + 1, true))
			{
				/* Each save read the record the one before it wrote. */
				DD_EXPECT(t, recorder.heard[i].record_attempts == i + 1);
			}
		}
	}
	zp_profile disk;
	zp_profile_load(&disk);
	DD_EXPECT(t, disk.rows[0].attempts == 3 && disk.rows[0].best_score == 30);
	DD_EXPECT(t, t->tally.live_count == live);
	case_close();
}

static void refused_posts_free_what_they_carry(dd_test* t)
{
	if (!case_open(t, "refused"))
	{
		case_close();
		return;
	}
	const uint64_t live = t->tally.live_count;
	const zp_writer_sink sink = recorder_sink(t->alloc);
	zp_writer writer;
	dd_error error;
	memset(&error, 0, sizeof error);
	recorder.refuse = DD_LIMIT;
	if (DD_EXPECT(t, zp_writer_start(&writer, t->alloc, &sink, &error)))
	{
		const zp_attempt first = attempt_of(1, 20);
		const zp_attempt second = attempt_of(2, 40);
		DD_EXPECT(t, zp_writer_record(&writer, &first, kGeneration));
		DD_EXPECT(t, zp_writer_record(&writer, &second, kGeneration));
		zp_picture* picture = small_picture(t, "refused.png");
		DD_EXPECT(t, picture != NULL && zp_writer_shot(&writer, picture, kGeneration));
		zp_writer_stop(&writer);
	}
	DD_EXPECT(t, recorder.count == 0);
	zp_profile disk;
	zp_profile_load(&disk);
	DD_EXPECT(t, disk.rows[0].attempts == 2 && disk.rows[0].best_score == 40);
	DD_EXPECT(t, is_png(t, "refused.png"));
	DD_EXPECT(t, t->tally.live_count == live && t->tally.bad_frees == 0);
	case_close();
}

static void refused_result_block_sends_its_note(dd_test* t)
{
	if (!case_open(t, "note"))
	{
		case_close();
		return;
	}
	const uint64_t live = t->tally.live_count;
	const zp_writer_sink sink = recorder_sink(t->alloc);
	zp_writer writer;
	dd_error error;
	memset(&error, 0, sizeof error);
	if (DD_EXPECT(t, zp_writer_start(&writer, t->alloc, &sink, &error)))
	{
		/* The save allocates nothing but its result's block, which is refused. */
		dd_tally_refuse_nth(&t->tally, 1);
		const zp_attempt attempt = attempt_of(1, 50);
		DD_EXPECT(t, zp_writer_record(&writer, &attempt, kGeneration));
		zp_writer_stop(&writer);
		t->tally.refuse_at = 0;
		DD_EXPECT(t, t->tally.refused == 1 && recorder.count == 1);
		(void)heard_is(t, 0, ZP_POST_RECORD_NOTE, 1, true);
	}
	zp_profile disk;
	zp_profile_load(&disk);
	DD_EXPECT(t, disk.rows[0].attempts == 1);
	DD_EXPECT(t, t->tally.live_count == live);
	case_close();
}

static void screenshot_is_written(dd_test* t)
{
	if (!case_open(t, "shot"))
	{
		case_close();
		return;
	}
	const uint64_t live = t->tally.live_count;
	const zp_writer_sink sink = recorder_sink(t->alloc);
	zp_writer writer;
	dd_error error;
	memset(&error, 0, sizeof error);
	if (DD_EXPECT(t, zp_writer_start(&writer, t->alloc, &sink, &error)))
	{
		zp_picture* picture = small_picture(t, "shot.png");
		DD_EXPECT(t, picture != NULL && zp_writer_shot(&writer, picture, kGeneration));
		zp_writer_stop(&writer);
		DD_EXPECT(t, recorder.count == 1);
		(void)heard_is(t, 0, ZP_POST_SHOT, 0, true);
	}
	DD_EXPECT(t, is_png(t, "shot.png"));
	DD_EXPECT(t, t->tally.live_count == live);
	case_close();
}

/* While the strand is held in the first screenshot's post, two more wait and a fourth is refused, its picture freed. */
static void waiting_screenshots_are_bounded(dd_test* t)
{
	if (!case_open(t, "bounded") || !DD_EXPECT(t, sys_event_init(&recorder.entered, true, false, NULL) == DD_OK) ||
	    !DD_EXPECT(t, sys_event_init(&recorder.release, true, false, NULL) == DD_OK))
	{
		case_close();
		return;
	}
	const uint64_t live = t->tally.live_count;
	const zp_writer_sink sink = recorder_sink(t->alloc);
	zp_writer writer;
	dd_error error;
	memset(&error, 0, sizeof error);
	recorder.hold = true;
	if (DD_EXPECT(t, zp_writer_start(&writer, t->alloc, &sink, &error)))
	{
		static const char* const kNames[] = {"first.png", "second.png", "third.png"};
		zp_picture* first = small_picture(t, kNames[0]);
		DD_EXPECT(t, first != NULL && zp_writer_shot(&writer, first, kGeneration));
		if (DD_EXPECT(t, sys_event_wait(&recorder.entered, kWaitMs) == DD_OK))
		{
			zp_picture* second = small_picture(t, kNames[1]);
			zp_picture* third = small_picture(t, kNames[2]);
			DD_EXPECT(t, second != NULL && zp_writer_shot(&writer, second, kGeneration));
			DD_EXPECT(t, third != NULL && zp_writer_shot(&writer, third, kGeneration));
			const uint64_t before = t->tally.live_count;
			zp_picture* fourth = small_picture(t, "fourth.png");
			DD_EXPECT(t, fourth != NULL && !zp_writer_shot(&writer, fourth, kGeneration));
			DD_EXPECT(t, t->tally.live_count == before);
		}
		sys_event_set(&recorder.release);
		zp_writer_stop(&writer);
		DD_EXPECT(t, recorder.count == 3);
		for (uint32_t i = 0; i < 3 && i < recorder.count; ++i)
		{
			(void)heard_is(t, i, ZP_POST_SHOT, 0, true);
			DD_EXPECT(t, is_png(t, kNames[i]));
		}
	}
	DD_EXPECT(t, t->tally.live_count == live);
	case_close();
}

static void closing_queue_releases_waiting_screenshot(dd_test* t)
{
	if (!case_open(t, "discarded-shot") || !DD_EXPECT_OK(t, sys_event_init(&recorder.entered, true, false, NULL)) ||
	    !DD_EXPECT_OK(t, sys_event_init(&recorder.release, true, false, NULL)))
	{
		case_close();
		return;
	}
	const uint64_t live = t->tally.live_count;
	const zp_writer_sink sink = recorder_sink(t->alloc);
	zp_writer writer;
	dd_error error = {0};
	recorder.hold = true;
	if (DD_EXPECT(t, zp_writer_start(&writer, t->alloc, &sink, &error)))
	{
		zp_picture* first = small_picture(t, "first.png");
		if (DD_EXPECT(t, first != NULL && zp_writer_shot(&writer, first, kGeneration)) &&
		    DD_EXPECT_OK(t, sys_event_wait(&recorder.entered, kWaitMs)))
		{
			zp_picture* waiting = small_picture(t, "discarded.png");
			DD_EXPECT(t, waiting != NULL && zp_writer_shot(&writer, waiting, kGeneration));
			const zp_attempt attempt = attempt_of(1, 30);
			DD_EXPECT(t, zp_writer_record(&writer, &attempt, kGeneration));
			sys_queue_close(&writer.queue);
		}
		sys_event_set(&recorder.release);
		zp_writer_stop(&writer);
		DD_EXPECT_EQ_U64(t, 0, writer.pending);
		DD_EXPECT_EQ_U64(t, recorder.count, 1);
		DD_EXPECT_EQ_U64(t, writer.pictures, 0);
		(void)heard_is(t, 0, ZP_POST_SHOT, 0, true);
		DD_EXPECT(t, is_png(t, "first.png"));
		char path[ZP_TEST_PATH_CAP];
		const size_t len = zp_test_join(path, sizeof path, folder, folder_len, "discarded.png");
		DD_EXPECT(t, len != 0 && !zp_path_exists(path, len));
	}
	DD_EXPECT_EQ_U64(t, t->tally.live_count, live);
	case_close();
}

static void refused_pool_refuses_every_job(dd_test* t)
{
	if (!case_open(t, "pool"))
	{
		case_close();
		return;
	}
	const uint64_t live = t->tally.live_count;
	const zp_writer_sink sink = recorder_sink(t->alloc);
	zp_writer writer;
	dd_error error;
	memset(&error, 0, sizeof error);
	dd_tally_refuse_nth(&t->tally, 1);
	const bool started = zp_writer_start(&writer, t->alloc, &sink, &error);
	t->tally.refuse_at = 0;
	DD_EXPECT(t, !started && error.status != DD_OK && t->tally.refused == 1);
	const zp_attempt attempt = attempt_of(1, 10);
	DD_EXPECT(t, !zp_writer_record(&writer, &attempt, kGeneration));
	zp_picture* picture = small_picture(t, "never.png");
	DD_EXPECT(t, picture != NULL && !zp_writer_shot(&writer, picture, kGeneration));
	zp_writer_stop(&writer);
	DD_EXPECT(t, recorder.count == 0 && t->tally.live_count == live);
	case_close();
}

static const dd_test_case kWriterCases[] = {
	{"saves_run_in_order", saves_run_in_order},
	{"refused_posts_free_what_they_carry", refused_posts_free_what_they_carry},
	{"refused_result_block_sends_its_note", refused_result_block_sends_its_note},
	{"screenshot_is_written", screenshot_is_written},
	{"waiting_screenshots_are_bounded", waiting_screenshots_are_bounded},
	{"closing_queue_releases_waiting_screenshot", closing_queue_releases_waiting_screenshot},
	{"refused_pool_refuses_every_job", refused_pool_refuses_every_job},
};

const dd_test_suite zp_writer_suite = {"writer", kWriterCases, sizeof kWriterCases / sizeof kWriterCases[0]};
