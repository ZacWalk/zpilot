/* zpilot - the writer: the record's saves and the screenshots' encoding on a strand of their own, their results posted
   back to the field's view. */
#include "writer.h"

#include <stdio.h>
#include <string.h>

#include "libdesktop/base/check.h"
#include "libdesktop/draw/surface.h"
#include "libdesktop/platform/app.h"
#include "libdesktop/platform/post.h"
#include "libdesktop/sys/atomic.h"
#include "libdesktop/sys/log.h"
#include "libdesktop/sys/thread.h"
#include "libfiles/encode.h"

#include "files.h"

enum
{
	ZP_ENCODE_CHUNK =
		4 << 20, /* a screenshot's PNG grows in the writer's arena by this: a large window's in one or two */
	ZP_WRITER_LINE = 512
};

/* A save, as it waits: the attempt by value, and the view's generation it was asked for with. */
typedef struct zp_record_job
{
	zp_attempt attempt;
	uint64_t generation;
} zp_record_job;

/* A screenshot, as it waits: the picture the job owns, and the generation. The picture lives until the job frees it. */
typedef struct zp_shot_job
{
	zp_picture* picture;
	uint64_t generation;
} zp_shot_job;

_Static_assert(sizeof(zp_record_job) <= SYS_TASK_PAYLOAD, "a save waits in a task's payload");
_Static_assert(sizeof(zp_shot_job) <= SYS_TASK_PAYLOAD, "a screenshot waits in a task's payload");
_Static_assert(sizeof(zp_record_note) <= PF_POST_PAYLOAD, "a save's note is copied into the post");
_Static_assert(sizeof(zp_shot_note) <= PF_POST_PAYLOAD, "a screenshot's note is copied into the post");

static void writer_log(const char* what, dd_status status)
{
	const dd_string name = dd_status_name(status);
	char line[ZP_WRITER_LINE];
	snprintf(line, sizeof line, "%s (%.*s)", what, (int)name.len, (const char*)name.p);
	sys_log_write(pf_log(), SYS_LOG_MESSAGE, dd_string_cstr("zpilot"), dd_string_cstr(line));
}

/* The pixels start at the first 16-byte boundary after the header. */
static size_t picture_offset(void)
{
	return (sizeof(zp_picture) + 15u) & ~(size_t)15u;
}

zp_picture* zp_picture_make(const dd_allocator* alloc, const char* path, int32_t width, int32_t height)
{
	size_t stride = 0;
	size_t bytes = 0;
	const size_t path_len = path != NULL ? strlen(path) : 0;
	if (path_len == 0 || path_len >= ZP_PICTURE_PATH ||
	    !draw_surface_layout(DD_PIXEL_BGRA8, width, height, &stride, &bytes) || bytes > SIZE_MAX - picture_offset())
	{
		return NULL;
	}
	const size_t size = picture_offset() + bytes;
	zp_picture* p = dd_alloc(alloc, size);
	if (p == NULL)
	{
		return NULL;
	}
	memset(p, 0, size);
	p->alloc = alloc;
	p->size = size;
	p->width = width;
	p->height = height;
	p->stride = stride;
	memcpy(p->path, path, path_len + 1);
	return p;
}

dd_image_slice zp_picture_slice(zp_picture* p)
{
	dd_image_slice s;
	memset(&s, 0, sizeof s);
	s.pixels = (uint8_t*)p + picture_offset();
	s.stride = (ptrdiff_t)p->stride;
	s.width = p->width;
	s.height = p->height;
	s.format = DD_PIXEL_BGRA8;
	return s;
}

void zp_picture_free(zp_picture* p)
{
	if (p != NULL)
	{
		dd_free(p->alloc, p, p->size);
	}
}

bool zp_png_publish(const dd_image_view* image, const char* path, const dd_allocator* alloc, dd_arena* scratch,
                    char* message, size_t cap)
{
	const dd_arena_mark mark = dd_arena_save(scratch);
	dd_memory_file file;
	dd_memory_file_growable(&file, scratch);
	const dd_file_writer writer = dd_memory_file_writer(&file);
	dd_error error;
	memset(&error, 0, sizeof error);
	bool ok = false;
	/* The encoder's scratch is its own: it gives back a borrowed arena to where it found it before returning, which
	   would take the PNG it has just written into that arena with it. */
	if (lf_encode_png(image, NULL, alloc, NULL, &writer, NULL, &error) != DD_OK)
	{
		snprintf(message, cap, "PNG encode failed: %s", error.text);
	}
	else
	{
		const dd_view_u8 png = dd_memory_file_bytes(&file);
		if (png.len == 0)
		{
			snprintf(message, cap, "PNG encode returned no data");
		}
		else
		{
			ok = zp_file_publish(path, strlen(path), png.p, png.len, message, cap);
		}
	}
	dd_arena_restore(scratch, mark);
	return ok;
}

/* ---- The jobs, on the writer's strand --------------------------------------------------------------------------------- */

static void post_record_note(zp_writer* w, const zp_record_job* job, bool saved)
{
	zp_record_note note;
	memset(&note, 0, sizeof note);
	note.attempt = job->attempt;
	note.saved = saved ? 1 : 0;
	const dd_status st = w->sink.post(w->sink.ctx, ZP_POST_RECORD_NOTE, job->generation,
	                                  dd_view_u8_make((const uint8_t*)&note, sizeof note));
	if (st != DD_OK)
	{
		/* Only a mailbox that cannot grow, or a run that is ending, refuses it. The record in memory counts the attempt
		   already; what is lost is the word that the save failed, which the log keeps. */
		writer_log(saved ? "the record was saved, and the note saying so was refused"
		                 : "the record could not be saved, and the note saying so was refused",
		           st);
	}
}

/* The last act of a job that has run or been discarded: zp_writer_stop may end the writer from here on. */
static void job_done(zp_writer* w)
{
	(void)sys_atomic_add_u32(&w->pending, UINT32_MAX);
}

static void record_discard(void* ctx, dd_view_u8 payload)
{
	LD_CHECK(payload.len == sizeof(zp_record_job));
	job_done(ctx);
}

static void save_record(zp_writer* w, const zp_record_job* job)
{
	zp_profile record;
	memset(&record, 0, sizeof record);
	bool read = false;
	const bool saved = zp_profile_submit(&record, job->attempt.planet, job->attempt.percent, job->attempt.relics,
	                                     job->attempt.completed, &read);
	if (read)
	{
		zp_record_result* result = dd_alloc(w->sink.alloc, sizeof *result);
		if (result == NULL)
		{
			writer_log("out of memory: the record read is not sent back with the save's result", DD_NO_MEMORY);
		}
		else
		{
			memset(result, 0, sizeof *result);
			result->block.magic = ZP_RECORD_MAGIC;
			result->block.version = ZP_RECORD_VERSION;
			result->block.size = (uint32_t)sizeof *result;
			result->attempt = job->attempt;
			result->saved = saved ? 1 : 0;
			result->profile = record;
			const dd_status st = w->sink.post_block(w->sink.ctx, ZP_POST_RECORD, job->generation, &result->block);
			if (st == DD_OK)
			{
				return;
			}
			dd_free(w->sink.alloc, result, sizeof *result);
			writer_log("the save's result was refused; its note is sent instead", st);
		}
	}
	post_record_note(w, job, saved);
}

static void record_job(void* ctx, dd_view_u8 payload)
{
	zp_record_job job;
	LD_CHECK(payload.len == sizeof job);
	memcpy(&job, payload.p, sizeof job);
	save_record(ctx, &job);
	job_done(ctx);
}

static void shot_release(zp_writer* w, zp_picture* picture)
{
	zp_picture_free(picture);
	(void)sys_atomic_add_u32(&w->pictures, UINT32_MAX);
}

static void shot_discard(void* ctx, dd_view_u8 payload)
{
	zp_shot_job job;
	LD_CHECK(payload.len == sizeof job);
	memcpy(&job, payload.p, sizeof job);
	shot_release(ctx, job.picture);
	job_done(ctx);
}

static void shot_job(void* ctx, dd_view_u8 payload)
{
	zp_writer* w = ctx;
	zp_shot_job job;
	LD_CHECK(payload.len == sizeof job);
	memcpy(&job, payload.p, sizeof job);
	dd_image_view image = dd_image_slice_view(zp_picture_slice(job.picture));
	image.format = DD_PIXEL_BGRX8;
	image.orientation = DD_ORIENTATION_TOP_LEFT;
	char message[ZP_WRITER_LINE];
	snprintf(message, sizeof message, "the screenshot could not be written");
	const bool saved = zp_png_publish(&image, job.picture->path, w->alloc, &w->encode, message, sizeof message);
	if (!saved)
	{
		sys_log_write(pf_log(), SYS_LOG_MESSAGE, dd_string_cstr("zpilot"), dd_string_cstr(message));
	}
	shot_release(w, job.picture);
	zp_shot_note note;
	memset(&note, 0, sizeof note);
	note.saved = saved ? 1 : 0;
	const dd_status st = w->sink.post(w->sink.ctx, ZP_POST_SHOT, job.generation,
	                                  dd_view_u8_make((const uint8_t*)&note, sizeof note));
	if (st != DD_OK)
	{
		/* The note only shows the player a word for a moment; the log keeps what became of the screenshot. */
		writer_log(saved ? "the screenshot was written, and the note saying so was refused"
		                 : "the screenshot was not written, and the note saying so was refused",
		           st);
	}
	job_done(w);
}

/* ---- The writer, on the loop's thread --------------------------------------------------------------------------------- */

bool zp_writer_start(zp_writer* w, const dd_allocator* alloc, const zp_writer_sink* sink, dd_error* error)
{
	memset(w, 0, sizeof *w);
	w->alloc = alloc;
	w->sink = *sink;
	const sys_tasks_config config = {.threads = 1, .max_strands = 1};
	if (sys_tasks_create(&config, alloc, &w->tasks, error) != DD_OK)
	{
		w->tasks = NULL;
		return false;
	}
	sys_queue_init(&w->queue, w->tasks, (sys_task_slice){w->slots, ZP_WRITER_SLOTS});
	w->queues[0] = &w->queue;
	sys_strand_options options;
	memset(&options, 0, sizeof options);
	options.priority = SYS_PRIORITY_BACKGROUND;
	options.max_concurrency = 1;
	const dd_status st = sys_strand_start(w->tasks, (sys_queue_list){w->queues, 1}, &options, &w->strand);
	if (st != DD_OK)
	{
		sys_queue_close(&w->queue);
		sys_tasks_destroy(w->tasks, alloc);
		w->tasks = NULL;
		(void)dd_fail(error, st, dd_string_cstr("the writer's strand could not be started"));
		return false;
	}
	dd_arena_init_growable(&w->encode, alloc, ZP_ENCODE_CHUNK);
	w->owner = sys_thread_id();
	w->started = true;
	return true;
}

static bool post_job(zp_writer* w, sys_task_fn run, dd_view_u8 payload, sys_task_fn discard)
{
	(void)sys_atomic_add_u32(&w->pending, 1);
	if (sys_queue_post_owned(&w->queue, run, w, payload, discard) == DD_OK)
	{
		return true;
	}
	(void)sys_atomic_add_u32(&w->pending, UINT32_MAX);
	return false;
}

bool zp_writer_record(zp_writer* w, const zp_attempt* attempt, uint64_t generation)
{
	if (!w->started)
	{
		return false;
	}
	LD_CHECK(sys_thread_id() == w->owner);
	zp_record_job job;
	memset(&job, 0, sizeof job);
	job.attempt = *attempt;
	job.generation = generation;
	return post_job(w, record_job, dd_view_u8_make((const uint8_t*)&job, sizeof job), record_discard);
}

bool zp_writer_shot(zp_writer* w, zp_picture* picture, uint64_t generation)
{
	if (w->started)
	{
		LD_CHECK(sys_thread_id() == w->owner);
		/* Only this thread adds, so the count cannot pass the limit between the look and the add. */
		if (sys_atomic_load_u32(&w->pictures) < ZP_WRITER_PICTURES)
		{
			(void)sys_atomic_add_u32(&w->pictures, 1);
			zp_shot_job job;
			memset(&job, 0, sizeof job);
			job.picture = picture;
			job.generation = generation;
			if (post_job(w, shot_job, dd_view_u8_make((const uint8_t*)&job, sizeof job), shot_discard))
			{
				return true;
			}
			(void)sys_atomic_add_u32(&w->pictures, UINT32_MAX);
		}
	}
	zp_picture_free(picture);
	return false;
}

void zp_writer_stop(zp_writer* w)
{
	if (!w->started)
	{
		return;
	}
	LD_CHECK(sys_thread_id() == w->owner);
	/* What waits runs to its end first: a save the pilot made reaches the disk before the game goes, and each
	   screenshot frees its picture. Nothing more is posted meanwhile, as only this thread posts. The queue's size would not
	   do: the strand takes a batch out of the queue and may put its tail back, and stopping it then discards that tail. */
	while (sys_atomic_load_u32(&w->pending) > 0)
	{
		sys_sleep_ms(1);
	}
	sys_strand_stop(&w->strand);
	sys_queue_close(&w->queue);
	sys_tasks_destroy(w->tasks, w->alloc);
	w->tasks = NULL;
	dd_arena_free(&w->encode);
	w->started = false;
}
