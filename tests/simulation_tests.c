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
#include "libdesktop/sys/path.h"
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
static bool abandon(dd_test* t, uint32_t number, zp_attempt* attempt)
{
	zp_world_body(&game.world, game.ship_body)->pos.y = game.field.escape_y + 30.0f;
	step();
	zp_attempt taken;
	memset(&taken, 0, sizeof taken);
	const bool ok = DD_EXPECT(t, game.mode == ZP_MODE_RESULTS) && DD_EXPECT(t, zp_game_take_record(&game, &taken)) &&
	                DD_EXPECT(t, taken.number == number && taken.planet == 0 && !taken.completed) &&
	                DD_EXPECT(t, !zp_game_take_record(&game, &taken));
	*attempt = taken;
	return ok;
}

/* A save's result is applied only while its attempt is the game's last: one heard after a later attempt ended - the
   writer's, late - changes neither the record nor the run's word on its save. */
static void stale_record_result_is_dropped(dd_test* t)
{
	if (!sim_open(t, "stale-record"))
	{
		return;
	}
	zp_attempt first, second;
	if (fly(t) && abandon(t, 1, &first))
	{
		tap(ZP_KEY_RESTART);
		if (DD_EXPECT(t, game.mode == ZP_MODE_PLAYING) && abandon(t, 2, &second))
		{
			zp_profile older;
			memset(&older, 0, sizeof older);
			older.rows[0].attempts = 41;
			zp_game_record_saved(&game, &first, false, &older);
			DD_EXPECT(t, game.profile.rows[0].attempts == 2 && !game.run.save_failed && game.run.attempt == 2);
			zp_profile latest;
			memset(&latest, 0, sizeof latest);
			latest.rows[0].attempts = 42;
			zp_game_record_saved(&game, &second, false, &latest);
			/* The first attempt's save failed too, and was never on disk: the latest record is counted with it, 42 and 1. */
			DD_EXPECT(t, game.profile.rows[0].attempts == 43 && game.run.save_failed);
		}
	}
	sim_close();
}

/* Starts a flight on the first planet, unpaused, from the star map or a briefing. */
static void start_flight(void)
{
	(void)zp_game_launch_planet(&game, 0, false, false);
}

/* The ship is lost as kill_ship leaves it: the wreck, with its run marked lost. */
static void lose_ship(void)
{
	game.run.lost = true;
	game.mode = ZP_MODE_DYING;
	game.mode_time = 0;
}

/* Takes the attempt the game ended, once: it is numbered number, and was flown on the first planet. */
static bool took_attempt(dd_test* t, uint32_t number)
{
	zp_attempt attempt;
	memset(&attempt, 0, sizeof attempt);
	return DD_EXPECT(t, zp_game_take_record(&game, &attempt)) &&
	       DD_EXPECT(t, attempt.number == number && attempt.planet == 0) &&
	       DD_EXPECT(t, !zp_game_take_record(&game, &attempt));
}

static bool nothing_taken(dd_test* t)
{
	zp_attempt attempt;
	memset(&attempt, 0, sizeof attempt);
	return DD_EXPECT(t, !zp_game_take_record(&game, &attempt));
}

/* Hauls the orb out of the planet and up through the exit: the run is completed, and its results show. */
static bool haul_orb_out(dd_test* t)
{
	const zp_vec2 start = zp_v2(game.ship_pos.x, game.field.escape_y - 20.0f);
	game.ship_pos = start;
	game.pod_pos = zp_add2(start, zp_v2(0, -7));
	zp_world_body(&game.world, game.ship_body)->pos = game.ship_pos;
	zp_world_body(&game.world, game.pod_body)->pos = game.pod_pos;
	zp_keys_down(&keys, zp_input_code(ZP_KEY_TRACTOR));
	step();
	if (!DD_EXPECT(t, game.pod_attached && game.run.orb_reached))
	{
		zp_keys_release_all(&keys);
		return false;
	}
	zp_world_body(&game.world, game.ship_body)->pos.y += 40.0f;
	zp_world_body(&game.world, game.pod_body)->pos.y += 40.0f;
	for (size_t i = 0; i < game.rope_link_count; ++i)
	{
		zp_world_body(&game.world, game.rope_links[i])->pos.y += 40.0f;
	}
	step();
	zp_keys_release_all(&keys);
	return DD_EXPECT(t, game.mode == ZP_MODE_RESULTS && game.pod_delivered && game.run.completed);
}

/* Escape from a lost ship ends its attempt as the wreck's own two seconds would: the attempt is counted and taken for the record,
   and the game is on the star map. */
static void escape_from_dying_counts_the_attempt(dd_test* t)
{
	if (!sim_open(t, "escape-dying"))
	{
		return;
	}
	if (fly(t))
	{
		const uint32_t before = game.attempts;
		lose_ship();
		tap(ZP_KEY_QUIT);
		DD_EXPECT(t, game.mode == ZP_MODE_GRID && game.attempts == before + 1);
		(void)took_attempt(t, before + 1);
	}
	sim_close();
}

/* Restart, the star map and a relaunch each leave a lost ship the same way Escape does: its attempt is counted once. */
static void every_exit_from_a_lost_ship_counts_it(dd_test* t)
{
	if (!sim_open(t, "wreck-exits"))
	{
		return;
	}
	if (fly(t))
	{
		uint32_t number = game.attempts + 1;
		lose_ship();
		DD_EXPECT(t, zp_game_restart_planet(&game, false) && game.mode == ZP_MODE_PLAYING);
		DD_EXPECT_EQ_U64(t, number, game.attempts);
		(void)took_attempt(t, number);

		number = game.attempts + 1;
		lose_ship();
		zp_game_return_to_grid(&game);
		DD_EXPECT(t, game.mode == ZP_MODE_GRID);
		DD_EXPECT_EQ_U64(t, number, game.attempts);
		(void)took_attempt(t, number);

		start_flight();
		number = game.attempts + 1;
		lose_ship();
		DD_EXPECT(t, zp_game_launch_planet(&game, 0, false, false) && game.mode == ZP_MODE_PLAYING);
		DD_EXPECT_EQ_U64(t, number, game.attempts);
		(void)took_attempt(t, number);
	}
	sim_close();
}

/* A flight left in the air is abandoned by every exit: the first Escape pauses it, the second, a restart, the star map and a
   relaunch each count nothing and take no record. */
static void every_exit_from_a_flight_abandons_it(dd_test* t)
{
	if (!sim_open(t, "flight-exits"))
	{
		return;
	}
	if (fly(t))
	{
		const uint32_t before = game.attempts;
		tap(ZP_KEY_QUIT);
		DD_EXPECT(t, game.mode == ZP_MODE_PLAYING && game.paused);
		tap(ZP_KEY_QUIT);
		DD_EXPECT(t, game.mode == ZP_MODE_GRID && game.attempts == before);
		(void)nothing_taken(t);

		start_flight();
		DD_EXPECT(t, zp_game_restart_planet(&game, false) && game.mode == ZP_MODE_PLAYING && game.attempts == before);
		(void)nothing_taken(t);
		DD_EXPECT(t, zp_game_launch_planet(&game, 0, false, false) && game.attempts == before);
		(void)nothing_taken(t);
		zp_game_return_to_grid(&game);
		DD_EXPECT(t, game.mode == ZP_MODE_GRID && game.attempts == before);
		(void)nothing_taken(t);
	}
	sim_close();
}

/* The rule every exit from a mission follows: only a lost ship's attempt is counted when it is left. */
static void only_a_lost_ship_counts_on_leave(dd_test* t)
{
	DD_EXPECT(t, zp_mission_counts_on_leave(ZP_MODE_DYING));
	DD_EXPECT(t, !zp_mission_counts_on_leave(ZP_MODE_PLAYING));
	DD_EXPECT(t, !zp_mission_counts_on_leave(ZP_MODE_BRIEFING));
	DD_EXPECT(t, !zp_mission_counts_on_leave(ZP_MODE_RESULTS));
	DD_EXPECT(t, !zp_mission_counts_on_leave(ZP_MODE_GRID));
	DD_EXPECT(t, !zp_mission_counts_on_leave(ZP_MODE_TITLE));
}

static bool effects_are_clear(void)
{
	for (int32_t i = 0; i < ZP_SHOCKS; ++i)
	{
		if (game.shocks[i].strength != 0.0f)
		{
			return false;
		}
	}
	return game.shake == 0.0f && game.flash == 0.0f && game.shake_offset.x == 0.0f && game.shake_offset.y == 0.0f;
}

/* A wreck leaves a shockwave, a flash, a shake and its offset. None of them is left for the star map, or the briefing of the
   next planet, to show: they decay only in play, so a value left over would freeze there. */
static void effects_reset_when_a_planet_starts(dd_test* t)
{
	if (!sim_open(t, "effects"))
	{
		return;
	}
	if (fly(t))
	{
		for (int32_t round = 0; round < 3; ++round)
		{
			game.shake = 1.0f;
			game.shake_offset = zp_v2(1.0f, -1.0f);
			game.flash = 0.8f;
			game.shocks[0].world = game.ship_pos;
			game.shocks[0].t = 0.3f;
			game.shocks[0].strength = 1.0f;
			lose_ship();
			if (round == 0)
			{
				tap(ZP_KEY_QUIT);
				DD_EXPECT(t, game.mode == ZP_MODE_GRID);
			}
			else if (round == 1)
			{
				DD_EXPECT(t, zp_game_restart_planet(&game, false));
			}
			else
			{
				/* The wreck runs its time out, and the results are left for the map. */
				game.mode_time = 1.99f;
				for (int32_t i = 0; i < 1000 && game.mode != ZP_MODE_RESULTS; ++i)
				{
					step();
				}
				DD_EXPECT(t, game.mode == ZP_MODE_RESULTS);
				game.mode_time = 1.0f;
				tap(ZP_KEY_START);
				DD_EXPECT(t, game.mode == ZP_MODE_GRID);
			}
			(void)took_attempt(t, game.attempts);
			DD_EXPECT(t, effects_are_clear());
			start_flight();
			DD_EXPECT(t, effects_are_clear());
			zp_game_return_to_grid(&game);
			DD_EXPECT(t, zp_game_launch_planet(&game, 0, true, true) && game.mode == ZP_MODE_BRIEFING);
			step();
			step();
			DD_EXPECT(t, effects_are_clear());
		}
	}
	sim_close();
}

/* A save that failed is kept in memory. The next save reads a disk record without that attempt, and the attempt is counted into it
   again, so the improvement the pilot flew is kept whatever later saves do. Only the later attempt reaches the disk. */
static void failed_save_is_kept_across_a_later_save(dd_test* t)
{
	if (!sim_open(t, "unsaved"))
	{
		return;
	}
	zp_profile_read_only(false);
	zp_attempt first, second;
	memset(&first, 0, sizeof first);
	memset(&second, 0, sizeof second);
	if (fly(t) && haul_orb_out(t) && DD_EXPECT(t, zp_game_take_record(&game, &first)))
	{
		DD_EXPECT(t, first.number == 1 && first.completed && first.percent > 0);
		/* The first run's save fails on its commit, so the record on disk stays as it was. */
		zp_profile failed_view;
		bool read = false;
		sys_test_set_atomic_file_failure(SYS_ATOMIC_TEST_COMMIT);
		const bool saved = zp_profile_submit(&failed_view, first.planet, first.percent, first.relics, first.completed,
		                                     &read);
		sys_test_set_atomic_file_failure(SYS_ATOMIC_TEST_NONE);
		DD_EXPECT(t, !saved && read);
		zp_game_record_saved(&game, &first, saved, read ? &failed_view : NULL);
		DD_EXPECT(t, game.run.save_failed && game.profile.rows[0].best_score == first.percent);

		tap(ZP_KEY_RESTART);
		DD_EXPECT(t, game.mode == ZP_MODE_PLAYING && abandon(t, 2, &second));
		zp_profile later_view;
		const bool saved_later = zp_profile_submit(&later_view, second.planet, second.percent, second.relics,
		                                           second.completed, &read);
		DD_EXPECT(t, saved_later && read);
		zp_game_record_saved(&game, &second, saved_later, read ? &later_view : NULL);
		DD_EXPECT(t, !game.run.save_failed && game.profile.rows[0].attempts == 2);
		DD_EXPECT(t, game.profile.rows[0].best_score == first.percent && game.profile.rows[0].completed == 1);

		zp_profile disk;
		zp_profile_load(&disk);
		DD_EXPECT(t, disk.rows[0].attempts == 1 && disk.rows[0].best_score == 0);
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
		/* Let go of with no factory left to break, the orb is what there is to do: leaving without it is abandoning it. */
		const bool factory_broken = game.reactor_dead;
		game.reactor_dead = true;
		DD_EXPECT(t, strcmp(zp_game_objective(&game), "TRACTOR THE ORB") == 0);
		game.reactor_dead = factory_broken;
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

/* Whether a planet, built fine or coarse, generates and its blueprint can be flown. Both arenas are given back as they were. */
static bool generates_flyable(dd_arena* level, dd_arena* scratch, const zp_level_spec* spec, bool coarse)
{
	zp_field f;
	memset(&f, 0, sizeof f);
	const dd_arena_mark level_mark = dd_arena_save(level);
	const dd_arena_mark scratch_mark = dd_arena_save(scratch);
	const bool built = coarse ? zp_field_generate_coarse(&f, spec, level, scratch)
	                          : zp_field_generate(&f, spec, level, scratch);
	const bool flyable = built && zp_field_flyable(&f, scratch);
	dd_arena_restore(scratch, scratch_mark);
	dd_arena_restore(level, level_mark);
	return flyable;
}

/* A blueprint whose orb lies behind a full-height wall of rock from the start cannot be flown, so the check refuses it: the planet
   generator's check is shown to fail where a route is missing, not only to pass. */
static void sealed_orb_is_not_flyable(dd_test* t)
{
	enum
	{
		kCols = 20,
		kRows = 10
	};
	static float values[kCols * kRows];
	for (int32_t y = 0; y < kRows; ++y)
	{
		for (int32_t x = 0; x < kCols; ++x)
		{
			float v = -10.0f;
			if (x == 0 || x == kCols - 1 || y == 0)
			{
				v = 12.0f;
			}
			if (x == 10)
			{
				v = 12.0f;
			}
			values[(size_t)y * kCols + (size_t)x] = v;
		}
	}
	zp_field f;
	memset(&f, 0, sizeof f);
	f.nx = kCols;
	f.ny = kRows;
	f.cell = 2.0f;
	f.max = zp_v2(22.0f, 18.0f);
	f.v = values;
	f.start_pos = zp_v2(8, 10);
	f.reactor_pos = zp_v2(6, 10);
	f.orb_pos = zp_v2(30, 10);
	f.escape_y = 12.0f;
	dd_arena scratch;
	dd_arena_init_growable(&scratch, t->alloc, (size_t)1 << 20);
	DD_EXPECT(t, !zp_field_flyable(&f, &scratch));
	DD_EXPECT(t, !scratch.failed);
	dd_arena_free(&scratch);
}

/* Every planet is built fine and coarse, and its blueprint can be flown: the orb and the factory are reachable from the start, and the
   orb from the sky above the exit, over the open space the ship flies with. The first planet that fails is named. */
static void every_planet_is_flyable(dd_test* t)
{
	dd_arena level, scratch;
	dd_arena_init_growable(&level, t->alloc, (size_t)16 << 20);
	dd_arena_init_growable(&scratch, t->alloc, (size_t)16 << 20);
	int64_t first_refused = -1;
	for (int32_t index = 0; index < ZP_PLANET_COUNT; ++index)
	{
		const zp_level_spec spec = zp_level_spec_for(index);
		const bool fine = generates_flyable(&level, &scratch, &spec, false);
		const bool coarse = generates_flyable(&level, &scratch, &spec, true);
		if ((!fine || !coarse) && first_refused < 0)
		{
			first_refused = index;
		}
	}
	DD_EXPECT_EQ_I64(t, -1, first_refused);
	dd_arena_free(&scratch);
	dd_arena_free(&level);
}

/* The fixed step is 1/120 s and a 60 Hz frame runs exactly two of them: sixty frames are one second of flight, with no drift, and
   slow motion runs at 0.40 of that. */
static void sixty_frames_are_two_fixed_steps_each(dd_test* t)
{
	if (!sim_open(t, "clock"))
	{
		return;
	}
	if (fly(t))
	{
		const float start = game.sim_time;
		for (int32_t i = 0; i < 60; ++i)
		{
			step();
		}
		DD_EXPECT(t, game.mode == ZP_MODE_PLAYING);
		DD_EXPECT_NEAR(t, 1.0, (double)(game.sim_time - start), 1e-4);
		zp_keys_down(&keys, zp_input_code(ZP_KEY_SLOW));
		const float slow = game.sim_time;
		for (int32_t i = 0; i < 60; ++i)
		{
			step();
		}
		zp_keys_up(&keys, zp_input_code(ZP_KEY_SLOW));
		DD_EXPECT(t, game.mode == ZP_MODE_PLAYING);
		DD_EXPECT_NEAR(t, 0.4, (double)(game.sim_time - slow), 1e-3);
	}
	sim_close();
}

/* A field of open space 12 by 8 cells of 2 units, with rock round its edge and a wall one column thick across its middle: the wall
   is rock between about 11.5 and 12.5 units, a little under a cell, and open on either side of it. */
static void thin_wall_field(zp_field* f, float* values)
{
	memset(f, 0, sizeof *f);
	f->nx = 12;
	f->ny = 8;
	f->cell = 2.0f;
	f->min = zp_v2(0, 0);
	f->max = zp_v2(22.0f, 14.0f);
	f->v = values;
	for (int32_t y = 0; y < f->ny; ++y)
	{
		for (int32_t x = 0; x < f->nx; ++x)
		{
			float v = -1.0f;
			if (x == 0 || x == f->nx - 1 || y == 0)
			{
				v = 12.0f;
			}
			if (x == 6)
			{
				v = 0.3f;
			}
			values[(size_t)y * (size_t)f->nx + (size_t)x] = v;
		}
	}
}

/* A segment that crosses the wall is blocked, though it steps over it between samples two units apart; one that stays on a side is
   clear, and so is one above the map. A segment that leaves the map through its side is blocked, as the rock beyond it is. */
static void thin_wall_blocks_a_segment(dd_test* t)
{
	float values[12 * 8];
	zp_field f;
	thin_wall_field(&f, values);
	DD_EXPECT(t, !zp_field_segment_clear(&f, zp_v2(4, 8), zp_v2(20, 8)));
	DD_EXPECT(t, !zp_field_segment_clear(&f, zp_v2(4, 2), zp_v2(20, 12)));
	DD_EXPECT(t, zp_field_segment_clear(&f, zp_v2(4, 8), zp_v2(11, 8)));
	DD_EXPECT(t, zp_field_segment_clear(&f, zp_v2(13, 8), zp_v2(20, 8)));
	DD_EXPECT(t, zp_field_segment_clear(&f, zp_v2(4, 16), zp_v2(20, 16)));
	DD_EXPECT(t, !zp_field_segment_clear(&f, zp_v2(4, 8), zp_v2(-2, 8)));
}

/* A blast set off on one side of the thin wall shoves the body in front of it and not the one behind: the wall eats the wave. */
static void thin_wall_stops_a_blast(dd_test* t)
{
	float values[12 * 8];
	zp_field f;
	thin_wall_field(&f, values);
	dd_arena arena;
	dd_arena_init_growable(&arena, t->alloc, (size_t)1 << 20);
	zp_world world;
	zp_world_reset(&world, &arena, &f, zp_v2(0, 0));
	zp_body front = zp_body_make();
	front.pos = zp_v2(8, 8);
	zp_body behind = zp_body_make();
	behind.pos = zp_v2(16, 8);
	const int32_t in_front = zp_world_add_body(&world, front, 1.0f);
	const int32_t in_back = zp_world_add_body(&world, behind, 1.0f);
	zp_world_apply_blast(&world, zp_v2(4, 8), 20.0f, 100.0f);
	DD_EXPECT(t, zp_length2(zp_world_body(&world, in_front)->vel) > 0.0f);
	DD_EXPECT(t, zp_length2(zp_world_body(&world, in_back)->vel) == 0.0f);
	dd_arena_free(&arena);
}

/* A box asleep on another falls when the one under it is removed. */
static void removed_support_wakes_what_it_held(dd_test* t)
{
	dd_arena arena;
	dd_arena_init_growable(&arena, t->alloc, (size_t)1 << 20);
	zp_world world;
	zp_world_reset(&world, &arena, NULL, zp_v2(0, -10));
	zp_body floor = zp_body_make();
	floor.shape = zp_make_box(10, 1);
	floor.flags = ZP_BF_STATIC;
	zp_body box = zp_body_make();
	box.shape = zp_make_box(1, 1);
	box.pos = zp_v2(0, 2);
	(void)zp_world_add_body(&world, floor, 1.0f);
	const int32_t lower = zp_world_add_body(&world, box, 1.0f);
	box.pos = zp_v2(0, 4);
	const int32_t upper = zp_world_add_body(&world, box, 1.0f);
	for (int32_t i = 0; i < 600; ++i)
	{
		zp_world_step(&world, 1.0f / 120.0f);
	}
	if (DD_EXPECT(t, zp_world_body(&world, lower)->asleep && zp_world_body(&world, upper)->asleep))
	{
		zp_world_remove_body(&world, lower);
		for (int32_t i = 0; i < 240; ++i)
		{
			zp_world_step(&world, 1.0f / 120.0f);
		}
		const float y = zp_world_body(&world, upper)->pos.y;
		DD_EXPECT(t, y > 1.5f && y < 2.5f);
	}
	dd_arena_free(&arena);
}

/* A long shelf is hit where it is, not anywhere in the circle round it. */
static void shot_meets_a_shelf_where_it_is_drawn(dd_test* t)
{
	zp_body shelf = zp_body_make();
	shelf.shape = zp_make_box(6.0f, 0.75f);
	shelf.pos = zp_v2(20, 10);
	DD_EXPECT(t, zp_body_touches_circle(&shelf, zp_v2(20, 10), 0.4f));
	DD_EXPECT(t, zp_body_touches_circle(&shelf, zp_v2(26.2f, 10), 0.4f));
	DD_EXPECT(t, zp_body_touches_circle(&shelf, zp_v2(24, 11), 0.4f));
	DD_EXPECT(t, !zp_body_touches_circle(&shelf, zp_v2(20, 13), 0.4f));
	DD_EXPECT(t, !zp_body_touches_circle(&shelf, zp_v2(27, 10), 0.4f));
	shelf.ang = ZP_PI * 0.5f;
	DD_EXPECT(t, zp_body_touches_circle(&shelf, zp_v2(20, 16.2f), 0.4f));
	DD_EXPECT(t, !zp_body_touches_circle(&shelf, zp_v2(23, 10), 0.4f));
}

static void enemy_shot_at_the_ship(void)
{
	zp_bullet shot;
	memset(&shot, 0, sizeof shot);
	shot.p = zp_add2(game.ship_pos, zp_v2(0, 2.5f));
	shot.v = zp_v2(0, -10);
	shot.life = 1.0f;
	game.bullets[0] = shot;
	game.bullet_count = 1;
}

/* A shot on the field pauses its recharge for 0.3 s and leaves it up: the next shot is deflected too. */
static void light_hit_pauses_the_recharge_only(dd_test* t)
{
	if (!sim_open(t, "light-hit"))
	{
		return;
	}
	if (fly(t))
	{
		game.invuln = 0;
		game.shield = 50;
		for (int32_t i = 0; i < 2; ++i)
		{
			const float before = game.shield;
			enemy_shot_at_the_ship();
			step();
			DD_EXPECT(t, game.bullet_count == 1 && game.bullets[0].player);
			DD_EXPECT(t, game.shield < before - 3.0f && game.shield_lock <= 0.0f && game.shield_pause > 0.0f);
		}
		game.bullet_count = 0;
		const float hit = game.shield;
		for (int32_t i = 0; i < 12; ++i)
		{
			step();
		}
		DD_EXPECT(t, game.shield <= hit);
		for (int32_t i = 0; i < 30; ++i)
		{
			step();
		}
		DD_EXPECT(t, game.shield > hit);
	}
	sim_close();
}

/* The first planet in flight, emptied of enemies and of rock but for a flat floor, with the ship height above it falling at speed
   and the field at shield. */
static float dive_floor(void)
{
	return game.field.min.y + 12.0f;
}

static void set_dive(float height, float speed, float shield)
{
	game.turrets.len = 0;
	game.mines.len = 0;
	game.drones.len = 0;
	game.invuln = 0;
	game.shield = shield;
	for (int32_t y = 0; y < game.field.ny; ++y)
	{
		const float v = dive_floor() - (game.field.min.y + (float)y * game.field.cell);
		for (int32_t x = 0; x < game.field.nx; ++x)
		{
			game.field.v[(size_t)y * (size_t)game.field.nx + (size_t)x] = v;
		}
	}
	zp_body* b = zp_world_body(&game.world, game.ship_body);
	b->pos.y = dive_floor() + height;
	b->vel = zp_v2(0, -speed);
	game.ship_pos = b->pos;
}

/* Flies on, and returns the fastest the ship rose. */
static float fly_on(int32_t steps)
{
	float up = 0;
	for (int32_t i = 0; i < steps && game.mode == ZP_MODE_PLAYING; ++i)
	{
		step();
		up = fmaxf(up, zp_world_body(&game.world, game.ship_body)->vel.y);
	}
	return up;
}

/* The field stops a dive and holds the ship clear of the rock, for a price in field alone. The hull pays when the dive is too fast for
   it, and for the same dive with the field drained or offline. */
static void hull_pays_only_when_the_field_cannot_push(dd_test* t)
{
	static const struct
	{
		float speed, shield;
		bool offline, hurt;
	} kDives[] = {
		{3.0f, 100.0f, false, false}, {18.0f, 100.0f, false, false}, {18.0f, 60.0f, false, false},
		{30.0f, 100.0f, false, true}, {18.0f, 2.0f, false, true},    {18.0f, 100.0f, true, true},
	};
	if (!sim_open(t, "dives"))
	{
		return;
	}
	for (size_t i = 0; i < sizeof kDives / sizeof kDives[0]; ++i)
	{
		start_flight();
		set_dive(9.0f, kDives[i].speed, kDives[i].shield);
		game.shield_lock = kDives[i].offline ? 5.0f : 0.0f;
		(void)fly_on(60);
		if (!DD_EXPECT(t, (game.hull < 100.0f) == kDives[i].hurt))
		{
			printf("dive %d: hull %.1f\n", (int)i, (double)game.hull);
		}
		if (!kDives[i].hurt)
		{
			DD_EXPECT(t, game.ship_pos.y > dive_floor() + 2.0f);
		}
	}
	sim_close();
}

/* Resting on the field costs nothing, so a parked ship keeps its fuel. */
static void resting_on_the_field_is_free(dd_test* t)
{
	if (!sim_open(t, "resting"))
	{
		return;
	}
	start_flight();
	set_dive(5.0f, 0.0f, 100.0f);
	(void)fly_on(600);
	const float fuel = game.fuel;
	(void)fly_on(120);
	DD_EXPECT(t, game.shield == 100.0f && game.fuel == fuel && game.hull == 100.0f);
	DD_EXPECT(t, game.ship_pos.y > dive_floor() + 2.0f);
	sim_close();
}

/* The field pushes off a drum on its legs as it does off rock, and the drum stays on them. */
static void field_pushes_off_a_prop(dd_test* t)
{
	if (!sim_open(t, "prop-push"))
	{
		return;
	}
	start_flight();
	set_dive(60.0f, 0.0f, 100.0f);
	const zp_prop* held = NULL;
	for (size_t i = 0; i < game.props.len && !held; ++i)
	{
		const zp_prop* p = &((const zp_prop*)game.props.p)[i];
		held = p->alive && p->joint_a >= 0 ? p : NULL;
	}
	if (DD_EXPECT(t, held != NULL))
	{
		const zp_body* prop = zp_world_body(&game.world, held->body);
		zp_body* ship = zp_world_body(&game.world, game.ship_body);
		ship->pos = zp_add2(prop->pos, zp_v2(0, prop->shape.bound + 9.0f));
		ship->vel = zp_v2(0, -15.0f);
		game.ship_pos = ship->pos;
		const float up = fly_on(60);
		DD_EXPECT(t, up > 5.0f && game.hull == 100.0f && game.shield < 100.0f);
		DD_EXPECT(t, held->alive && zp_world_joint(&game.world, held->joint_a)->alive);
	}
	sim_close();
}

/* A shot or a ram meets the field first: the hull pays only for what it could not take, and the ship is lost only with the last
   of the hull. */
static void hull_takes_what_gets_past_the_field(dd_test* t)
{
	if (!sim_open(t, "overflow"))
	{
		return;
	}
	start_flight();
	set_dive(60.0f, 0.0f, 50.0f);
	enemy_shot_at_the_ship();
	step();
	DD_EXPECT(t, game.shield < 47.0f && game.hull == 100.0f);

	game.shield = 0;
	enemy_shot_at_the_ship();
	(void)fly_on(20);
	const float pierced = game.hull;
	DD_EXPECT(t, game.bullet_count == 0 && pierced < 100.0f && game.mode == ZP_MODE_PLAYING);

	zp_drone drone;
	memset(&drone, 0, sizeof drone);
	drone.alive = true;
	drone.hp = 1.0f;
	drone.p = game.ship_pos;
	if (DD_EXPECT(t, zp_list_append(&game.drones, &game.level, &drone, sizeof drone)))
	{
		game.spec.drone_strength = 0;
		game.shield = 5.0f;
		game.shield_flash = 0;
		game.shield_pause = 1.0f;
		step();
		DD_EXPECT_NEAR(t, (double)pierced - 3.0, (double)game.hull, 0.01);
	}

	game.hull = 1.0f;
	game.shield = 0;
	enemy_shot_at_the_ship();
	(void)fly_on(20);
	DD_EXPECT(t, game.hull == 0.0f && game.mode == ZP_MODE_DYING && game.run.lost);
	sim_close();
}

/* The orb is solid too: swung or drawn at the ship it is pushed off, not taken on the hull. */
static void field_pushes_off_the_orb(dd_test* t)
{
	if (!sim_open(t, "orb-push"))
	{
		return;
	}
	start_flight();
	set_dive(60.0f, 0.0f, 100.0f);
	zp_body* orb = zp_world_body(&game.world, game.pod_body);
	orb->pos = zp_add2(game.ship_pos, zp_v2(0, 9.0f));
	orb->vel = zp_v2(0, -16.0f);
	game.pod_pos = orb->pos;
	zp_world_wake(&game.world, game.pod_body);
	float nearest = 9.0f;
	for (int32_t i = 0; i < 60; ++i)
	{
		step();
		nearest = fminf(nearest, zp_length2(zp_sub2(game.pod_pos, game.ship_pos)));
	}
	DD_EXPECT(t, nearest > 2.7f && nearest < 8.0f);
	DD_EXPECT(t, game.hull == 100.0f);
	sim_close();
}

/* The field swats a drone beside the ship while it flares, and not while it is offline. */
static void offline_field_sweeps_nothing(dd_test* t)
{
	if (!sim_open(t, "offline-sweep"))
	{
		return;
	}
	start_flight();
	for (int32_t offline = 0; offline < 2; ++offline)
	{
		set_dive(60.0f, 0.0f, 100.0f);
		zp_drone drone;
		memset(&drone, 0, sizeof drone);
		drone.alive = true;
		drone.hp = 1.0f;
		drone.p = zp_add2(game.ship_pos, zp_v2(3.6f, 0));
		if (!DD_EXPECT(t, zp_list_append(&game.drones, &game.level, &drone, sizeof drone)))
		{
			break;
		}
		game.shield_lock = offline ? 5.0f : 0.0f;
		game.shield_flash = 1.0f;
		step();
		const float hp = ((const zp_drone*)game.drones.p)[0].hp;
		DD_EXPECT(t, offline ? hp == 1.0f : hp < 1.0f);
	}
	sim_close();
}

/* A flare throws a mine clear and leaves its fuse as it was: no key asks for it, so it must not set the mine off sooner. */
static void flare_throws_a_mine_clear(dd_test* t)
{
	if (!sim_open(t, "flare-mine"))
	{
		return;
	}
	start_flight();
	set_dive(60.0f, 0.0f, 100.0f);
	zp_mine mine;
	memset(&mine, 0, sizeof mine);
	mine.alive = true;
	mine.p = zp_add2(game.ship_pos, zp_v2(3.6f, 0));
	mine.fuse = 1.0f;
	if (DD_EXPECT(t, zp_list_append(&game.mines, &game.level, &mine, sizeof mine)))
	{
		const size_t index = game.mines.len - 1;
		game.shield_flash = 1.0f;
		step();
		const zp_mine* m = &((const zp_mine*)game.mines.p)[index];
		DD_EXPECT(t, m->alive && m->v.x > 0.5f);
		DD_EXPECT(t, m->fuse > 0.9f);
	}
	sim_close();
}

static const dd_test_case kSimulationCases[] = {
	{"starts_on_title_in_silence", starts_on_title_in_silence},
	{"mute_key_toggles_mute", mute_key_toggles_mute},
	{"start_key_walks_the_menus", start_key_walks_the_menus},
	{"flight_emits_its_cues", flight_emits_its_cues},
	{"paused_briefing_and_instant_retry", paused_briefing_and_instant_retry},
	{"stale_record_result_is_dropped", stale_record_result_is_dropped},
	{"escape_from_dying_counts_the_attempt", escape_from_dying_counts_the_attempt},
	{"every_exit_from_a_lost_ship_counts_it", every_exit_from_a_lost_ship_counts_it},
	{"every_exit_from_a_flight_abandons_it", every_exit_from_a_flight_abandons_it},
	{"only_a_lost_ship_counts_on_leave", only_a_lost_ship_counts_on_leave},
	{"effects_reset_when_a_planet_starts", effects_reset_when_a_planet_starts},
	{"failed_save_is_kept_across_a_later_save", failed_save_is_kept_across_a_later_save},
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
	{"every_planet_is_flyable", every_planet_is_flyable},
	{"sealed_orb_is_not_flyable", sealed_orb_is_not_flyable},
	{"sixty_frames_are_two_fixed_steps_each", sixty_frames_are_two_fixed_steps_each},
	{"thin_wall_blocks_a_segment", thin_wall_blocks_a_segment},
	{"thin_wall_stops_a_blast", thin_wall_stops_a_blast},
	{"removed_support_wakes_what_it_held", removed_support_wakes_what_it_held},
	{"shot_meets_a_shelf_where_it_is_drawn", shot_meets_a_shelf_where_it_is_drawn},
	{"light_hit_pauses_the_recharge_only", light_hit_pauses_the_recharge_only},
	{"hull_pays_only_when_the_field_cannot_push", hull_pays_only_when_the_field_cannot_push},
	{"resting_on_the_field_is_free", resting_on_the_field_is_free},
	{"field_pushes_off_a_prop", field_pushes_off_a_prop},
	{"hull_takes_what_gets_past_the_field", hull_takes_what_gets_past_the_field},
	{"field_pushes_off_the_orb", field_pushes_off_the_orb},
	{"offline_field_sweeps_nothing", offline_field_sweeps_nothing},
	{"flare_throws_a_mine_clear", flare_throws_a_mine_clear},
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
