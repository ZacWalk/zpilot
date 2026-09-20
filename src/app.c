/* zpilot - the application: its window and the one view in it, a canvas the game paints, the fixed step that runs the
   game, the agent's tools over it, and the scripted capture that writes the shots the README shows. The game is one
   static zp_game; a frame allocates nothing, and a shot's picture is drawn in an arena that is reset after each one. The
   record's saves and the player's screenshots are written by the writer's strand, and their results are posted back to
   the field's view. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "libdesktop/base.h"
#include "libdesktop/draw/list.h"
#include "libdesktop/draw/raster.h"
#include "libdesktop/draw/surface.h"
#include "libdesktop/platform/app.h"
#include "libdesktop/platform/post.h"
#include "libdesktop/platform/system.h"
#include "libdesktop/platform/window.h"
#include "libdesktop/sys/console.h"
#include "libdesktop/sys/heap.h"
#include "libdesktop/sys/listing.h"
#include "libdesktop/sys/log.h"
#include "libdesktop/sys/path.h"
#include "libdesktop/sys/time.h"
#include "libdesktop/text/json_write.h"
#include "libdesktop/ui/agent.h"
#include "libdesktop/ui/controls.h"
#include "libdesktop/ui/def.h"
#include "libdesktop/ui/event.h"
#include "libdesktop/ui/types.h"
#include "libdesktop/ui/window.h"

#include "args.h"
#include "game.h"
#include "input.h"
#include "os.h"
#include "placement.h"
#include "profile.h"
#include "synth.h"
#include "writer.h"

enum
{
	ZP_WINDOW_KEY = 1,   /* the window's key: the number the platform's calls name it by */
	ZP_SLOT_FIELD = 1,   /* the window's one slot, which the field's view fills */
	ZP_FIELD_CANVAS = 1, /* the canvas the game paints, in the field's view */
	ZP_TEXT_CAP = 16384, /* the text of a reply: the description, the planets */
	ZP_PATH_CAP = 4096,  /* a folder named on the command line */
	ZP_LINE_CAP = 768,   /* a line written to the console or the log */
	ZP_SHOT_W = 1600,    /* a capture's shots are this size whatever the window or the screen's scale */
	ZP_SHOT_H = 900,
	ZP_MIN_W = 320,
	ZP_MIN_H = 240,
	ZP_CAPTURE_FRAMES = 1701, /* frames 0 to 1700, the last shot five frames before its end */
	ZP_WRONG_SHOT_EXIT = 100,
	ZP_DEEP_PLANET = 3,
	ZP_STEPS_PER_SECOND = 60,
	ZP_FLY_STEP_MAX = 300, /* the most frames one fly_step advances, its schema's maximum */
	ZP_SHOT_ARENA_BYTES = 8 << 20
};

/* The game steps in sixtieths of a second, in play, in the capture and in an agent's fly_step. */
static const double kStepSeconds = 1.0 / ZP_STEPS_PER_SECOND;

typedef struct zp_beat
{
	int32_t frame;
	zp_key key;
	bool down;
} zp_beat;

/* A key edge pair, as a tap of the keyboard delivers it. */
typedef struct zp_tap
{
	int32_t frame;
	zp_key key;
} zp_tap;

typedef struct zp_shot
{
	int32_t frame;
	const char* name;
	zp_mode mode;
	int32_t planet; /* -1: any */
} zp_shot;

typedef struct zp_flight_flag
{
	const char* name;
	zp_key key;
} zp_flight_flag;

/* The window's one view: a column holding the canvas the game paints. */
typedef struct zp_field_view
{
	ui_view view;
	ui_box_state root;
	ui_canvas_state canvas;
} zp_field_view;

typedef struct zp_app
{
	const dd_allocator* alloc;
	zp_game game;
	zp_synth synth;
	zp_keys keys;
	zp_field_view field;
	zp_writer writer; /* the record's saves and the screenshots, off the loop's thread */
	dd_arena shots;   /* a shot's picture and its encoding: reset after each */
	bool ready;       /* the game is built, so the agent may read it */
	bool capture;     /* the scripted capture drives the frames */
	bool capture_headless;
	bool profile_arg; /* -profile named a folder: the record and the settings are kept there */
	bool agent_session;
	bool read_only; /* an agent's session without -profile: its runs are counted in memory and saved nowhere */
	bool remember;  /* the placement is kept in the settings: not for a capture, nor for an agent's offscreen window */
	bool fullscreen;
	bool capture_failed;
	bool draw_short;          /* the last frame painted was drawn short: logged once for each run of them */
	uint32_t refusals_logged; /* the game's refusals the log has had */
	int32_t shots_taken;
	int32_t wrong_shot; /* the first shot that found the wrong screen, or -1 */
	uint64_t draws;
	uint64_t draw_ns;
	uint64_t draw_peak_ns;
	uint64_t shot_ns;
	/* the -profile folder, absolute: the settings are kept there, and the record when it is the run's */
	char profile[ZP_PATH_CAP];
	size_t profile_len;
	char record[ZP_PATH_CAP]; /* the folder the save file is kept in, absolute; empty for the player's own */
	size_t record_len;
	char text[ZP_TEXT_CAP];
} zp_app;

static zp_app app;

static const zp_beat kScript[] = {
	{80, ZP_KEY_START, true},   {82, ZP_KEY_START, false},   {150, ZP_KEY_START, true},   {152, ZP_KEY_START, false},
	{225, ZP_KEY_START, true},  {227, ZP_KEY_START, false},  {700, ZP_KEY_TRACTOR, true}, {770, ZP_KEY_TRACTOR, false},
	{800, ZP_KEY_SHIELD, true}, {840, ZP_KEY_SHIELD, false}, {860, ZP_KEY_HELP, true},    {862, ZP_KEY_HELP, false},
	{900, ZP_KEY_HELP, true},   {902, ZP_KEY_HELP, false},   {920, ZP_KEY_QUIT, true},    {922, ZP_KEY_QUIT, false},
	{930, ZP_KEY_QUIT, true},   {932, ZP_KEY_QUIT, false},   {1040, ZP_KEY_START, true},  {1042, ZP_KEY_START, false},
	{1100, ZP_KEY_START, true}, {1102, ZP_KEY_START, false}, {1310, ZP_KEY_QUIT, true},   {1312, ZP_KEY_QUIT, false},
	{1320, ZP_KEY_QUIT, true},  {1322, ZP_KEY_QUIT, false},  {1360, ZP_KEY_START, true},  {1362, ZP_KEY_START, false},
	{1420, ZP_KEY_START, true}, {1422, ZP_KEY_START, false}, {1665, ZP_KEY_START, true},  {1667, ZP_KEY_START, false},
};

static const zp_tap kTaps[] = {{1000, ZP_KEY_RIGHT}, {1012, ZP_KEY_RIGHT}, {1024, ZP_KEY_RIGHT}};

static const zp_shot kShots[] = {
	{70, "shots/01_title.png", ZP_MODE_TITLE, -1},
	{140, "shots/02_starmap.png", ZP_MODE_GRID, -1},
	{215, "shots/03_briefing.png", ZP_MODE_BRIEFING, -1},
	{300, "shots/04_descent.png", ZP_MODE_PLAYING, -1},
	{430, "shots/05_shaft.png", ZP_MODE_PLAYING, -1},
	{560, "shots/06_props.png", ZP_MODE_PLAYING, -1},
	{680, "shots/07_deep.png", ZP_MODE_PLAYING, -1},
	{760, "shots/08_tractor.png", ZP_MODE_PLAYING, -1},
	{830, "shots/09_field.png", ZP_MODE_PLAYING, -1},
	{880, "shots/10_help.png", ZP_MODE_PLAYING, -1},
	{990, "shots/11_starmap2.png", ZP_MODE_GRID, -1},
	{1090, "shots/12_briefing2.png", ZP_MODE_BRIEFING, ZP_DEEP_PLANET},
	{1280, "shots/13_hazards.png", ZP_MODE_PLAYING, ZP_DEEP_PLANET},
	{1640, "shots/14_results.png", ZP_MODE_RESULTS, ZP_DEEP_PLANET},
	{1695, "shots/15_starmap3.png", ZP_MODE_GRID, ZP_DEEP_PLANET},
};

static const zp_flight_flag kFlightFlags[] = {
	{"left", ZP_KEY_LEFT}, {"right", ZP_KEY_RIGHT},     {"thrust", ZP_KEY_UP},     {"retro", ZP_KEY_DOWN},
	{"fire", ZP_KEY_FIRE}, {"tractor", ZP_KEY_TRACTOR}, {"shield", ZP_KEY_SHIELD}, {"slow_mo", ZP_KEY_SLOW},
};

/* ---- Reporting -------------------------------------------------------------------------------------------------------- */

static void log_line(const char* message)
{
	sys_log_write(pf_log(), SYS_LOG_MESSAGE, dd_string_cstr("zpilot"), dd_string_cstr(message));
}

/* A line to standard output or standard error, where the capture's script and the person at the console read it. */
static void write_line(sys_stream stream, const char* line)
{
	dd_error error;
	memset(&error, 0, sizeof error);
	(void)sys_stream_write(stream, dd_view_u8_make((const uint8_t*)line, strlen(line)), &error);
}

/* A failure: logged, and in a capture also written to stdout, where the capture's script reads it. */
static void fail(const char* message)
{
	log_line(message);
	if (app.capture)
	{
		char line[ZP_LINE_CAP];
		snprintf(line, sizeof line, "FAIL zpilot: %s\n", message);
		write_line(SYS_STREAM_OUT, line);
	}
}

/* ---- The window and the field ----------------------------------------------------------------------------------------- */

static bool window_info(pf_window_info* info)
{
	return pf_window_get(ZP_WINDOW_KEY, info) == DD_OK;
}

static bool offscreen_verified(void)
{
	pf_window_info info;
	return window_info(&info) && !info.focused && (info.flags & PF_WINDOW_OFFSCREEN) != 0;
}

/* The camera frames the window's field in play, and the shots' shape in a capture. */
static void sync_view(void)
{
	pf_window_info info;
	if (app.capture || !window_info(&info) || info.size.width < 1 || info.size.height < 1)
	{
		zp_game_set_view(&app.game, ZP_SHOT_W, ZP_SHOT_H);
		return;
	}
	zp_game_set_view(&app.game, info.size.width, info.size.height);
}

static ld_rect rect_of(int32_t width, int32_t height)
{
	ld_rect rect;
	memset(&rect, 0, sizeof rect);
	rect.right = width;
	rect.bottom = height;
	return rect;
}

/* Only a window the user sees is remembered, as a capture's or an agent's offscreen window never was. */
static void save_placement(void)
{
	pf_window_info info;
	if (app.remember && window_info(&info) && info.placement.valid)
	{
		zp_placement_save(&info.placement);
	}
}

/* The state changed: the canvas is painted again at the next pass. */
static void state_changed(void)
{
	if (ui_view_shown(&app.field.view))
	{
		ui_update(&app.field.view, ZP_FIELD_CANVAS);
	}
}

static void paint_field(const ui_paint_event* paint)
{
	if (!app.ready)
	{
		draw_list_fill_rect(paint->rec, paint->pixels, draw_color_rgba8(0, 0, 0, 255));
		return;
	}
	const uint64_t start = sys_monotonic_ns();
	const bool whole = zp_game_draw(&app.game, paint->rec, paint->pixels);
	if (!whole && !app.draw_short)
	{
		log_line("out of memory: the frames are drawn short");
	}
	app.draw_short = !whole;
	const uint64_t took = sys_monotonic_ns() - start;
	++app.draws;
	app.draw_ns += took;
	if (took > app.draw_peak_ns)
	{
		app.draw_peak_ns = took;
	}
}

/* A key-down the canvas was given. One the last step already counted is held, and is not counted again: each step reads
   what the platform holds down, so this counts only a press that went down and up between two steps. Alt's chords are
   the window's. */
static bool key_down(uint16_t key, uint16_t mods)
{
	if ((mods & UI_MOD_ALT) != 0)
	{
		return false;
	}
	const uint16_t code = (uint16_t)(key & 0xFF);
	if (code == 0 || code >= ZP_CODE_COUNT || zp_input_key_for(code) == ZP_KEY_COUNT)
	{
		return false;
	}
	if (!app.keys.platform[code] && !app.keys.injected[code])
	{
		app.keys.pressed[code] = true;
	}
	return true;
}

static uint16_t pointer_code(uint16_t button)
{
	if (button == (uint16_t)UI_POINTER_LEFT)
	{
		return ZP_POINTER_FIRE;
	}
	if (button == (uint16_t)UI_POINTER_RIGHT)
	{
		return ZP_POINTER_TRACTOR;
	}
	return 0;
}

static void pointer_released(void)
{
	zp_keys_up(&app.keys, ZP_POINTER_FIRE);
	zp_keys_up(&app.keys, ZP_POINTER_TRACTOR);
}

/* The pointer's buttons are keys like any other: the left fires and the right holds the tractor. A press holds the
   pointer, so its release comes here wherever it is let go. */
static uint32_t pointer_input(const ui_input* input)
{
	const uint16_t code = pointer_code(input->button);
	if (input->kind == (uint16_t)UI_IN_POINTER_DOWN)
	{
		if (code == 0)
		{
			return UI_DEFAULT;
		}
		zp_keys_down(&app.keys, code);
		return UI_DONE;
	}
	if (input->kind == (uint16_t)UI_IN_POINTER_UP)
	{
		if (code != 0)
		{
			zp_keys_up(&app.keys, code);
		}
		return UI_DONE;
	}
	if (input->kind == (uint16_t)UI_IN_CAPTURE_LOST || input->kind == (uint16_t)UI_IN_POINTER_LEAVE)
	{
		if (input->kind == (uint16_t)UI_IN_CAPTURE_LOST)
		{
			pointer_released();
		}
		return UI_DONE;
	}
	return UI_DEFAULT;
}

/* What the canvas shows, for the agent and a screen reader: the field, and what is on it in words. */
static uint32_t answer_snapshot(ui_reply* reply)
{
	static uint8_t json_storage[ZP_TEXT_CAP];
	char text[1024];
	size_t length = 0;
	if (app.ready)
	{
		txt_json_writer json;
		txt_json_writer_init(&json, dd_slice_u8_make(json_storage, sizeof json_storage));
		txt_json_writer_object(&json);
		length = zp_game_describe(&app.game, &json, text, sizeof text);
		txt_json_writer_end_object(&json);
	}
	ui_access_node node;
	memset(&node, 0, sizeof node);
	node.key = 1;
	node.name = dd_string_cstr("cavern");
	node.value = dd_string_make((const uint8_t*)text, length < sizeof text ? length : sizeof text - 1);
	node.bounds.width = app.field.canvas.control.bounds.width;
	node.bounds.height = app.field.canvas.control.bounds.height;
	node.role = UI_ROLE_IMAGE;
	node.parent = UINT32_MAX;
	(void)ui_reply_node(reply, &node);
	return UI_ANSWERED;
}

/* The keyboard went elsewhere: what the player held lets go, as no key-up will come for it. A capture's keys are its
   script's, held whatever has the keyboard. */
static void keyboard_lost(void)
{
	if (app.capture)
	{
		pointer_released();
		return;
	}
	zp_keys_release_all(&app.keys);
}

/* A result of the writer's, on the loop's thread. One asked for by an earlier showing of the field, or heard once the
   game has stopped, is dropped; zp_game_record_saved drops a save older than the game's last attempt. */
static void heard_posted(const ui_view* view, const ui_posted* posted)
{
	if (!app.ready || posted->generation != view->generation)
	{
		return;
	}
	if (posted->token == ZP_POST_RECORD)
	{
		if (posted->payload.len != sizeof(zp_record_result) ||
		    dd_block_check(posted->payload, ZP_RECORD_MAGIC, ZP_RECORD_VERSION) == NULL)
		{
			return;
		}
		const zp_record_result* result = (const zp_record_result*)(const void*)posted->payload.p;
		zp_game_record_saved(&app.game, &result->attempt, result->saved != 0, &result->profile);
	}
	else if (posted->token == ZP_POST_RECORD_NOTE && posted->payload.len == sizeof(zp_record_note))
	{
		zp_record_note note;
		memcpy(&note, posted->payload.p, sizeof note);
		zp_game_record_saved(&app.game, &note.attempt, note.saved != 0, NULL);
	}
	else if (posted->token == ZP_POST_SHOT && posted->payload.len == sizeof(zp_shot_note))
	{
		zp_shot_note note;
		memcpy(&note, posted->payload.p, sizeof note);
		zp_game_screenshot_saved(&app.game, note.saved != 0);
	}
	else
	{
		return;
	}
	state_changed();
}

static uint32_t field_heard(void* ctx, ui_view* view, const ui_event* e, ui_reply* reply)
{
	(void)ctx;
	switch (e->type)
	{
	case UI_EV_OPENED: (void)ui_focus(view, ZP_FIELD_CANVAS); return UI_DONE;
	case UI_EV_PAINT: paint_field(&e->in.paint); return UI_DONE;
	case UI_EV_KEY:
		if (e->in.input.kind == (uint16_t)UI_IN_KEY_DOWN)
		{
			return key_down(e->in.input.key, e->in.input.mods) ? UI_DONE : UI_DEFAULT;
		}
		return UI_DEFAULT;
	case UI_EV_POINTER: return e->id != 0 ? pointer_input(&e->in.input) : UI_DEFAULT;
	case UI_EV_CANCEL: pointer_released(); return UI_DONE;
	case UI_EV_FOCUS:
		if (e->in.value == 0)
		{
			keyboard_lost();
		}
		return UI_DONE;
	case UI_EV_POSTED: heard_posted(view, &e->in.posted); return UI_DONE;
	case UI_Q_SNAPSHOT: return answer_snapshot(reply);
	case UI_EV_CLOSED:
		/* The window goes as the pass ends, perhaps before stop is called, so its placement is kept as it closes. */
		save_placement();
		return UI_DONE;
	default: return UI_DEFAULT;
	}
}

static const ui_def kFieldDef[] = {
	{.kind = UI_COLUMN, .children = 1, .state = offsetof(zp_field_view, root)},
	{.kind = UI_CANVAS,
     .id = ZP_FIELD_CANVAS,
     .grow = 1,
     .state = offsetof(zp_field_view, canvas),
     .text = DD_STR("zpilot"),
     .flags = UI_FOCUSABLE},
};

static const ui_slot kSlots[] = {
	{.slot = ZP_SLOT_FIELD, .dock = UI_FILL},
};

static dd_status show_field(void)
{
	ui_window* w = pf_window_ui(ZP_WINDOW_KEY);
	if (w == NULL)
	{
		return DD_NOT_FOUND;
	}
	ui_window_set_slots(w, (ui_slot_list){kSlots, sizeof kSlots / sizeof kSlots[0]});
	zp_field_view* v = &app.field;
	memset(v, 0, sizeof *v);
	v->view.def = kFieldDef;
	v->view.count = (uint32_t)(sizeof kFieldDef / sizeof kFieldDef[0]);
	v->view.size = (uint32_t)sizeof *v;
	v->view.name = dd_string_cstr("field");
	v->canvas.wants = (uint32_t)(UI_CANVAS_KEYS | UI_CANVAS_POINTER | UI_CANVAS_SNAPSHOT);
	const dd_status status = ui_window_set_view(w, ZP_SLOT_FIELD, &v->view, field_heard, &app);
	if (status == DD_OK)
	{
		ui_window_set_focus(w, &v->view);
	}
	return status;
}

/* ---- Keys and audio -------------------------------------------------------------------------------------------------- */

/* Each step reads what the platform holds down. A press counts where the key was not held at the step before, and not
   while Alt is held: Alt's chords are the window's, as key_down says. */
static void sample_keys(void)
{
	const bool chord = (pf_modifiers() & PF_MOD_ALT) != 0 || pf_key_down(PF_KEY_ALT);
	for (uint16_t code = 1; code < ZP_CODE_COUNT; ++code)
	{
		if (code == ZP_POINTER_FIRE || code == ZP_POINTER_TRACTOR || zp_input_key_for(code) == ZP_KEY_COUNT)
		{
			continue;
		}
		zp_keys_sample(&app.keys, code, pf_key_down(code), chord);
	}
}

static void set_key(zp_key key, bool down)
{
	const uint16_t code = zp_input_code(key);
	if (down)
	{
		zp_keys_down(&app.keys, code);
	}
	else
	{
		zp_keys_up(&app.keys, code);
	}
}

static void flush_audio(void)
{
	const zp_audio_state* state = &app.game.audio_state;
	zp_synth_set_muted(&app.synth, state->muted);
	zp_synth_set_thrust(&app.synth, state->thrust);
	zp_synth_set_tractor(&app.synth, state->tractor, state->tractor_tension);
	zp_synth_set_music(&app.synth, state->music_intensity, state->music_seed);
	zp_audio_event events[ZP_MAX_AUDIO_EVENTS];
	const size_t count = zp_game_take_audio_events(&app.game, events, ZP_MAX_AUDIO_EVENTS);
	for (size_t i = 0; i < count; ++i)
	{
		zp_synth_play(&app.synth, events[i].id, events[i].pitch, events[i].gain, events[i].delay);
	}
}

/* ---- Shots and the record --------------------------------------------------------------------------------------------- */

/* The frame as the last step left it, drawn again by the rasteriser into picture. Its draw list is kept in the shots'
   arena, which is as it was after. */
static bool draw_picture(dd_image_slice picture, char* message, size_t cap)
{
	const dd_arena_mark mark = dd_arena_save(&app.shots);
	(void)draw_surface_clear(picture, 0xFF000000u);
	draw_list list;
	memset(&list, 0, sizeof list);
	draw_recorder rec = draw_list_begin(&list, &app.shots);
	const ld_rect rect = rect_of(picture.width, picture.height);
	const bool whole = zp_game_draw(&app.game, &rec, rect);
	bool ok = draw_list_end(&rec) == DD_OK && !list.failed && whole;
	if (!ok)
	{
		snprintf(message, cap, "the frame's draw list is incomplete");
	}
	else
	{
		draw_frame frame;
		memset(&frame, 0, sizeof frame);
		frame.target = picture;
		frame.damage = rect;
		frame.list = &list;
		ok = draw_raster(&frame, &app.shots, NULL) == DD_OK;
		if (!ok)
		{
			snprintf(message, cap, "the rasteriser refused the frame");
		}
	}
	dd_arena_restore(&app.shots, mark);
	return ok;
}

/* A capture's shot: the frame drawn into a picture of the shots' arena, encoded as a PNG and published at path before
   the next step, so that each shot is checked against the screen it shows. */
static bool save_frame(const char* path, int32_t width, int32_t height, char* message, size_t cap)
{
	size_t stride = 0;
	size_t size = 0;
	if (!draw_surface_layout(DD_PIXEL_BGRA8, width, height, &stride, &size))
	{
		snprintf(message, cap, "no picture to save");
		return false;
	}
	const dd_arena_mark mark = dd_arena_save(&app.shots);
	dd_image_slice picture;
	memset(&picture, 0, sizeof picture);
	const dd_slice_u8 memory = dd_arena_bytes(&app.shots, size);
	bool ok = memory.p != NULL && draw_surface_make(memory, DD_PIXEL_BGRA8, width, height, &picture) == DD_OK;
	if (!ok)
	{
		snprintf(message, cap, "out of memory: no picture to save");
	}
	else
	{
		ok = draw_picture(picture, message, cap);
	}
	if (ok)
	{
		dd_image_view image = dd_image_slice_view(picture);
		image.format = DD_PIXEL_BGRX8;
		image.orientation = DD_ORIENTATION_TOP_LEFT;
		ok = zp_png_publish(&image, path, app.alloc, &app.shots, message, cap);
	}
	dd_arena_restore(&app.shots, mark);
	return ok;
}

static uint64_t wall_clock_ms(void)
{
	const int64_t now = sys_utc_now();
	return now > 0 ? (uint64_t)now / 1000000u : 0u;
}

static void screenshot_failed(const char* why)
{
	log_line(why);
	zp_game_screenshot_saved(&app.game, false);
}

/* The player's screenshot: the frame is drawn here, into a picture the writer encodes and writes beside the game. Whether
   it was written comes back as a post (heard_posted). */
static void take_screenshot(void)
{
	char path[64];
	snprintf(path, sizeof path, "zpilot_%.0f.png", (double)wall_clock_ms());
	pf_window_info info;
	if (!window_info(&info))
	{
		screenshot_failed("the screenshot was not taken: the window is gone");
		return;
	}
	zp_picture* picture = zp_picture_make(app.alloc, path, info.size.width, info.size.height);
	if (picture == NULL)
	{
		screenshot_failed("the screenshot was not taken: out of memory, or the window has no area");
		return;
	}
	char message[ZP_LINE_CAP];
	if (!draw_picture(zp_picture_slice(picture), message, sizeof message))
	{
		zp_picture_free(picture);
		screenshot_failed(message);
		return;
	}
	if (!zp_writer_shot(&app.writer, picture, app.field.view.generation))
	{
		screenshot_failed("the screenshot was not written: the writer is stopped or busy with others");
	}
}

/* The attempt the game just finished, handed to the writer to count in the record on disk. An agent's session without
   -profile counts it in memory only. What the save came to comes back as a post (heard_posted). */
static void take_record(void)
{
	zp_attempt attempt;
	if (!zp_game_take_record(&app.game, &attempt) || app.read_only)
	{
		return;
	}
	if (!zp_writer_record(&app.writer, &attempt, app.field.view.generation))
	{
		log_line("the record was not saved: the writer is stopped or its queue is full");
		zp_game_record_saved(&app.game, &attempt, false, NULL);
	}
}

/* The writer's results reach the field's view: the field is shown once, at start, so its generation is the run's. */
static dd_status post_to_field(void* ctx, uint64_t token, uint64_t generation, dd_view_u8 payload)
{
	(void)ctx;
	return pf_post(&app.field.view, token, generation, payload);
}

static dd_status post_block_to_field(void* ctx, uint64_t token, uint64_t generation, const dd_block* block)
{
	(void)ctx;
	return pf_post_block(&app.field.view, token, generation, block);
}

/* ---- Stepping -------------------------------------------------------------------------------------------------------- */

/* Each landing or flight the game called off since the last look, as a failure. */
static void report_refusals(void)
{
	if (app.game.refusals == app.refusals_logged)
	{
		return;
	}
	app.refusals_logged = app.game.refusals;
	char line[ZP_LINE_CAP];
	snprintf(line, sizeof line, "out of memory: the %s on %s was called off",
	         app.game.refused == ZP_REFUSED_FLIGHT ? "flight" : "landing", app.game.spec.name);
	fail(line);
}

/* What the game leaves for the application after any call into it, a step or not: a refusal it made, an attempt it ended for the
   record, and the sounds it cued. */
static void settle(void)
{
	report_refusals();
	take_record();
	flush_audio();
}

/* One game step: the view, the physics, the audio and the requests the game made. */
static void advance(void)
{
	sync_view();
	zp_game_step(&app.game, (float)kStepSeconds);
	settle();
	if (zp_game_take_fullscreen_request(&app.game))
	{
		app.fullscreen = !app.fullscreen;
		(void)pf_window_command(ZP_WINDOW_KEY, PF_CMD_FULLSCREEN);
	}
	if (zp_game_take_screenshot_request(&app.game))
	{
		take_screenshot();
	}
}

static void app_step(void* context)
{
	(void)context;
	sample_keys();
	pf_window_info info;
	if (window_info(&info) && info.minimised)
	{
		/* Steps stand still while minimised, so the engine and the beam must not go on droning at their last level. */
		zp_synth_set_thrust(&app.synth, 0.0f);
		zp_synth_set_tractor(&app.synth, 0.0f, 0.0f);
		zp_keys_next_step(&app.keys);
		return;
	}
	advance();
	zp_keys_next_step(&app.keys);
	state_changed();
	if (app.game.quit)
	{
		pf_quit(0);
	}
}

/* ---- The agent's tools ----------------------------------------------------------------------------------------------- */

static dd_string text_of(size_t length)
{
	const size_t n = length < sizeof app.text ? length : sizeof app.text - 1;
	return dd_string_make((const uint8_t*)app.text, n);
}

static void reply_telemetry(ui_agent_result* result)
{
	txt_json_writer* json = ui_agent_result_json(result);
	txt_json_writer_object(json);
	size_t length = 0;
	if (app.ready)
	{
		length = zp_game_describe_telemetry(&app.game, json, app.text, sizeof app.text);
	}
	else
	{
		const int n = snprintf(app.text, sizeof app.text, "Not initialised yet");
		length = n > 0 ? (size_t)n : 0;
	}
	txt_json_writer_end_object(json);
	ui_agent_result_say(result, text_of(length));
}

static bool text_is(dd_string text, const char* expected)
{
	const size_t n = strlen(expected);
	return text.len == n && (n == 0 || memcmp(text.p, expected, n) == 0);
}

/* An integer argument, the fallback where it is absent. The schema's check refuses a value outside its range before a tool
   runs; it is clamped to lo..hi here too, so the conversion is defined whatever reaches it. */
static int32_t arg_int(const ui_agent_call* call, const char* name, int32_t fallback, int32_t lo, int32_t hi)
{
	double value = 0.0;
	if (!ui_agent_arg_number(call, dd_string_cstr(name), &value))
	{
		return fallback;
	}
	if (!(value >= (double)lo))
	{
		return lo;
	}
	return value > (double)hi ? hi : (int32_t)value;
}

static bool arg_flag(const ui_agent_call* call, const char* name, bool fallback)
{
	return ui_agent_arg_flag(call, dd_string_cstr(name), fallback);
}

static bool arg_has(const ui_agent_call* call, const char* name)
{
	return ui_agent_arg_has(call, dd_string_cstr(name));
}

/* Whether the game is built; where it is not, the call fails saying so. */
static bool game_ready(ui_agent_result* result)
{
	if (!app.ready)
	{
		ui_agent_result_fail(result, dd_string_cstr("Game is not ready."));
	}
	return app.ready;
}

static void tool_planet_list(void* context, ui_agent_call* call)
{
	(void)context;
	ui_agent_result* result = ui_agent_call_result(call);
	if (!game_ready(result))
	{
		return;
	}
	txt_json_writer* json = ui_agent_result_json(result);
	txt_json_writer_object(json);
	const size_t length = zp_game_describe_planets(&app.game, json, app.text, sizeof app.text);
	txt_json_writer_end_object(json);
	ui_agent_result_say(result, text_of(length));
}

static void tool_planet_start(void* context, ui_agent_call* call)
{
	(void)context;
	ui_agent_result* result = ui_agent_call_result(call);
	if (!game_ready(result))
	{
		return;
	}
	if (text_is(ui_agent_arg_text(call, dd_string_cstr("screen"), dd_string_cstr("")), "grid"))
	{
		zp_game_return_to_grid(&app.game);
		settle();
		state_changed();
		reply_telemetry(result);
		return;
	}
	/* One past either end stays out of range, for the launch to refuse. */
	const int32_t planet = arg_int(call, "planet", 1, 0, ZP_PLANET_COUNT + 1);
	const bool briefing = arg_flag(call, "briefing", false);
	const bool pause_after = arg_flag(call, "pause_after", true);
	const uint32_t refusals = app.game.refusals;
	const bool launched = zp_game_launch_planet(&app.game, planet - 1, briefing, pause_after);
	settle();
	state_changed();
	if (!launched)
	{
		char message[256];
		if (app.game.refusals != refusals)
		{
			snprintf(message, sizeof message, "Planet %d could not be built: out of memory.", (int)planet);
		}
		else
		{
			snprintf(message, sizeof message,
			         "Planet %d is locked or out of range: call planet_list to see unlocked planets.", (int)planet);
		}
		ui_agent_result_fail(result, dd_string_cstr(message));
		return;
	}
	reply_telemetry(result);
}

static void tool_fly_state(void* context, ui_agent_call* call)
{
	(void)context;
	reply_telemetry(ui_agent_call_result(call));
}

static void tool_fly_step(void* context, ui_agent_call* call)
{
	(void)context;
	ui_agent_result* result = ui_agent_call_result(call);
	if (!game_ready(result))
	{
		return;
	}
	const int32_t frames = arg_int(call, "frames", 10, 1, ZP_FLY_STEP_MAX);
	uint16_t pressed[sizeof kFlightFlags / sizeof kFlightFlags[0]];
	size_t pressed_count = 0;
	for (size_t i = 0; i < sizeof kFlightFlags / sizeof kFlightFlags[0]; ++i)
	{
		if (!arg_flag(call, kFlightFlags[i].name, false))
		{
			continue;
		}
		pressed[pressed_count] = zp_input_code(kFlightFlags[i].key);
		zp_keys_down(&app.keys, pressed[pressed_count]);
		++pressed_count;
	}
	zp_game_set_paused(&app.game, false);
	for (int32_t i = 0; i < frames && !app.game.quit; ++i)
	{
		advance();
		zp_keys_next_step(&app.keys);
	}
	for (size_t i = 0; i < pressed_count; ++i)
	{
		zp_keys_up(&app.keys, pressed[i]);
	}
	zp_keys_next_step(&app.keys);
	zp_game_set_paused(&app.game, arg_flag(call, "pause_after", true));
	state_changed();
	reply_telemetry(result);
}

static void tool_game_control(void* context, ui_agent_call* call)
{
	(void)context;
	ui_agent_result* result = ui_agent_call_result(call);
	if (!game_ready(result))
	{
		return;
	}
	if (arg_has(call, "mute"))
	{
		zp_game_set_muted(&app.game, arg_flag(call, "mute", true));
	}
	bool refused = false;
	if (arg_flag(call, "restart", false))
	{
		const bool pause = arg_has(call, "pause") ? arg_flag(call, "pause", true) : true;
		refused = !zp_game_restart_planet(&app.game, pause);
	}
	else if (arg_has(call, "pause"))
	{
		zp_game_set_paused(&app.game, arg_flag(call, "pause", false));
	}
	if (arg_has(call, "manual"))
	{
		zp_game_set_manual(&app.game, arg_flag(call, "manual", false));
	}
	settle();
	state_changed();
	if (refused)
	{
		ui_agent_result_fail(result, dd_string_cstr("The planet could not be built again: out of memory."));
		return;
	}
	reply_telemetry(result);
}

static void agent_view(void* context, ui_agent_out* out, size_t listed)
{
	(void)context;
	(void)listed;
	if (!app.ready)
	{
		return;
	}
	const size_t length = zp_game_describe(&app.game, out->json, app.text, sizeof app.text);
	ld_string_buf_add(out->text, text_of(length));
}

static const ui_agent_topic kTopics[] = {
	{DD_STR("overview"),
     DD_STR("Flying zpilot over MCP:\n"
            "- planet_list lists all 35 planets (1..35) with archetype, gravity, unlock status and best score.\n"
            "- planet_start launches an unlocked planet (1..35) into Playing or Briefing (pause_after=true by "
            "default), or returns to the star map (screen='grid').\n"
            "- fly_step advances N fixed 60 Hz frames (1..300, default 10) holding any combination of left, right, "
            "thrust, retro, fire, tractor, shield and slow_mo, then pauses cleanly and returns full telemetry.\n"
            "- fly_state reads ship position/velocity/angle/wall_clearance, orb position/attached/delivered, "
            "factory position/hits, escape_y, live counts and nearby hazards/fuel/relics.\n"
            "- game_control sets pause, mute, manual, or restarts the current planet.")},
	{DD_STR("controls"),
     DD_STR("Flight inputs for fly_step (or keys): left/right rotate (A/D), thrust drives forward (W), "
            "retro brakes (S), fire shoots (Space), tractor grapples the orb (E), shield overcharges (Q), "
            "slow_mo dilates time (F). Sessions stay muted unless unmuted via game_control or F3, and save no "
            "progress unless started with -profile:<folder>.")},
};

static const ui_agent_tool kTools[] = {
	{DD_STR("planet_list"), DD_STR("List all 35 planets and progress"),
     DD_STR(
		 "Lists all 35 procedural planets (1..35) with name, archetype, gravity, unlock status, attempts and best score."),
     DD_STR("{\"type\":\"object\",\"additionalProperties\":false}"), DD_STR(""), UI_AGENT_TIER_READ,
     UI_AGENT_TOOL_READ_ONLY | UI_AGENT_TOOL_IDEMPOTENT | UI_AGENT_TOOL_NEEDS_WINDOW, tool_planet_list, NULL},
	{DD_STR("planet_start"), DD_STR("Launch a planet or open the star map"),
     DD_STR(
		 "Launches an unlocked planet by 1-based number (1..35) into Playing (or Briefing when briefing=true), paused by "
		 "default (pause_after=true) for deterministic fly_step play. Pass screen='grid' to return to the star map."),
     DD_STR(
		 "{\"type\":\"object\",\"properties\":{\"planet\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":35,"
		 "\"description\":\"1-based planet number (1..35)\"},\"briefing\":{\"type\":\"boolean\",\"description\":\"Show the "
		 "briefing screen instead of starting flight immediately (default false)\"},\"pause_after\":{\"type\":\"boolean\","
		 "\"description\":\"Pause after launching so the ship waits for fly_step (default true)\"},\"screen\":{\"type\":"
		 "\"string\",\"enum\":[\"grid\"],\"description\":\"Pass 'grid' to return to the star map\"}},"
		 "\"additionalProperties\":false}"),
     DD_STR(""), UI_AGENT_TIER_WRITE, UI_AGENT_TOOL_NEEDS_WINDOW, tool_planet_start, NULL},
	{DD_STR("fly_state"), DD_STR("Read flight and cavern telemetry"),
     DD_STR(
		 "Returns the current screen, planet, score, fuel, shield, objective, ship pose/velocity/wall clearance, orb and "
		 "factory coordinates, live hazard/pickup counts and nearby objects."),
     DD_STR("{\"type\":\"object\",\"additionalProperties\":false}"), DD_STR(""), UI_AGENT_TIER_READ,
     UI_AGENT_TOOL_READ_ONLY | UI_AGENT_TOOL_NEEDS_WINDOW, tool_fly_state, NULL},
	{DD_STR("fly_step"), DD_STR("Step flight physics deterministically"),
     DD_STR(
		 "Advances the 60 Hz flight simulation by an exact number of frames (1..300, default 10) holding the requested "
		 "controls, then pauses cleanly (pause_after=true by default) and returns full flight telemetry."),
     DD_STR(
		 "{\"type\":\"object\",\"properties\":{\"frames\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":300,"
		 "\"description\":\"Number of 60 Hz frames to simulate (default 10)\"},\"left\":{\"type\":\"boolean\","
		 "\"description\":\"Rotate counter-clockwise\"},\"right\":{\"type\":\"boolean\",\"description\":\"Rotate "
		 "clockwise\"},\"thrust\":{\"type\":\"boolean\",\"description\":\"Fire main drive\"},\"retro\":{\"type\":"
		 "\"boolean\",\"description\":\"Fire retro thruster\"},\"fire\":{\"type\":\"boolean\",\"description\":\"Fire "
		 "cannon\"},\"tractor\":{\"type\":\"boolean\",\"description\":\"Engage tractor beam\"},\"shield\":{\"type\":"
		 "\"boolean\",\"description\":\"Overcharge shield\"},\"slow_mo\":{\"type\":\"boolean\",\"description\":\"Engage "
		 "time dilation\"},\"pause_after\":{\"type\":\"boolean\",\"description\":\"Pause after stepping so the ship "
		 "waits for the next call (default true)\"}},\"additionalProperties\":false}"),
     DD_STR(""), UI_AGENT_TIER_WRITE, UI_AGENT_TOOL_NEEDS_WINDOW, tool_fly_step, NULL},
	{DD_STR("game_control"), DD_STR("Pause, mute, manual or restart"),
     DD_STR("Controls non-flight mission actions: set pause, mute or manual (in-game help overlay), or restart=true to "
            "restart the active planet."),
     DD_STR(
		 "{\"type\":\"object\",\"properties\":{\"pause\":{\"type\":\"boolean\",\"description\":\"Pause or resume the "
		 "mission\"},\"mute\":{\"type\":\"boolean\",\"description\":\"Mute or unmute audio\"},\"manual\":{\"type\":"
		 "\"boolean\",\"description\":\"Show or hide the in-game flight manual\"},\"restart\":{\"type\":\"boolean\","
		 "\"description\":\"Restart the current planet\"}},\"additionalProperties\":false}"),
     DD_STR(""), UI_AGENT_TIER_WRITE, UI_AGENT_TOOL_NEEDS_WINDOW, tool_game_control, NULL},
};

static const ui_agent_app kAgent = {
	.ctx = NULL,
	.name = DD_STR("zpilot"),
	.version = DD_STR("1.1.0"),
	.instructions = DD_STR(
		"zpilot is a 60 Hz 2D gravity-and-thrust cave-flying game with 35 procedural planets, rigid body props, "
		"tethered orb extraction and reactor strikes. Use planet_list to see all 35 planets and records, "
		"planet_start to launch an unlocked planet (pausing ready to fly), fly_step to step physics "
		"deterministically for N frames with flight controls held (pausing between calls so the ship never "
		"crashes while thinking), fly_state to read ship/orb/factory/clearance/nearby hazard telemetry, "
		"game_control to pause/mute/restart/show manual, and screenshot (with -mcp-allow:capture) to see the cavern."),
	.topics = kTopics,
	.topic_count = sizeof kTopics / sizeof kTopics[0],
	.tools = kTools,
	.tool_count = sizeof kTools / sizeof kTools[0],
	.view = agent_view,
};

static const ui_app_def kUi = {.name = DD_STR("zpilot")};

/* ---- The application ------------------------------------------------------------------------------------------------- */

/* The audio and the game, given back where start fails after they are begun: the platform calls stop only after a start
   that succeeded. */
static void release(void)
{
	app.ready = false;
	zp_synth_shutdown(&app.synth);
	zp_game_shutdown(&app.game);
}

static dd_status app_start(void* context, const pf_start* start)
{
	(void)context;
	(void)start;
	zp_profile_use_folder(app.record_len > 0 ? app.record : "");
	app.read_only = !app.profile_arg && !app.capture && app.agent_session;
	zp_profile_read_only(app.read_only);
	pf_window_desc desc;
	memset(&desc, 0, sizeof desc);
	desc.title = dd_string_cstr("zpilot");
	desc.size.width = ZP_SHOT_W;
	desc.size.height = ZP_SHOT_H;
	desc.min_size.width = ZP_MIN_W;
	desc.min_size.height = ZP_MIN_H;
	desc.kind = PF_WINDOW_APP;
	desc.flags = app.capture_headless ? (uint32_t)PF_WINDOW_OFFSCREEN : 0u;
	if (app.remember)
	{
		pf_placement placement;
		memset(&placement, 0, sizeof placement);
		if (zp_placement_read(&placement))
		{
			desc.placement = placement;
		}
	}
	dd_status status = pf_window_open(ZP_WINDOW_KEY, &desc);
	if (status != DD_OK)
	{
		fail("platform window creation failed");
		return status;
	}
	if (app.capture_headless && !offscreen_verified())
	{
		fail("headless capture window appeared or took focus");
		return DD_INVALID_ARGUMENT;
	}
	if (!zp_synth_init(&app.synth, app.alloc))
	{
		log_line("audio unavailable, continuing silently");
	}
	if (!zp_game_init(&app.game, &app.keys, app.alloc))
	{
		fail("game initialisation failed: out of memory");
		release();
		return DD_NO_MEMORY;
	}
	/* A window nobody sees is not heard either - the headless capture's, or an agent's session's out of sight, which F3
	   unmutes. */
	pf_window_info info;
	if (window_info(&info) && (info.flags & PF_WINDOW_OFFSCREEN) != 0)
	{
		zp_game_set_muted(&app.game, true);
	}
	flush_audio();
	sync_view();
	app.ready = true;
	status = show_field();
	if (status != DD_OK)
	{
		fail("the field's view could not be shown");
		release();
		return status;
	}
	/* The writer starts once the field it posts to is shown, and after the game's record is read. Without it the game
	   runs on, and says so as each save or screenshot fails. */
	const zp_writer_sink sink = {NULL, post_to_field, post_block_to_field, pf_allocator()};
	dd_error error;
	memset(&error, 0, sizeof error);
	if (!zp_writer_start(&app.writer, app.alloc, &sink, &error))
	{
		char line[ZP_LINE_CAP];
		snprintf(line, sizeof line, "the record and the screenshots cannot be saved: %s", error.text);
		log_line(line);
	}
	return DD_OK;
}

static void app_stop(void* context)
{
	(void)context;
	save_placement();
	zp_game_end_mission(&app.game);
	take_record();
	app.ready = false;
	/* The saves and screenshots that wait are written first: the record reaches the disk before the game goes. */
	zp_writer_stop(&app.writer);
	zp_synth_shutdown(&app.synth);
	zp_profile_use_folder("");
	zp_profile_read_only(false);
	zp_game_shutdown(&app.game);
	dd_arena_free(&app.shots);
}

/* ---- The scripted capture -------------------------------------------------------------------------------------------- */

/* Before the frame's step: the window is still out of sight and the script's keys are held or let go. False ends the
   capture. */
static bool capture_script(int32_t frame)
{
	if (app.capture_headless && !offscreen_verified())
	{
		fail("headless capture window appeared or took focus");
		return false;
	}
	for (size_t i = 0; i < sizeof kTaps / sizeof kTaps[0]; ++i)
	{
		if (kTaps[i].frame != frame)
		{
			continue;
		}
		const uint16_t code = zp_input_code(kTaps[i].key);
		if (code == 0)
		{
			fail("native capture tap could not be queued");
			return false;
		}
		zp_keys_down(&app.keys, code);
		zp_keys_up(&app.keys, code);
	}
	for (size_t i = 0; i < sizeof kScript / sizeof kScript[0]; ++i)
	{
		if (kScript[i].frame == frame)
		{
			set_key(kScript[i].key, kScript[i].down);
		}
	}
	if (frame > 235 && frame < 915)
	{
		set_key(ZP_KEY_UP, (frame % 46) < 13);
		set_key(ZP_KEY_DOWN, (frame % 46) > 30 && (frame % 46) < 36);
		set_key(ZP_KEY_FIRE, (frame % 150) < 8);
		const int32_t c = frame % 260;
		set_key(ZP_KEY_LEFT, c > 200 && c < 213);
		set_key(ZP_KEY_RIGHT, c > 90 && c < 103);
	}
	if (frame > 1110 && frame < 1300)
	{
		set_key(ZP_KEY_UP, (frame % 46) < 15);
		set_key(ZP_KEY_DOWN, (frame % 46) > 32 && (frame % 46) < 38);
		set_key(ZP_KEY_FIRE, (frame % 110) < 8);
		const int32_t c = frame % 300;
		set_key(ZP_KEY_LEFT, c > 230 && c < 244);
		set_key(ZP_KEY_RIGHT, c > 100 && c < 114);
	}
	if (frame >= 1300 && frame < 1430)
	{
		set_key(ZP_KEY_UP, false);
		set_key(ZP_KEY_DOWN, false);
		set_key(ZP_KEY_FIRE, false);
		set_key(ZP_KEY_LEFT, false);
		set_key(ZP_KEY_RIGHT, false);
	}
	if (frame >= 1430)
	{
		set_key(ZP_KEY_UP, true);
	}
	return true;
}

/* The frame's shots, each checked against the screen and planet the table names for it. */
static void capture_shoot(int32_t frame)
{
	for (size_t i = 0; i < sizeof kShots / sizeof kShots[0]; ++i)
	{
		const zp_shot* shot = &kShots[i];
		if (shot->frame != frame)
		{
			continue;
		}
		const uint64_t start = sys_monotonic_ns();
		char message[512];
		if (!save_frame(shot->name, ZP_SHOT_W, ZP_SHOT_H, message, sizeof message))
		{
			char line[ZP_LINE_CAP];
			snprintf(line, sizeof line, "screenshot publication failed at frame %d: %.500s", (int)frame, message);
			fail(line);
			app.capture_failed = true;
			return;
		}
		app.shot_ns += sys_monotonic_ns() - start;
		const zp_mode mode = zp_game_mode(&app.game);
		const int32_t planet = zp_game_planet(&app.game);
		const bool wrong = mode != shot->mode || (shot->planet >= 0 && planet != shot->planet);
		++app.shots_taken;
		char line[160];
		snprintf(line, sizeof line, "capture: frame %d mode %d planet %d %s\n", (int)frame, (int)mode, (int)planet,
		         wrong ? "FAIL" : "PASS");
		write_line(SYS_STREAM_OUT, line);
		if (app.wrong_shot < 0 && wrong)
		{
			app.wrong_shot = (int32_t)i;
		}
	}
}

/* One frame of the capture: the script, the step with its shots, and the keys cleared as the step ends. */
static void capture_frame(int32_t frame)
{
	if (!capture_script(frame))
	{
		app.capture_failed = true;
		return;
	}
	advance();
	state_changed();
	capture_shoot(frame);
	zp_keys_next_step(&app.keys);
}

static int run_capture(void)
{
	zp_game_set_muted(&app.game, true);
	flush_audio();
	if (app.capture_headless)
	{
		write_line(SYS_STREAM_OUT, "capture: hidden window verified\n");
	}
	int32_t rendered = 0;
	while (rendered < ZP_CAPTURE_FRAMES && !app.capture_failed && !app.game.quit && pf_pump(0))
	{
		capture_frame(rendered);
		if (app.capture_failed)
		{
			break;
		}
		++rendered;
	}
	if (app.capture_failed)
	{
		(void)pf_end();
		return 1;
	}
	if (zp_synth_audio_failed(&app.synth))
	{
		log_line("audio stream failed, continuing silently");
	}
	(void)pf_end();
	char line[ZP_LINE_CAP];
	snprintf(line, sizeof line, "capture: %d frames rendered, %d screenshots, states %s\n", (int)rendered,
	         (int)app.shots_taken, app.wrong_shot < 0 ? "PASS" : "FAIL");
	write_line(SYS_STREAM_OUT, line);
	const double draw_mean_ms = app.draws ? (double)app.draw_ns / 1e6 / (double)app.draws : 0.0;
	const double shot_mean_ms = app.shots_taken ? (double)app.shot_ns / 1e6 / (double)app.shots_taken : 0.0;
	snprintf(line, sizeof line, "capture: %.0f window frames drawn, mean %.2f ms, peak %.2f ms; shots %.0f ms each\n",
	         (double)app.draws, draw_mean_ms, (double)app.draw_peak_ns / 1e6, shot_mean_ms);
	write_line(SYS_STREAM_OUT, line);
	if (rendered != ZP_CAPTURE_FRAMES || app.shots_taken != (int32_t)(sizeof kShots / sizeof kShots[0]))
	{
		return 1;
	}
	return app.wrong_shot < 0 ? 0 : ZP_WRONG_SHOT_EXIT + (int)app.wrong_shot;
}

/* Reserve a fresh output folder for both captures; neither mode overwrites an earlier run. */
static bool prepare_capture_profile(void)
{
	dd_error error = {0};
	const dd_status status = sys_dir_create(dd_string_cstr("shots"), &error);
	if (status == DD_OK)
	{
		return true;
	}
	char line[600];
	snprintf(line, sizeof line, "capture needs a working directory without an existing 'shots' entry: %s", error.text);
	fail(line);
	return false;
}

/* ---- Entry ----------------------------------------------------------------------------------------------------------- */

/* The agent's switches, read by libdesktop from the command line: whether it asks for a session or a tool, and whether
   that session's window is shown. Every argument is read, as the platform reads every one: a switch past any count
   would start a session the game did not know it was in. */
static void parse_agent_line(int argc, char** argv, ui_agent_command_line* line)
{
	memset(line, 0, sizeof *line);
	for (int i = 0; i < argc; ++i)
	{
		(void)ui_agent_command_line_read(line, dd_string_cstr(argv[i]));
	}
}

static bool agent_wanted(int argc, char** argv)
{
	ui_agent_command_line line;
	memset(&line, 0, sizeof line);
	parse_agent_line(argc, argv, &line);
	return ui_agent_command_line_wanted(&line);
}

static bool agent_visible(int argc, char** argv)
{
	ui_agent_command_line line;
	memset(&line, 0, sizeof line);
	parse_agent_line(argc, argv, &line);
	ui_agent_options options;
	memset(&options, 0, sizeof options);
	ui_agent_command_line_options(&line, &options);
	return options.presence == (uint32_t)UI_AGENT_PRESENCE_VISIBLE;
}

/* A folder named on the command line, in full, as the game names it: a relative one is found from where the game runs,
   whether or not it is made yet. */
static void full_folder(char* out, size_t cap, size_t* out_len, const char* named, size_t len)
{
	char storage[ZP_PATH_CAP];
	dd_string full = {NULL, 0};
	dd_error error;
	memset(&error, 0, sizeof error);
	if (sys_path_canonical(dd_string_make((const uint8_t*)named, len),
	                       dd_slice_u8_make((uint8_t*)storage, sizeof storage), &full, &error) == DD_OK &&
	    full.len < cap)
	{
		memcpy(out, full.p, full.len);
		out[full.len] = '\0';
		*out_len = full.len;
		return;
	}
	size_t n = 0;
	if (zp_os_path_is_absolute(named, len))
	{
		if (len >= cap)
		{
			return;
		}
		n = len;
		memcpy(out, named, n);
	}
	else
	{
		dd_string current = {NULL, 0};
		if (sys_folder_path(SYS_FOLDER_CURRENT, dd_slice_u8_make((uint8_t*)storage, sizeof storage), &current,
		                    &error) != DD_OK)
		{
			return;
		}
		const size_t joined = current.len + 1 + len;
		if (joined >= cap)
		{
			return;
		}
		memcpy(out, current.p, current.len);
		out[current.len] = zp_os_path_separator();
		memcpy(out + current.len + 1, named, len);
		n = joined;
	}
	out[n] = '\0';
	*out_len = n;
}

int main(int argc, char** argv)
{
	const char* folder = NULL;
	size_t folder_len = 0;
	for (int i = 1; i < argc; ++i)
	{
		const char* named = NULL;
		size_t named_len = 0;
		if (!zp_profile_switch(argv[i], &named, &named_len))
		{
			continue;
		}
		if (named_len == 0)
		{
			write_line(SYS_STREAM_ERR, "zpilot: -profile names a folder: -profile:<folder>.\n");
			return 2;
		}
		folder = named;
		folder_len = named_len;
	}
	app.alloc = sys_heap_allocator();
	app.capture_headless = zp_has_switch(argc, argv, "--capture-headless") ||
	                       zp_has_switch(argc, argv, "-capture-headless");
	app.capture = app.capture_headless || zp_has_switch(argc, argv, "-capture");
	app.agent_session = agent_wanted(argc, argv);
	app.remember = !app.capture && (!app.agent_session || agent_visible(argc, argv));
	app.wrong_shot = -1;
	if (folder)
	{
		app.profile_arg = true;
		full_folder(app.profile, sizeof app.profile, &app.profile_len, folder, folder_len);
		if (app.profile_len == 0)
		{
			write_line(SYS_STREAM_ERR, "zpilot: could not resolve -profile:<folder>\n");
			return 1;
		}
		memcpy(app.record, app.profile, app.profile_len + 1);
		app.record_len = app.profile_len;
	}
	if (app.capture && !prepare_capture_profile())
	{
		return 1;
	}
	if (app.capture)
	{
		full_folder(app.record, sizeof app.record, &app.record_len, "shots", strlen("shots"));
		if (app.record_len == 0)
		{
			fail("could not resolve the capture directory");
			return 1;
		}
	}

	dd_arena_init_growable(&app.shots, app.alloc, ZP_SHOT_ARENA_BYTES);
	pf_config config;
	memset(&config, 0, sizeof config);
	config.name = dd_string_cstr("zpilot");
	config.alloc = app.alloc;
	config.render = PF_RENDER_SOFTWARE_DEFAULT;
	config.ui = &kUi;
	config.agent = &kAgent;
	config.steps_per_second = app.capture ? 0u : (uint32_t)ZP_STEPS_PER_SECOND;
	config.data_place = app.profile_arg || app.capture ? (uint32_t)PF_DATA_FOLDER : (uint32_t)PF_DATA_SYSTEM;
	if (app.profile_arg)
	{
		config.data_folder = dd_string_make((const uint8_t*)app.profile, app.profile_len);
	}
	else if (app.capture)
	{
		config.data_folder = dd_string_make((const uint8_t*)app.record, app.record_len);
	}
	pf_app callbacks;
	memset(&callbacks, 0, sizeof callbacks);
	callbacks.start = app_start;
	callbacks.step = app_step;
	callbacks.stop = app_stop;
	if (app.capture)
	{
		if (pf_begin(&config, &callbacks) != DD_OK)
		{
			return 1;
		}
		return run_capture();
	}
	return pf_run(&config, &callbacks);
}
