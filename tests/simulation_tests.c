/* zpilot's simulation tests: the game starts on the title screen with menu music and no audio events; its mute and its
   menus are keys; a launched planet holds its briefing; flight emits its cues with no audio engine attached, and stays
   bounded when nothing drains them. Each case builds the game from the test's allocator, its record read-only in a
   folder of the case's own, and frees it. The PCM conversion the audio stream is fed through is here too. */
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "dd_test.h"
#include "fixture.h"
#include "game.h"
#include "input.h"
#include "profile.h"
#include "synth.h"
#include "zpilot_tests.h"

enum
{
	kSimEvents = ZP_MAX_AUDIO_EVENTS,
	kUndrainedEvents = ZP_MAX_AUDIO_EVENTS * 4,
	kBriefingHold = 45 /* steps: the briefing holds input for 0.7 s */
};

static const float kStep = 1.0f / 60.0f;

static zp_game game;
static zp_keys keys;

static bool sim_open(dd_test* t, const char* name)
{
	char folder[ZP_TEST_PATH_CAP];
	size_t folder_len = 0;
	if (!zp_test_dir(t, name, folder, sizeof folder, &folder_len))
	{
		return false;
	}
	zp_profile_use_folder(folder);
	zp_profile_read_only(true);
	memset(&game, 0, sizeof game);
	memset(&keys, 0, sizeof keys);
	if (!DD_EXPECT(t, zp_game_init(&game, &keys, t->alloc)))
	{
		zp_profile_read_only(false);
		zp_profile_use_folder("");
		return false;
	}
	return true;
}

static void sim_close(void)
{
	zp_game_shutdown(&game);
	zp_profile_read_only(false);
	zp_profile_use_folder("");
}

static size_t take_events(zp_audio_event* events, size_t cap)
{
	return zp_game_take_audio_events(&game, events, cap);
}

static bool has_sfx(const zp_audio_event* events, size_t count, zp_sfx id)
{
	for (size_t i = 0; i < count; ++i)
	{
		if (events[i].id == id)
		{
			return true;
		}
	}
	return false;
}

static void step(void)
{
	zp_game_step(&game, kStep);
	zp_keys_next_step(&keys);
}

/* A key tapped: down and up before the step, as a press between two steps. */
static void tap(zp_key key)
{
	const uint16_t code = zp_input_code(key);
	zp_keys_down(&keys, code);
	zp_keys_up(&keys, code);
	step();
}

/* From the title, through the star map and the briefing, into flight on the first planet. */
static bool fly(dd_test* t)
{
	zp_audio_event events[kSimEvents];
	tap(ZP_KEY_START);
	tap(ZP_KEY_START);
	for (int32_t i = 0; i < kBriefingHold; ++i)
	{
		step();
	}
	tap(ZP_KEY_START);
	(void)take_events(events, kSimEvents);
	return DD_EXPECT(t, zp_game_mode(&game) == ZP_MODE_PLAYING);
}

static void starts_on_title_in_silence(dd_test* t)
{
	zp_audio_event events[kSimEvents];
	if (!sim_open(t, "title"))
	{
		return;
	}
	DD_EXPECT(t, zp_game_mode(&game) == ZP_MODE_TITLE);
	DD_EXPECT(t, game.audio_state.music_intensity == 0 && game.audio_state.thrust == 0.0f && !game.audio_state.muted);
	DD_EXPECT(t, take_events(events, kSimEvents) == 0);
	sim_close();
}

static void mute_key_toggles_mute(dd_test* t)
{
	zp_audio_event events[kSimEvents];
	if (!sim_open(t, "mute"))
	{
		return;
	}
	tap(ZP_KEY_MUTE);
	DD_EXPECT(t, game.audio_state.muted);
	const size_t count = take_events(events, kSimEvents);
	DD_EXPECT(t, has_sfx(events, count, ZP_SFX_UI));
	DD_EXPECT(t, take_events(events, kSimEvents) == 0);
	tap(ZP_KEY_MUTE);
	DD_EXPECT(t, !game.audio_state.muted);
	sim_close();
}

static void start_key_walks_the_menus(dd_test* t)
{
	zp_audio_event events[kSimEvents];
	if (!sim_open(t, "menus"))
	{
		return;
	}
	tap(ZP_KEY_START);
	DD_EXPECT(t, zp_game_mode(&game) == ZP_MODE_GRID);
	size_t count = take_events(events, kSimEvents);
	DD_EXPECT(t, has_sfx(events, count, ZP_SFX_UI));
	tap(ZP_KEY_START);
	DD_EXPECT(t, zp_game_mode(&game) == ZP_MODE_BRIEFING);
	count = take_events(events, kSimEvents);
	DD_EXPECT(t, has_sfx(events, count, ZP_SFX_LAUNCH));
	for (int32_t i = 0; i < kBriefingHold; ++i)
	{
		step();
	}
	tap(ZP_KEY_START);
	DD_EXPECT(t, zp_game_mode(&game) == ZP_MODE_PLAYING);
	DD_EXPECT(t, game.audio_state.music_intensity >= 1);
	sim_close();
}

/* Fly and fire with no audio sink attached: thrust rises and shots emit their cue. */
static void flight_emits_its_cues(dd_test* t)
{
	zp_audio_event events[kSimEvents];
	if (!sim_open(t, "flight"))
	{
		return;
	}
	if (fly(t))
	{
		zp_keys_down(&keys, zp_input_code(ZP_KEY_UP));
		zp_keys_down(&keys, zp_input_code(ZP_KEY_FIRE));
		bool heard_shot = false;
		for (int32_t i = 0; i < 20; ++i)
		{
			step();
			const size_t count = take_events(events, kSimEvents);
			if (has_sfx(events, count, ZP_SFX_SHOT))
			{
				heard_shot = true;
			}
		}
		DD_EXPECT(t, game.audio_state.thrust > 0.0f);
		DD_EXPECT(t, heard_shot);
	}
	sim_close();
}

static void paused_briefing_and_instant_retry(dd_test* t)
{
	if (!sim_open(t, "retry"))
	{
		return;
	}
	DD_EXPECT(t, zp_game_launch_planet(&game, 0, true, true));
	for (int32_t i = 0; i < 360; ++i)
	{
		step();
	}
	DD_EXPECT(t, game.mode == ZP_MODE_BRIEFING && game.paused);
	tap(ZP_KEY_PAUSE);
	for (int32_t i = 0; i < kBriefingHold; ++i)
	{
		step();
	}
	tap(ZP_KEY_START);
	DD_EXPECT(t, game.mode == ZP_MODE_PLAYING && !game.paused);
	tap(ZP_KEY_PAUSE);
	game.fuel = 1.0f;
	tap(ZP_KEY_RESTART);
	DD_EXPECT(t, game.mode == ZP_MODE_PLAYING && !game.paused && game.fuel > 95.0f);
	/* End this attempt by flying directly out without the orb. */
	zp_world_body(&game.world, game.ship_body)->pos.y = game.field.escape_y + 30.0f;
	step();
	DD_EXPECT(t, game.mode == ZP_MODE_RESULTS && game.profile.rows[0].attempts == 1);
	tap(ZP_KEY_RESTART);
	DD_EXPECT(t, game.mode == ZP_MODE_PLAYING && !game.paused && game.profile.rows[0].attempts == 1);
	game.run.lost = true;
	game.mode = ZP_MODE_DYING;
	tap(ZP_KEY_RESTART);
	DD_EXPECT(t, game.mode == ZP_MODE_PLAYING && !game.paused && game.profile.rows[0].attempts == 2);
	sim_close();
}

/* Flies the ship out above the field without the orb: the attempt ends, and is the game's to save. */
static bool abandon(dd_test* t, uint32_t number)
{
	zp_world_body(&game.world, game.ship_body)->pos.y = game.field.escape_y + 30.0f;
	step();
	zp_attempt attempt;
	memset(&attempt, 0, sizeof attempt);
	return DD_EXPECT(t, game.mode == ZP_MODE_RESULTS) && DD_EXPECT(t, zp_game_take_record(&game, &attempt)) &&
	       DD_EXPECT(t, attempt.number == number && attempt.planet == 0 && !attempt.completed) &&
	       DD_EXPECT(t, !zp_game_take_record(&game, &attempt));
}

/* A save's result is applied only while its attempt is the game's last: one heard after a later attempt ended - the
   writer's, late - changes neither the record nor the run's word on its save. */
static void stale_record_result_is_dropped(dd_test* t)
{
	if (!sim_open(t, "stale-record"))
	{
		return;
	}
	if (fly(t) && abandon(t, 1))
	{
		tap(ZP_KEY_RESTART);
		if (DD_EXPECT(t, game.mode == ZP_MODE_PLAYING) && abandon(t, 2))
		{
			zp_profile older;
			memset(&older, 0, sizeof older);
			older.rows[0].attempts = 41;
			zp_game_record_saved(&game, 1, false, &older);
			DD_EXPECT(t, game.profile.rows[0].attempts == 2 && !game.run.save_failed && game.run.attempt == 2);
			zp_profile latest;
			memset(&latest, 0, sizeof latest);
			latest.rows[0].attempts = 42;
			zp_game_record_saved(&game, 2, false, &latest);
			DD_EXPECT(t, game.profile.rows[0].attempts == 42 && game.run.save_failed);
		}
	}
	sim_close();
}

static void cannon_tap_survives_a_frame_without_physics(dd_test* t)
{
	zp_audio_event events[kSimEvents];
	if (!sim_open(t, "cannon-tap"))
	{
		return;
	}
	if (fly(t))
	{
		zp_keys_down(&keys, zp_input_code(ZP_KEY_SLOW));
		tap(ZP_KEY_FIRE);
		DD_EXPECT(t, take_events(events, kSimEvents) == 0);
		step();
		const size_t count = take_events(events, kSimEvents);
		DD_EXPECT(t, has_sfx(events, count, ZP_SFX_SHOT));
		for (int32_t i = 0; i < 40; ++i)
		{
			step();
		}
		DD_EXPECT(t, game.bullet_count <= 1);
		DD_EXPECT(t, !has_sfx(events, take_events(events, kSimEvents), ZP_SFX_SHOT));
	}
	sim_close();
}

static void tractor_draws_in_fuel(dd_test* t)
{
	if (!sim_open(t, "tractor"))
	{
		return;
	}
	if (fly(t) && DD_EXPECT(t, game.fuel_cells.len > 0))
	{
		zp_fuel_cell* cell = &((zp_fuel_cell*)game.fuel_cells.p)[0];
		const zp_vec2 start = zp_add2(game.ship_pos, zp_v2(10, 0));
		cell->p = start;
		step();
		DD_EXPECT(t, cell->alive && cell->p.x == start.x && cell->p.y == start.y);
		zp_keys_down(&keys, zp_input_code(ZP_KEY_TRACTOR));
		step();
		DD_EXPECT(t, cell->alive && cell->p.x < start.x);
		cell->p = zp_add2(game.ship_pos, zp_v2(2, 0));
		game.fuel = 50;
		step();
		DD_EXPECT(t, !cell->alive && game.fuel > 80);
	}
	sim_close();
}

static void tethered_orb_counts_as_one_completed_run(dd_test* t)
{
	if (!sim_open(t, "extract"))
	{
		return;
	}
	if (fly(t))
	{
		const zp_vec2 start = zp_v2(game.ship_pos.x, game.field.escape_y - 20.0f);
		game.ship_pos = start;
		game.pod_pos = zp_add2(start, zp_v2(0, -7));
		zp_world_body(&game.world, game.ship_body)->pos = game.ship_pos;
		zp_world_body(&game.world, game.pod_body)->pos = game.pod_pos;
		zp_keys_down(&keys, zp_input_code(ZP_KEY_TRACTOR));
		step();
		DD_EXPECT(t, game.pod_attached && game.run.orb_reached);
		zp_keys_up(&keys, zp_input_code(ZP_KEY_TRACTOR));
		step();
		zp_keys_down(&keys, zp_input_code(ZP_KEY_TRACTOR));
		step();
		step();
		DD_EXPECT(t, !game.pod_attached);
		zp_keys_up(&keys, zp_input_code(ZP_KEY_TRACTOR));
		step();
		zp_keys_down(&keys, zp_input_code(ZP_KEY_TRACTOR));
		step();
		if (DD_EXPECT(t, game.pod_attached && game.run.orb_reached))
		{
			zp_world_body(&game.world, game.ship_body)->pos.y += 40.0f;
			zp_world_body(&game.world, game.pod_body)->pos.y += 40.0f;
			for (size_t i = 0; i < game.rope_link_count; ++i)
			{
				zp_world_body(&game.world, game.rope_links[i])->pos.y += 40.0f;
			}
			step();
			DD_EXPECT(t, game.mode == ZP_MODE_RESULTS && game.pod_delivered && game.run.completed);
			DD_EXPECT(t, game.profile.rows[0].completed && game.profile.rows[0].attempts == 1);
		}
	}
	sim_close();
}

static void repeat_draw_and_generation_reuse_scratch(dd_test* t)
{
	static draw_list list;
	if (!sim_open(t, "scratch"))
	{
		return;
	}
	dd_arena commands;
	dd_arena_init_growable(&commands, t->alloc, (size_t)4 << 20);
	if (fly(t) && DD_EXPECT(t, dd_arena_reserve(&commands, 1)))
	{
		zp_game_set_paused(&game, true);
		zp_game_set_manual(&game, true);
		const dd_arena_mark mark = dd_arena_save(&commands);
		const ld_rect bounds = {0, 0, 400, 300};
		draw_recorder rec = draw_list_begin(&list, &commands);
		DD_EXPECT(t, zp_game_draw(&game, &rec, bounds));
		dd_arena_restore(&commands, mark);
		const uint64_t draws_begin = t->tally.asked;
		int32_t whole = 0;
		for (int32_t i = 0; i < 240; ++i)
		{
			rec = draw_list_begin(&list, &commands);
			whole += zp_game_draw(&game, &rec, bounds) ? 1 : 0;
			dd_arena_restore(&commands, mark);
		}
		DD_EXPECT_EQ_I64(t, 240, whole);
		DD_EXPECT_EQ_U64(t, draws_begin, t->tally.asked);
		const uint64_t launches_begin = t->tally.live_bytes;
		for (int32_t i = 0; i < 6; ++i)
		{
			DD_EXPECT(t, zp_game_restart_planet(&game, true));
		}
		DD_EXPECT_EQ_U64(t, launches_begin, t->tally.live_bytes);
	}
	dd_arena_free(&commands);
	sim_close();
}

/* Stepping without draining the events stays bounded where nothing consumes them. */
static void undrained_events_stay_bounded(dd_test* t)
{
	static zp_audio_event undrained[kUndrainedEvents];
	if (!sim_open(t, "undrained"))
	{
		return;
	}
	if (fly(t))
	{
		zp_keys_down(&keys, zp_input_code(ZP_KEY_UP));
		zp_keys_down(&keys, zp_input_code(ZP_KEY_FIRE));
		for (int32_t i = 0; i < 420; ++i)
		{
			step();
		}
		zp_keys_release_all(&keys);
		DD_EXPECT(t, take_events(undrained, kUndrainedEvents) <= (size_t)ZP_MAX_AUDIO_EVENTS);
	}
	sim_close();
}

/* ---- Refused memory ---------------------------------------------------------------------------------------------------- */

static uint64_t chunks_of(const dd_arena* a)
{
	uint64_t n = 0;
	for (const dd_arena_chunk* c = a->chunks; c != NULL; c = c->prev)
	{
		++n;
	}
	return n;
}

/* The star map after a refusal: stepped, drawn whole and described, with nothing of the planet left to read. */
static void star_map_holds(dd_test* t, zp_refusal refused)
{
	static draw_list list;
	static char text[512];
	static uint8_t json_storage[4096];
	DD_EXPECT(t, zp_game_mode(&game) == ZP_MODE_GRID && !game.level_ready && game.refused == refused);
	DD_EXPECT(t, game.level.chunks == NULL && game.ship_body < 0 && game.world.bodies.len == 0);
	for (int32_t i = 0; i < 30; ++i)
	{
		step();
	}
	dd_arena commands;
	dd_arena_init_growable(&commands, t->alloc, (size_t)4 << 20);
	draw_recorder rec = draw_list_begin(&list, &commands);
	DD_EXPECT(t, zp_game_draw(&game, &rec, (ld_rect){0, 0, 400, 300}));
	dd_arena_free(&commands);

	txt_json_writer json;
	txt_json_writer_init(&json, dd_slice_u8_make(json_storage, sizeof json_storage));
	txt_json_writer_object(&json);
	const size_t len = zp_game_describe_telemetry(&game, &json, text, sizeof text);
	txt_json_writer_end_object(&json);
	DD_EXPECT(t,
	          len < sizeof text && strstr(text, refused == ZP_REFUSED_FLIGHT ? "the flight was called off"
	                                                                         : "the landing was called off") != NULL);
}

/* Each allocation a landing makes, refused in turn: the landing is called off, the level arena is given back whole, the
   star map says so, and the next landing flies. */
static void refused_landing_stays_on_the_star_map(dd_test* t)
{
	if (!sim_open(t, "refused-landing"))
	{
		return;
	}
	tap(ZP_KEY_START);
	const uint64_t before = t->tally.asked;
	if (DD_EXPECT(t, zp_game_launch_planet(&game, 0, true, true)))
	{
		const uint64_t n = t->tally.asked - before;
		const uint64_t live = t->tally.live_count;
		const uint64_t live_without_level = live - chunks_of(&game.level);
		DD_EXPECT(t, n > 0);
		for (uint64_t i = 1; i <= n; ++i)
		{
			dd_tally_refuse_nth(&t->tally, i);
			const bool launched = zp_game_launch_planet(&game, 0, true, true);
			t->tally.refuse_at = 0;
			if (!DD_EXPECT(t, !launched && game.refusals == i) ||
			    !DD_EXPECT_EQ_U64(t, live_without_level, t->tally.live_count))
			{
				break;
			}
		}
		DD_EXPECT_EQ_U64(t, n, t->tally.refused);
		star_map_holds(t, ZP_REFUSED_LANDING);
		tap(ZP_KEY_START);
		DD_EXPECT(t, zp_game_mode(&game) == ZP_MODE_BRIEFING && game.level_ready && game.refusals == n);
		DD_EXPECT_EQ_U64(t, live, t->tally.live_count);
	}
	sim_close();
}

/* A flight whose world is refused memory is called off at the end of its step: the rope it was making is cut, the level is
   given back whole, the star map says so, no attempt is counted, and the next landing flies. */
static void refused_flight_is_called_off(dd_test* t)
{
	if (!sim_open(t, "refused-flight"))
	{
		return;
	}
	if (fly(t))
	{
		const zp_vec2 start = zp_v2(game.ship_pos.x, game.field.escape_y - 20.0f);
		game.ship_pos = start;
		game.pod_pos = zp_add2(start, zp_v2(0, -7));
		zp_world_body(&game.world, game.ship_body)->pos = game.ship_pos;
		zp_world_body(&game.world, game.pod_body)->pos = game.pod_pos;
		/* The level's chunk is full and the bodies have no room, so the rope's first link asks for a chunk: refused. */
		(void)dd_arena_alloc_uninit(&game.level, game.level.cap - game.level.used, 1);
		game.world.bodies.cap = game.world.bodies.len;
		dd_tally_refuse_nth(&t->tally, 1);
		zp_keys_down(&keys, zp_input_code(ZP_KEY_TRACTOR));
		step();
		t->tally.refuse_at = 0;
		zp_keys_up(&keys, zp_input_code(ZP_KEY_TRACTOR));
		DD_EXPECT_EQ_U64(t, 1, t->tally.refused);
		DD_EXPECT(t, !game.pod_attached && game.rope_link_count == 0 && game.refusals == 1);
		DD_EXPECT(t, game.profile.rows[0].attempts == 0);
		star_map_holds(t, ZP_REFUSED_FLIGHT);
		tap(ZP_KEY_START);
		DD_EXPECT(t, zp_game_mode(&game) == ZP_MODE_BRIEFING && game.level_ready);
	}
	sim_close();
}

/* A frame the frame arena cannot hold is drawn short, and says so; the next one is whole. */
static void refused_frame_is_drawn_short(dd_test* t)
{
	static draw_list list;
	if (!sim_open(t, "refused-frame"))
	{
		return;
	}
	dd_arena commands;
	dd_arena_init_growable(&commands, t->alloc, (size_t)4 << 20);
	if (fly(t) && DD_EXPECT(t, dd_arena_reserve(&commands, 1)))
	{
		const ld_rect bounds = {0, 0, 400, 300};
		const dd_arena_mark mark = dd_arena_save(&commands);
		draw_recorder rec = draw_list_begin(&list, &commands);
		DD_EXPECT(t, zp_game_draw(&game, &rec, bounds));
		dd_arena_restore(&commands, mark);
		const dd_arena_mark open = dd_arena_save(&game.frame);
		(void)dd_arena_alloc_uninit(&game.frame, game.frame.cap - game.frame.used, 1);
		dd_tally_refuse_nth(&t->tally, 1);
		rec = draw_list_begin(&list, &commands);
		DD_EXPECT(t, !zp_game_draw(&game, &rec, bounds));
		t->tally.refuse_at = 0;
		DD_EXPECT_EQ_U64(t, 1, t->tally.refused);
		dd_arena_restore(&commands, mark);
		dd_arena_restore(&game.frame, open);
		rec = draw_list_begin(&list, &commands);
		DD_EXPECT(t, zp_game_draw(&game, &rec, bounds));
	}
	dd_arena_free(&commands);
	sim_close();
}

/* An init refused an allocation fails and leaves nothing live. A sample of them: each init generates every planet card,
   which takes most of a second in a debug build. */
static void refused_init_leaves_nothing(dd_test* t)
{
	char folder[ZP_TEST_PATH_CAP];
	size_t folder_len = 0;
	if (!zp_test_dir(t, "refused-init", folder, sizeof folder, &folder_len))
	{
		return;
	}
	zp_profile_use_folder(folder);
	zp_profile_read_only(true);
	memset(&game, 0, sizeof game);
	memset(&keys, 0, sizeof keys);
	const uint64_t live = t->tally.live_count;
	const uint64_t before = t->tally.asked;
	if (DD_EXPECT(t, zp_game_init(&game, &keys, t->alloc)))
	{
		const uint64_t n = t->tally.asked - before;
		zp_game_shutdown(&game);
		const uint64_t picks[] = {1, 2, 3, n / 2, n};
		for (size_t i = 0; i < sizeof picks / sizeof picks[0]; ++i)
		{
			memset(&game, 0, sizeof game);
			dd_tally_refuse_nth(&t->tally, picks[i]);
			const bool ok = zp_game_init(&game, &keys, t->alloc);
			t->tally.refuse_at = 0;
			if (!DD_EXPECT(t, !ok) || !DD_EXPECT_EQ_U64(t, live, t->tally.live_count))
			{
				break;
			}
		}
	}
	zp_profile_read_only(false);
	zp_profile_use_folder("");
}

/* Each landing starts the game's random source from the same seed, so a relaunch replays the planet's own draws. */
static void landing_starts_from_the_same_draws(dd_test* t)
{
	if (!sim_open(t, "landing_draws"))
	{
		return;
	}
	if (DD_EXPECT(t, zp_game_launch_planet(&game, 0, false, false)))
	{
		const zp_rng first = game.rng;
		zp_keys_down(&keys, zp_input_code(ZP_KEY_UP));
		zp_keys_down(&keys, zp_input_code(ZP_KEY_FIRE));
		for (int32_t i = 0; i < 120; ++i)
		{
			step();
		}
		zp_keys_release_all(&keys);
		DD_EXPECT(t, zp_game_restart_planet(&game, false));
		DD_EXPECT(t, memcmp(&first, &game.rng, sizeof first) == 0);
	}
	sim_close();
}

/* A tethered orb is not out, so the live score does not credit it; the results grade it the same way. */
static void live_score_does_not_credit_a_tethered_orb(dd_test* t)
{
	if (!sim_open(t, "live_orb"))
	{
		return;
	}
	if (fly(t))
	{
		const zp_vec2 start = zp_v2(game.ship_pos.x, game.field.escape_y - 20.0f);
		game.ship_pos = start;
		game.pod_pos = zp_add2(start, zp_v2(0, -7));
		zp_world_body(&game.world, game.ship_body)->pos = game.ship_pos;
		zp_world_body(&game.world, game.pod_body)->pos = game.pod_pos;
		zp_keys_down(&keys, zp_input_code(ZP_KEY_TRACTOR));
		step();
		if (DD_EXPECT(t, game.pod_attached && game.run.orb_reached))
		{
			/* The orb reached (15) with fuel and field intact (20 + 20); the 35 for an orb out is not earned. */
			DD_EXPECT(t, zp_game_live_score(&game) <= 55);
		}
	}
	sim_close();
}

/* The flight's clock, which a failing reactor's pull on the wells follows, stands still through a pause: the same
   flight replays the same however long it was paused. */
static void pause_holds_the_flight_clock(dd_test* t)
{
	if (!sim_open(t, "pause_clock"))
	{
		return;
	}
	if (fly(t))
	{
		step();
		const float flown = game.sim_time;
		zp_game_set_paused(&game, true);
		for (int32_t i = 0; i < 90; ++i)
		{
			step();
		}
		DD_EXPECT(t, game.sim_time == flown);
		zp_game_set_paused(&game, false);
		for (int32_t i = 0; i < 4; ++i)
		{
			step();
		}
		DD_EXPECT(t, game.sim_time > flown);
	}
	sim_close();
}
/* Every planet's mines start apart, their bodies clear of rock, and outside every well's
   keep-out: moving a mine off a well's centre never puts it on another mine or in rock. */
static void mines_start_apart_open_and_out_of_wells(dd_test* t)
{
	dd_arena level, scratch;
	dd_arena_init_growable(&level, t->alloc, (size_t)16 << 20);
	dd_arena_init_growable(&scratch, t->alloc, (size_t)16 << 20);
	for (int32_t index = 0; index < ZP_PLANET_COUNT; ++index)
	{
		const zp_level_spec spec = zp_level_spec_for(index);
		zp_field f;
		memset(&f, 0, sizeof f);
		const dd_arena_mark mark = dd_arena_save(&level);
		if (!DD_EXPECT(t, zp_field_generate(&f, &spec, &level, &scratch)))
		{
			dd_arena_restore(&level, mark);
			continue;
		}
		const zp_vec2* mines = f.mine_pos.p;
		const zp_well_site* wells = f.wells.p;
		bool apart = true, open = true, clear = true;
		for (size_t m = 0; m < f.mine_pos.len; ++m)
		{
			open = open && zp_field_sample(&f, mines[m]) < -1.4f;
			for (size_t q = m + 1; q < f.mine_pos.len; ++q)
			{
				apart = apart && zp_length2(zp_sub2(mines[m], mines[q])) >= 9.0f;
			}
			for (size_t w = 0; w < f.wells.len; ++w)
			{
				clear = clear && zp_length2(zp_sub2(mines[m], wells[w].pos)) >= wells[w].radius * 0.45f - 0.01f;
			}
		}
		DD_EXPECT(t, apart);
		DD_EXPECT(t, open);
		DD_EXPECT(t, clear);
		dd_arena_restore(&level, mark);
	}
	dd_arena_free(&scratch);
	dd_arena_free(&level);
}

static const dd_test_case kSimulationCases[] = {
	{"starts_on_title_in_silence", starts_on_title_in_silence},
	{"mute_key_toggles_mute", mute_key_toggles_mute},
	{"start_key_walks_the_menus", start_key_walks_the_menus},
	{"flight_emits_its_cues", flight_emits_its_cues},
	{"paused_briefing_and_instant_retry", paused_briefing_and_instant_retry},
	{"stale_record_result_is_dropped", stale_record_result_is_dropped},
	{"cannon_tap_survives_a_frame_without_physics", cannon_tap_survives_a_frame_without_physics},
	{"tractor_draws_in_fuel", tractor_draws_in_fuel},
	{"tethered_orb_counts_as_one_completed_run", tethered_orb_counts_as_one_completed_run},
	{"live_score_does_not_credit_a_tethered_orb", live_score_does_not_credit_a_tethered_orb},
	{"landing_starts_from_the_same_draws", landing_starts_from_the_same_draws},
	{"repeat_draw_and_generation_reuse_scratch", repeat_draw_and_generation_reuse_scratch},
	{"undrained_events_stay_bounded", undrained_events_stay_bounded},
	{"refused_landing_stays_on_the_star_map", refused_landing_stays_on_the_star_map},
	{"refused_flight_is_called_off", refused_flight_is_called_off},
	{"refused_frame_is_drawn_short", refused_frame_is_drawn_short},
	{"refused_init_leaves_nothing", refused_init_leaves_nothing},
	{"pause_holds_the_flight_clock", pause_holds_the_flight_clock},
	{"mines_start_apart_open_and_out_of_wells", mines_start_apart_open_and_out_of_wells},
};

const dd_test_suite zp_simulation_suite = {"simulation", kSimulationCases,
                                           sizeof kSimulationCases / sizeof kSimulationCases[0]};

/* ---- The PCM conversion ---------------------------------------------------------------------------------------------- */

static void samples_clip_and_round(dd_test* t)
{
	DD_EXPECT_EQ_I64(t, -32767, zp_audio_sample_to_pcm16(-2.0f));
	DD_EXPECT_EQ_I64(t, -32767, zp_audio_sample_to_pcm16(-1.0f));
	DD_EXPECT_EQ_I64(t, 16384, zp_audio_sample_to_pcm16(0.5f));
	DD_EXPECT_EQ_I64(t, 32767, zp_audio_sample_to_pcm16(1.0f));
	DD_EXPECT_EQ_I64(t, 32767, zp_audio_sample_to_pcm16(2.0f));
}

static void non_finite_samples_are_silent(dd_test* t)
{
	DD_EXPECT_EQ_I64(t, 0, zp_audio_sample_to_pcm16(NAN));
	DD_EXPECT_EQ_I64(t, 0, zp_audio_sample_to_pcm16(INFINITY));
}

static const dd_test_case kPcmCases[] = {
	{"samples_clip_and_round", samples_clip_and_round},
	{"non_finite_samples_are_silent", non_finite_samples_are_silent},
};

const dd_test_suite zp_pcm_suite = {"pcm", kPcmCases, sizeof kPcmCases / sizeof kPcmCases[0]};
