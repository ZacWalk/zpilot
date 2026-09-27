/* zpilot - gameplay: flight model, rigid body props, turrets, scoring rubric, particle systems, planet select and HUD. The state is
   one zp_game the application keeps for its life. Per-planet records live in the level arena, reset at each landing; the
   transient ones - particles, shards, bullets, audio cues - are fixed pools. */
#ifndef ZP_GAME_H
#define ZP_GAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "audio.h"
#include "common.h"
#include "field.h"
#include "figures.h"
#include "input.h"
#include "libdesktop/base.h"
#include "libdesktop/draw/list.h"
#include "libdesktop/text/json_write.h"
#include "physics.h"
#include "profile.h"
#include "renderer.h"
#include "terrain.h"

enum
{
	ZP_THUMB_W = 32,
	ZP_THUMB_H = 20,
	/* The caps the game has always kept: particles and shards stop being added at these counts; bullets never were capped, and
	   the pool is sized past anything a planet reaches. */
	ZP_MAX_PARTICLES = 13000,
	ZP_MAX_SHARDS = 1800,
	ZP_MAX_BULLETS = 1024,
	ZP_MAX_AUDIO_EVENTS = 128,
	ZP_MAX_LAMPS = 256,
	ZP_MAX_LIGHTS = 8,
	ZP_ROPE_LINKS = 3,
	ZP_SHOCKS = 4
};

typedef enum zp_mode
{
	ZP_MODE_TITLE,
	ZP_MODE_GRID,
	ZP_MODE_BRIEFING,
	ZP_MODE_PLAYING,
	ZP_MODE_DYING,
	ZP_MODE_RESULTS
} zp_mode;

/* What the last refusal of the level arena called off. */
typedef enum zp_refusal
{
	ZP_REFUSED_NONE,
	ZP_REFUSED_LANDING, /* the planet could not be built */
	ZP_REFUSED_FLIGHT   /* the world could not take what a step asked of it */
} zp_refusal;

typedef struct zp_particle
{
	zp_vec2 p, v;
	float life, max_life;
	float size, growth;
	zp_vec3 col0, col1;
	float drag;
	float gravity;
	float z;
	float stretch;
	int32_t type;
	bool collide;
} zp_particle;

typedef struct zp_shard
{
	zp_vec2 p, v;
	zp_vec4 q;
	zp_vec3 axis;
	float spin;
	float life, max_life;
	float size;
	zp_vec3 col;
} zp_shard;

typedef struct zp_bullet
{
	zp_vec2 p, v;
	float life;
	bool player;
	float hue;
} zp_bullet;

typedef struct zp_turret
{
	zp_vec2 pos, normal;
	float base_angle;
	float aim;
	float cooldown;
	bool alive;
	bool tracking; /* has line of sight and is not stunned */
} zp_turret;

typedef struct zp_fuel_cell
{
	zp_vec2 p;
	bool alive;
	float phase;
} zp_fuel_cell;

typedef struct zp_mine
{
	zp_vec2 p, v;
	bool alive;
	float fuse; /* >0 once armed */
	float phase;
	float spin;
} zp_mine;

typedef struct zp_drone
{
	zp_vec2 p, v, home;
	float ang;
	float hp;
	bool alive;
	bool hunting;
	float wander;
	float thrust;
} zp_drone;

typedef struct zp_well
{
	zp_vec2 pos;
	float strength;
	float radius;
	float hp;
	bool alive;
	float flare;
} zp_well;

typedef struct zp_prop
{
	int32_t kind;
	int32_t body;
	int32_t joint_a, joint_b;
	zp_vec2 anchor_a, anchor_b;
	float hp;
	float fuse; /* >= 0 once a nearby blast has lit it */
	bool alive;
	bool signature;
	float flash;
	float half_w, half_h, radius;
} zp_prop;

typedef struct zp_relic
{
	zp_vec2 p;
	bool taken;
	float phase;
} zp_relic;

/* Everything the score rubric needs. Filled in during the run, graded at the exit, and shown line by line so a retry has a
   target. */
typedef struct zp_run_stats
{
	float hull_left;
	float fuel_left;
	bool orb_reached;
	bool orb_extracted;
	bool reactor_killed;
	bool completed;
	bool lost; /* the ship was destroyed, as opposed to flying home empty */
	int32_t relics;
	int32_t objective_score, fuel_score, integrity_score, relic_score;
	int32_t percent;
	int32_t medal;
	uint32_t improved; /* ZP_IMPROVED_*: what the run bettered in the record, its score and its relics apart */
	bool save_failed;  /* the save of this run's attempt failed; false while it is still being saved */
	uint32_t attempt;  /* the run's attempt, by its number in the session; 0 until the run ends */
} zp_run_stats;

/* One attempt for the record, as a run ended: its number in the session, which says whether a save's result is still the
   latest, and what the record keeps of it. */
typedef struct zp_attempt
{
	uint32_t number;
	int32_t planet;
	int32_t percent;
	int32_t relics;
	bool completed;
} zp_attempt;

typedef struct zp_shock
{
	zp_vec2 world;
	float t;
	float strength;
} zp_shock;

typedef struct zp_game
{
	zp_renderer r;
	const zp_keys* keys;
	zp_audio_state audio_state;
	zp_audio_event audio_events[ZP_MAX_AUDIO_EVENTS];
	size_t audio_event_count;

	zp_mode mode;
	float mode_time;
	bool quit;
	bool paused;
	bool show_help;

	zp_level_spec spec;
	zp_field field;
	zp_world world;
	/* The record as the game holds it: the disk's, as last read, with every attempt counted in it. unsaved is the attempts whose
	   save failed, which the disk does not hold; they are counted into every record read after, so a later save keeps them. */
	zp_profile profile;
	zp_profile unsaved;

	zp_terrain terrain;
	zp_figure pedestal_figure, fuel_figure, turret_base, turret_barrel, factory_figure, factory_core, mine_figure,
		drone_figure, well_ring, well_core, relic_figure, tank_figure, crate_figure, boulder_figure, slab_figure;

	/* ship: the body is authoritative; these are the cached copies everything else reads. */
	int32_t ship_body;
	zp_vec2 ship_pos, ship_vel;
	float ship_ang, ship_ang_vel;
	float fuel, dilation;
	float shield; /* the field: pushes the ship off what is solid and takes shots and blasts; comes back for fuel */
	float
		hull; /* what is left of the ship: only what gets past the field takes any, nothing gives it back, and none is death */
	float thrust_vis, retro_vis, gun_cooldown, shield_vis;
	float shield_lock;  /* seconds the emitter is offline after a heavy knock: no field, no push, no recharge */
	float shield_pause; /* seconds a lighter hit holds the recharge back; the field stays up */
	float shield_flash, shield_prox;
	zp_vec2 shield_push; /* toward what the field is pushing off, as long as the push is hard: 0 to 1, smoothed */
	bool thrusting, retro, tractor;
	bool tractor_press; /* pending edge, consumed by the next physics step */
	bool orb_released_while_held;
	bool fire_press;
	bool slow_mo;
	float invuln;
	float time_scale;

	/* orb on its rope */
	int32_t pod_body;
	int32_t rope_links[ZP_ROPE_LINKS];
	size_t rope_link_count;
	int32_t rope_joints[ZP_ROPE_LINKS + 1];
	size_t rope_joint_count;
	zp_vec2 pod_pos;
	bool pod_attached, pod_delivered;
	float pod_spin;
	float tether_tension;

	/* reactor */
	zp_vec2 reactor_pos;
	int32_t reactor_hits;
	bool reactor_dead;
	float turret_stun;
	float meltdown_vis; /* short shockfront after the factory goes, not a clock */

	/* per-planet lists, in the level arena */
	zp_list props;
	zp_list relics;
	zp_list turrets;
	zp_list mines;
	zp_list drones;
	zp_list wells;
	zp_list fuel_cells;

	/* transient pools */
	zp_bullet bullets[ZP_MAX_BULLETS];
	size_t bullet_count;
	zp_particle parts[ZP_MAX_PARTICLES];
	size_t part_count;
	zp_shard shards[ZP_MAX_SHARDS];
	size_t shard_count;

	/* planet select */
	int32_t grid_sel;
	uint8_t thumbs[ZP_PLANET_COUNT][ZP_THUMB_W * ZP_THUMB_H];
	zp_level_spec specs[ZP_PLANET_COUNT];
	zp_run_stats run;
	const char* fail_reason;

	/* camera and screen effects */
	zp_vec2 cam_pos;
	float cam_dist;
	int32_t view_w, view_h;
	float shake;
	zp_vec2 shake_offset;
	float flash;
	zp_vec3 flash_col;
	zp_shock shocks[ZP_SHOCKS];

	float time;
	float
		sim_time; /* the flight's simulated seconds: advances only with physics steps, so a pause or a menu does not move it */
	float msg_time;
	char msg[96]; /* the HUD's message: copied, since a message may be formatted */
	const char* new_threat;
	bool met_mine, met_drone, met_well, met_repulsor;
	float well_boost;
	zp_rng rng;
	/* The shake draws once a step, for whichever frame is drawn next. On rng it would tie turret timing and fuses to the camera. */
	zp_rng shake_rng;
	float accum;

	bool want_fullscreen;
	bool want_screenshot;
	/* The attempts counted in the session, the last of them, and whether it waits for the app to take it and save it. */
	uint32_t attempts;
	zp_attempt attempt;
	bool want_record;

	/* The arenas: the level's, reset at each landing; the scratch the generators and thumbnails use; and the frame's. */
	dd_arena level;
	dd_arena_mark level_mark;
	dd_arena scratch;
	dd_arena frame;
	/* False after a refused landing or flight until the next landing succeeds: the planet's field, terrain, world and lists
	   are empty, and only the title and the star map are drawn. */
	bool level_ready;
	uint32_t refusals;  /* the landings and flights called off because the level arena refused */
	zp_refusal refused; /* what the last of them was */
} zp_game;

/* Lifecycle. zp_game_init builds the figures, loads the profile and generates the planet cards, its arenas drawing on alloc;
   it starts on the title screen. False where an arena refuses; the game is then shut down. */
bool zp_game_init(zp_game* g, const zp_keys* keys, const dd_allocator* alloc);
void zp_game_shutdown(zp_game* g);
/* One fixed step: the keys, the mode, the flight and the sound cues. Nothing in it depends on whether or how often the frame is
   drawn or whether an audio engine is attached. A landing or a flight the level arena cannot hold is called off: the game is
   on the star map, which says so, and refusals counts it. */
void zp_game_step(zp_game* g, float dt);
/* Draws the frame as the last step left it. Changes nothing the next step reads, so a screenshot can draw it again in between.
   False where the frame arena refused and the frame is drawn short. */
bool zp_game_draw(zp_game* g, draw_recorder* rec, ld_rect bounds);
/* The window's size, which frames the camera in the steps that follow. */
void zp_game_set_view(zp_game* g, int32_t width, int32_t height);

void zp_game_set_muted(zp_game* g, bool muted);
/* Copies the cues the simulation produced since the last call into out, up to its capacity, and returns the count. */
size_t zp_game_take_audio_events(zp_game* g, zp_audio_event* out, size_t cap);
bool zp_game_take_fullscreen_request(zp_game* g);
bool zp_game_take_screenshot_request(zp_game* g);
void zp_game_screenshot_saved(zp_game* g, bool saved);
/* The attempt the last run ended with, once: the record in memory already counts it, and the app saves it off the
   loop thread (writer.h). */
bool zp_game_take_record(zp_game* g, zp_attempt* out);
/* What the save of an attempt came to. A save that failed is kept in memory: its attempt stays counted in every record read
   after it. Only the latest attempt's record replaces the one in memory; an older one, overtaken by a later attempt, changes
   nothing but that. record is what the save read from disk, with the attempt counted in it; null where nothing was read. */
void zp_game_record_saved(zp_game* g, const zp_attempt* attempt, bool saved, const zp_profile* record);

/* The state the scripted capture checks its shots against, and the planet index a telemetry reply names. */
zp_mode zp_game_mode(const zp_game* g);
int32_t zp_game_planet(const zp_game* g);
/* The rubric as it stands (the HUD's number) and the objective line. */
int32_t zp_game_live_score(const zp_game* g);
const char* zp_game_objective(const zp_game* g);

/* The text the agent's screen description carries, written into text (NUL-terminated, cut to cap). Returns the length it had. */
size_t zp_game_describe(const zp_game* g, txt_json_writer* json, char* text, size_t cap);
/* Full flight telemetry (ship pose, wall clearance, orb, factory, nearby hazards/pickups) for fly_state/fly_step. Its text is the
   description with the flight appended. */
size_t zp_game_describe_telemetry(const zp_game* g, txt_json_writer* json, char* text, size_t cap);
/* All planets with archetype, unlock status and records, for planet_list. */
size_t zp_game_describe_planets(const zp_game* g, txt_json_writer* json, char* text, size_t cap);
/* Whether leaving a mission in this mode counts its attempt. A lost ship has ended its attempt, so it is counted however the player
   leaves - by Esc, a restart, the star map or a relaunch. A flight still in the air is abandoned and counts nothing; a run in its
   results was counted when it ended. Pure, so the rule is tested on its own. */
bool zp_mission_counts_on_leave(zp_mode mode);
/* Ends the mission the game is in as leaving it does, so the application can close while the ship is still being lost. */
void zp_game_end_mission(zp_game* g);
/* Launches an unlocked planet (0-based) directly into Playing or Briefing, optionally paused. The mission it leaves is ended as
   zp_mission_counts_on_leave says. False for a locked or unknown planet, or where the landing was refused (refusals then counts
   it). */
bool zp_game_launch_planet(zp_game* g, int32_t index, bool briefing, bool pause_after);
/* Leaves the mission for the star map, ending its attempt as zp_mission_counts_on_leave says. */
void zp_game_return_to_grid(zp_game* g);
void zp_game_set_paused(zp_game* g, bool paused);
void zp_game_set_manual(zp_game* g, bool show);
/* Lands on the current planet again, from the briefing, a flight, a loss or the results, ending the attempt it leaves as
   zp_mission_counts_on_leave says. False where the landing was refused. */
bool zp_game_restart_planet(zp_game* g, bool pause_after);

#endif
