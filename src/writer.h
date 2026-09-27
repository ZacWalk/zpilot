/* zpilot - the writer: the record's saves and the screenshots' encoding, off the loop thread. One strand on a pool of
   its own runs them in order, so each save reads the record the one before it wrote. A job carries its numbers by value,
   or a picture it owns, and its result comes back to the field's view as a post, which the loop applies only while it
   is still current (zp_game_record_saved). */
#ifndef ZP_WRITER_H
#define ZP_WRITER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "libdesktop/base.h"
#include "libdesktop/sys/tasks.h"

#include "game.h"
#include "profile.h"

/* The posts the writer makes to the field's view, by token. */
enum
{
	ZP_POST_RECORD = 1,      /* a zp_record_result block: what a save came to, with the record it read */
	ZP_POST_RECORD_NOTE = 2, /* a zp_record_note: a save that read nothing, or whose block could not be sent */
	ZP_POST_SHOT = 3         /* a zp_shot_note: whether a screenshot was written */
};

enum
{
	ZP_RECORD_MAGIC = 0x4552505Au, /* 'ZPRE' */
	ZP_RECORD_VERSION = 1,
	ZP_WRITER_SLOTS = 16, /* the jobs that may wait: a run ends at most once a step, and a screenshot is a key press */
	ZP_WRITER_PICTURES = 2, /* the screenshots waiting or being written at once: each holds a whole window's picture */
	ZP_PICTURE_PATH = 4096
};

/* What a save came to, with the record it read from disk and the attempt counted in it: a block from the sink's
   allocator, which the receiver frees once it has heard it. */
typedef struct zp_record_result
{
	dd_block block;
	zp_attempt attempt;
	uint8_t saved;
	uint8_t pad[3];
	zp_profile profile;
} zp_record_result;

/* What a save came to where there is no record to send with it. */
typedef struct zp_record_note
{
	zp_attempt attempt;
	uint8_t saved;
	uint8_t pad[3];
} zp_record_note;

/* Whether a screenshot was written. */
typedef struct zp_shot_note
{
	uint8_t saved;
} zp_shot_note;

/* Where the writer's results go: the field's view in the game, a recorder in the tests. Both are called on the writer's
   strand. post copies the note; post_block hands over a block from alloc, the receiver's on DD_OK and the writer's to
   free on anything else. */
typedef struct zp_writer_sink
{
	void* ctx;
	dd_status (*post)(void* ctx, uint64_t token, uint64_t generation, dd_view_u8 payload);
	dd_status (*post_block)(void* ctx, uint64_t token, uint64_t generation, const dd_block* block);
	const dd_allocator* alloc;
} zp_writer_sink;

/* A screenshot's picture, drawn on the loop thread and handed to the writer whole: one allocation of this header and the
   picture's BGRA rows of stride bytes, which start at the first 16-byte boundary after it. */
typedef struct zp_picture
{
	const dd_allocator* alloc; /* the allocator it came from, which outlives it, and which it goes back to */
	size_t size;               /* the whole allocation, in bytes */
	int32_t width;
	int32_t height;
	size_t stride;
	char path[ZP_PICTURE_PATH]; /* the file it is written to */
} zp_picture;

/* The writer. Zeroed is stopped; it must not move while it runs. Only the thread that started it posts to it and stops
   it - the loop's - so what waits is known to be all there is when it stops. */
typedef struct zp_writer
{
	const dd_allocator* alloc; /* the pool's and the encoder's */
	zp_writer_sink sink;
	sys_tasks* tasks;
	sys_queue queue;
	sys_task slots[ZP_WRITER_SLOTS];
	sys_queue* queues[1];
	sys_strand strand;
	dd_arena encode;   /* where a screenshot's PNG is held until it is written: the strand's alone */
	uint32_t pictures; /* screenshots waiting or being written, atomic: the owner adds, completion or discard removes */
	uint32_t pending;  /* jobs accepted and not yet run or discarded, atomic: a job counts until its last act */
	uint64_t owner;    /* the thread that started it */
	bool started;
} zp_writer;

/* Starts the writer's pool and its strand. False, with why in error, where they cannot be had; the writer is then
   stopped, and refuses every job. */
bool zp_writer_start(zp_writer* w, const dd_allocator* alloc, const zp_writer_sink* sink, dd_error* error);
/* Saves an attempt: the record is read again under its lock, the attempt counted and the record written back
   (zp_profile_submit). The result is posted with generation, the view's. False where the writer is stopped or its queue
   is full: the attempt is not saved, and no result comes. */
bool zp_writer_record(zp_writer* w, const zp_attempt* attempt, uint64_t generation);
/* Encodes the picture as a PNG and writes it to its path, then posts whether it did with generation. The writer owns the
   picture from the call: where it returns false - stopped, ZP_WRITER_PICTURES already waiting, or its queue full - it
   has freed it, and no result comes. */
bool zp_writer_shot(zp_writer* w, zp_picture* picture, uint64_t generation);
/* Runs what waits to its end, then stops the strand and the pool. Safe on a writer that is stopped. */
void zp_writer_stop(zp_writer* w);

/* A zeroed picture of width by height, to be written to path; null where alloc refuses, the path is too long, or there
   is no such picture. */
zp_picture* zp_picture_make(const dd_allocator* alloc, const char* path, int32_t width, int32_t height);
/* The picture's pixels, as a slice to draw into. */
dd_image_slice zp_picture_slice(zp_picture* p);
/* Gives the picture back to the allocator it came from. Null is ignored. */
void zp_picture_free(zp_picture* p);

/* Encodes image as a PNG, held in scratch, which is as it was after, and publishes it at path all or nothing. The
   encoder's own scratch comes from alloc. False, with why in message, where it cannot. */
bool zp_png_publish(const dd_image_view* image, const char* path, const dd_allocator* alloc, dd_arena* scratch,
                    char* message, size_t cap);

#endif
