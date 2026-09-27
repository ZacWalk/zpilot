/* zpilot - gameplay. The flight model, props, turrets, mines, drones, the rubric and the planet select. Every constant and every
   order of operations is the game's own; the simulation is a pure function of the planet, the keys held at each step and the
   fixed step, so a recorded trace replays bit for bit. */
#include "game.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

/* Flight model. Gravity is gentle and terminal velocity is low on purpose: this is a puzzle now, and the player needs time to
   think. */
static const float kShipRadius = 1.05f; /* matches the lathed hull, fins included */
static const float kPodRadius = 1.55f;
static const float kThrustAcc = 21.0f; /* about 4:1 against gravity */
static const float kRetroAcc = 12.0f;  /* deliberately weaker, so turning still matters */
static const float kAngRate = 3.0f;
static const float kSoftSpeed = 23.0f; /* drag ramps in above this */
static const float kMaxSpeed = 32.0f;
static const float kTetherLen = 10.0f;
static const float kFuelMax = 100.0f;
static const float kBulletSpeed = 52.0f;
static const float kFixedDt = 1.0f / 120.0f;
/* Camera throw at full shake, in world units. Twice this made a big blast throw the view so far the player lost the ship. */
static const float kShakeDistance = 1.6f;

/* The field pushes and the hull gets hurt. The field is a spring round the ship that comes back for fuel, so "how clumsy can I
   afford to be" and "can I get out" are the same question; the hull never comes back, and pays only for what the field could not
   turn away: too fast, too drained or offline. */
static const float kShieldMax = 100.0f;
static const float kShieldRecharge = 22.0f; /* points per second */
static const float kShieldFuelCost = 0.15f; /* fuel burned per shield point */
static const float kPushReach = 7.5f;       /* how far from the hull the field meets a surface */
static const float kPushStiff = 2.0f;
static const float kPushPeak =
	180.0f; /* the hardest push, in units/s2: with kPushReach it stops a dive at about kSoftSpeed, and no faster */
static const float kPushFree =
	8.0f; /* a push this gentle costs nothing: drifting past rock and resting on it, on the heaviest planet */
static const float kPushCost = 1.4f;  /* shield points per unit/s of push beyond that */
static const float kPushFull = 25.0f; /* below this much field the push fades with it */
static const float kBulletShieldCost = 4.0f;
static const float kHullMax = 100.0f;
static const float kBulletHullCost = 6.0f;
static const float kImpactFree = 22.0f; /* contact impulse the landing skids absorb for nothing */
static const float kImpactScale = 0.40f;
static const float kHardHit = 25.0f; /* hull damage that knocks the emitter offline */
static const float kLockout = 2.5f;
/* Every landing starts the game's one random source from this seed, so a planet plays the same whatever was flown before it. */
static const uint32_t kLandingSeed = 99991u;

static zp_vec2 up_from_angle(float a);
static void update_audio(zp_game* g);
static void finish_run(zp_game* g, bool completed);
static void simulate(zp_game* g, float dt);
static void update_particles(zp_game* g, float dt);
static void update_camera(zp_game* g, float dt, float real_dt);

static zp_vec2 up_from_angle(float a)
{
	return zp_from_angle(a + ZP_PI * 0.5f);
}

static zp_prop prop_defaults(void)
{
	zp_prop p;
	memset(&p, 0, sizeof p);
	p.kind = ZP_PROP_CRATE;
	p.body = -1;
	p.joint_a = -1;
	p.joint_b = -1;
	p.hp = 3;
	p.fuse = -1;
	p.alive = true;
	p.half_w = 1;
	p.half_h = 1;
	p.radius = 1;
	return p;
}

static zp_turret turret_defaults(void)
{
	zp_turret t;
	memset(&t, 0, sizeof t);
	t.cooldown = 1.0f;
	t.alive = true;
	return t;
}

static zp_mine mine_defaults(void)
{
	zp_mine m;
	memset(&m, 0, sizeof m);
	m.alive = true;
	return m;
}

static zp_drone drone_defaults(void)
{
	zp_drone d;
	memset(&d, 0, sizeof d);
	d.hp = 2;
	d.alive = true;
	return d;
}

static zp_well well_defaults(void)
{
	zp_well w;
	memset(&w, 0, sizeof w);
	w.radius = 34;
	w.hp = 3;
	w.alive = true;
	return w;
}

static zp_fuel_cell fuel_defaults(void)
{
	zp_fuel_cell c;
	memset(&c, 0, sizeof c);
	c.alive = true;
	return c;
}

/* The lists are reached by index; a record's address holds only until the next push. A refusal sets the level arena's failed
   flag, which start_planet tests once the planet is built. */
static void level_push(zp_game* g, zp_list* l, const void* record, size_t elem)
{
	(void)zp_list_append(l, &g->level, record, elem);
}

static zp_turret* turret_at(zp_game* g, size_t i)
{
	return &((zp_turret*)g->turrets.p)[i];
}

static zp_mine* mine_at(zp_game* g, size_t i)
{
	return &((zp_mine*)g->mines.p)[i];
}

static zp_drone* drone_at(zp_game* g, size_t i)
{
	return &((zp_drone*)g->drones.p)[i];
}

static zp_well* well_at(zp_game* g, size_t i)
{
	return &((zp_well*)g->wells.p)[i];
}

static zp_fuel_cell* fuel_at(zp_game* g, size_t i)
{
	return &((zp_fuel_cell*)g->fuel_cells.p)[i];
}

static zp_relic* relic_at(zp_game* g, size_t i)
{
	return &((zp_relic*)g->relics.p)[i];
}

static void audio_emit(zp_game* g, zp_sfx id, float pitch, float gain, float delay)
{
	if (g->audio_event_count < ZP_MAX_AUDIO_EVENTS)
	{
		zp_audio_event* e = &g->audio_events[g->audio_event_count++];
		e->id = id;
		e->pitch = pitch;
		e->gain = gain;
		e->delay = delay;
	}
}

/* Every planet card shows the real cavern, generated once on the coarse field's 3-unit cells from the same seed the mission
   will use. False where an arena refuses. */
static bool build_thumbnails(zp_game* g)
{
	for (int32_t i = 0; i < ZP_PLANET_COUNT; ++i)
	{
		g->specs[i] = zp_level_spec_for(i);
		const dd_arena_mark mark = dd_arena_save(&g->level);
		const dd_arena_mark scratch = dd_arena_save(&g->scratch);
		zp_field coarse;
		memset(&coarse, 0, sizeof coarse);
		const bool built = zp_field_generate_coarse(&coarse, &g->specs[i], &g->level, &g->scratch);
		if (built)
		{
			zp_field_raster_thumb(&coarse, g->thumbs[i], ZP_THUMB_W, ZP_THUMB_H);
		}
		dd_arena_restore(&g->scratch, scratch);
		dd_arena_restore(&g->level, mark);
		if (!built)
		{
			return false;
		}
	}
	return true;
}

/* The screen's effects belong to the flight that made them: a shockwave, a flash, a shake and its offset are cleared when a planet
   starts and when the star map is reached, so none of them shows in a briefing or on the map. Their decay runs only in play, so
   a value left over would otherwise freeze there. */
static void reset_effects(zp_game* g)
{
	memset(g->shocks, 0, sizeof g->shocks);
	g->shake = 0.0f;
	g->shake_offset = zp_v2(0, 0);
	g->flash = 0.0f;
	g->flash_col = zp_v3(1, 1, 1);
}

bool zp_mission_counts_on_leave(zp_mode mode)
{
	return mode == ZP_MODE_DYING;
}

/* A mission is left by the player's own act or by the level being called off. A lost ship's attempt is counted here, as the wreck
   counts it once its two seconds run out; a flight still in the air is abandoned, and nothing of it is counted. */
static void end_mission(zp_game* g)
{
	if (zp_mission_counts_on_leave(g->mode))
	{
		finish_run(g, false);
	}
}

void zp_game_end_mission(zp_game* g)
{
	end_mission(g);
}

/* Leaves the mission for the star map: its attempt is ended as end_mission says, and the flight's screen effects are cleared. */
static void leave_for_grid(zp_game* g)
{
	end_mission(g);
	g->mode = ZP_MODE_GRID;
	g->mode_time = 0;
	g->paused = false;
	g->show_help = false;
	reset_effects(g);
}

/* The level arena given back whole after a refusal, and everything that pointed into it emptied with it, so nothing reads a
   planet that is not there. The game is on the star map, which says what was called off. */
static void drop_level(zp_game* g, zp_refusal refused)
{
	dd_arena_restore(&g->level, g->level_mark);
	memset(&g->field, 0, sizeof g->field);
	memset(&g->terrain, 0, sizeof g->terrain);
	zp_world_reset(&g->world, &g->level, &g->field, zp_v2(0, 0));
	memset(&g->props, 0, sizeof g->props);
	memset(&g->relics, 0, sizeof g->relics);
	memset(&g->turrets, 0, sizeof g->turrets);
	memset(&g->fuel_cells, 0, sizeof g->fuel_cells);
	memset(&g->mines, 0, sizeof g->mines);
	memset(&g->drones, 0, sizeof g->drones);
	memset(&g->wells, 0, sizeof g->wells);
	g->ship_body = -1;
	g->pod_body = -1;
	g->rope_link_count = 0;
	g->rope_joint_count = 0;
	g->pod_attached = false;
	g->bullet_count = 0;
	g->part_count = 0;
	g->shard_count = 0;
	g->level_ready = false;
	g->paused = false;
	g->show_help = false;
	g->mode = ZP_MODE_GRID;
	g->mode_time = 0;
	reset_effects(g);
	++g->refusals;
	g->refused = refused;
}

/* Lands on planet index, building it in the level arena. False where an arena refuses: the level is dropped. */
static bool start_planet(zp_game* g, int32_t index)
{
	g->spec = zp_level_spec_for(index);
	g->grid_sel = g->spec.index;
	dd_arena_restore(&g->level, g->level_mark);
	g->level_ready = false;
	g->rng = zp_rng_make(kLandingSeed);
	g->sim_time = 0.0f;
	memset(&g->field, 0, sizeof g->field);
	const dd_arena_mark scratch = dd_arena_save(&g->scratch);
	const bool built = zp_field_generate(&g->field, &g->spec, &g->level, &g->scratch) &&
	                   zp_terrain_build(&g->terrain, &g->field, &g->spec, &g->level, &g->scratch);
	dd_arena_restore(&g->scratch, scratch);
	if (!built)
	{
		drop_level(g, ZP_REFUSED_LANDING);
		return false;
	}

	zp_world_reset(&g->world, &g->level, &g->field, zp_v2(0, -g->spec.gravity));
	g->rope_link_count = 0;
	g->rope_joint_count = 0;

	{
		zp_body b = zp_body_make();
		b.pos = g->field.start_pos;
		b.shape = zp_make_circle(kShipRadius);
		b.restitution = 0.32f;
		b.friction = 0.30f;
		b.lin_damp = 0.05f;
		/* Density chosen to keep the mass near 6 after the radius change, so every impact threshold below stays calibrated. */
		b.flags = ZP_BF_FIXED_ROT | ZP_BF_NO_SLEEP;
		g->ship_body = zp_world_add_body(&g->world, b, 1.75f);
	}
	{
		zp_body o = zp_body_make();
		o.pos = g->field.orb_pos;
		o.shape = zp_make_circle(kPodRadius);
		o.restitution = 0.24f;
		o.friction = 0.65f;
		o.lin_damp = 0.10f;
		g->pod_body = zp_world_add_body(&g->world, o, 0.55f);
	}

	/* Props. The generator decided what and where; this decides how it is held together and therefore how it comes apart. */
	memset(&g->props, 0, sizeof g->props);
	for (size_t i = 0; i < g->field.props.len; ++i)
	{
		const zp_prop_spec* ps = &((const zp_prop_spec*)g->field.props.p)[i];
		zp_prop p = prop_defaults();
		p.kind = ps->kind;
		p.signature = ps->signature;
		p.half_w = ps->half_w;
		p.half_h = ps->half_h;
		p.radius = ps->radius;

		zp_body pb = zp_body_make();
		pb.pos = ps->pos;
		pb.ang = ps->ang;
		switch (ps->kind)
		{
		case ZP_PROP_TANK:
			pb.shape = zp_make_circle(ps->radius);
			pb.restitution = 0.10f;
			pb.friction = 0.55f;
			p.hp = 1.0f;
			break;
		case ZP_PROP_BOULDER:
			pb.shape = zp_make_circle(ps->radius);
			pb.restitution = 0.04f;
			pb.friction = 0.85f;
			p.hp = 16.0f;
			break;
		case ZP_PROP_PLATFORM:
			pb.shape = zp_make_box(ps->half_w, ps->half_h);
			pb.restitution = 0.05f;
			pb.friction = 0.75f;
			p.hp = 30.0f;
			break;
		default:
			pb.shape = zp_make_box(ps->half_w, ps->half_h);
			pb.restitution = 0.08f;
			pb.friction = 0.70f;
			p.hp = 5.0f;
			break;
		}
		p.body = zp_world_add_body(&g->world, pb, ps->density);

		if (ps->anchor == ZP_ANCHOR_PIN)
		{
			p.anchor_a = ps->anchor_point;
			p.joint_a = zp_world_add_pin(&g->world, p.body, ps->anchor_point, ps->break_impulse);
		}
		else if (ps->anchor == ZP_ANCHOR_SHELF)
		{
			/* Hinge at the wall, prop at the far end. The prop is the weak link, so the shelf survives a knock but not a charge
			   underneath it. */
			p.anchor_a = ps->anchor_point;
			p.joint_a = zp_world_add_pin(&g->world, p.body, ps->anchor_point, ps->break_impulse * 2.5f);
			const float outward = ps->anchor_point.x < ps->pos.x ? 1.0f : -1.0f;
			const zp_vec2 local_b = zp_v2(ps->half_w * 0.85f * outward, 0);
			p.anchor_b = ps->anchor_point2;
			p.joint_b = zp_world_add_distance(&g->world, p.body, -1, local_b, ps->anchor_point2,
			                                  zp_length2(zp_sub2(zp_add2(ps->pos, local_b), ps->anchor_point2)), false,
			                                  ps->break_impulse);
		}
		else if (ps->anchor == ZP_ANCHOR_STRUTS)
		{
			/* Two breakable legs. Shooting one is enough to tip a drum over. */
			const zp_vec2 la = zp_v2(-ps->half_w * 0.7f, -ps->half_h * 0.7f);
			const zp_vec2 lb = zp_v2(ps->half_w * 0.7f, -ps->half_h * 0.7f);
			p.anchor_a = zp_add2(ps->anchor_point, zp_v2(-ps->half_w, 0));
			p.anchor_b = zp_add2(ps->anchor_point, zp_v2(ps->half_w, 0));
			p.joint_a = zp_world_add_distance(&g->world, p.body, -1, la, p.anchor_a,
			                                  zp_length2(zp_sub2(zp_add2(ps->pos, la), p.anchor_a)), false,
			                                  ps->break_impulse);
			p.joint_b = zp_world_add_distance(&g->world, p.body, -1, lb, p.anchor_b,
			                                  zp_length2(zp_sub2(zp_add2(ps->pos, lb), p.anchor_b)), false,
			                                  ps->break_impulse);
		}
		level_push(g, &g->props, &p, sizeof p);
	}

	memset(&g->relics, 0, sizeof g->relics);
	for (size_t i = 0; i < g->field.relic_pos.len; ++i)
	{
		zp_relic r;
		memset(&r, 0, sizeof r);
		r.p = ((const zp_vec2*)g->field.relic_pos.p)[i];
		r.taken = false;
		r.phase = zp_rng_f01(&g->rng) * ZP_TAU;
		level_push(g, &g->relics, &r, sizeof r);
	}

	memset(&g->turrets, 0, sizeof g->turrets);
	for (size_t i = 0; i < g->field.turrets.len; ++i)
	{
		const zp_turret_site t = ((const zp_turret_site*)g->field.turrets.p)[i];
		zp_turret tu = turret_defaults();
		tu.pos = t.pos;
		tu.normal = t.normal;
		tu.base_angle = atan2f(t.normal.y, t.normal.x);
		tu.aim = tu.base_angle;
		tu.cooldown = zp_rng_range(&g->rng, 0.9f, 2.8f);
		level_push(g, &g->turrets, &tu, sizeof tu);
	}

	memset(&g->fuel_cells, 0, sizeof g->fuel_cells);
	for (size_t i = 0; i < g->field.fuel_pos.len; ++i)
	{
		zp_fuel_cell c = fuel_defaults();
		c.p = ((const zp_vec2*)g->field.fuel_pos.p)[i];
		c.phase = zp_rng_f01(&g->rng) * ZP_TAU;
		level_push(g, &g->fuel_cells, &c, sizeof c);
	}

	memset(&g->mines, 0, sizeof g->mines);
	for (size_t i = 0; i < g->field.mine_pos.len; ++i)
	{
		zp_mine m = mine_defaults();
		m.p = ((const zp_vec2*)g->field.mine_pos.p)[i];
		const zp_vec2 dir = zp_rng_unit_vec(&g->rng);
		m.v = zp_mul2(dir, zp_rng_range(&g->rng, 0.4f, 2.0f));
		m.phase = zp_rng_f01(&g->rng) * ZP_TAU;
		m.spin = zp_rng_range(&g->rng, -0.9f, 0.9f);
		level_push(g, &g->mines, &m, sizeof m);
	}

	memset(&g->drones, 0, sizeof g->drones);
	for (size_t i = 0; i < g->field.drone_pos.len; ++i)
	{
		const zp_vec2 p = ((const zp_vec2*)g->field.drone_pos.p)[i];
		zp_drone d = drone_defaults();
		d.p = p;
		d.home = p;
		d.ang = zp_rng_f01(&g->rng) * ZP_TAU;
		d.wander = zp_rng_f01(&g->rng) * ZP_TAU;
		d.hp = 1.5f + 2.5f * g->spec.drone_strength;
		level_push(g, &g->drones, &d, sizeof d);
	}

	memset(&g->wells, 0, sizeof g->wells);
	for (size_t i = 0; i < g->field.wells.len; ++i)
	{
		const zp_well_site w = ((const zp_well_site*)g->field.wells.p)[i];
		zp_well ww = well_defaults();
		ww.pos = w.pos;
		ww.strength = w.strength;
		ww.radius = w.radius;
		ww.hp = w.strength > 0 ? 3.0f : 4.0f;
		level_push(g, &g->wells, &ww, sizeof ww);
	}
	/* Every refusal above, a body, a joint or a record, left the flag set: a planet missing any part of itself is not flown. */
	if (g->level.failed)
	{
		drop_level(g, ZP_REFUSED_LANDING);
		return false;
	}
	g->well_boost = 1.0f;

	/* One new thing at a time, named on the briefing card. Anything the player has already met stays silent. */
	g->new_threat = NULL;
	if (!g->met_mine && g->mines.len > 0)
	{
		g->new_threat = "NEW - DRIFT MINES: THEY ARM WHEN YOU CLOSE, AND THEY CHAIN";
		g->met_mine = true;
	}
	else if (!g->met_drone && g->drones.len > 0)
	{
		g->new_threat = "NEW - HUNTER DRONES: THEY RAM. SHOOT THEM FIRST";
		g->met_drone = true;
	}
	else if (!g->met_well)
	{
		for (size_t i = 0; i < g->wells.len; ++i)
		{
			if (well_at(g, i)->strength > 0)
			{
				g->new_threat = "NEW - SINGULARITY: IT PULLS EVERYTHING, EVEN YOUR SHOTS";
				g->met_well = true;
				break;
			}
		}
	}
	if (!g->new_threat && !g->met_repulsor)
	{
		for (size_t i = 0; i < g->wells.len; ++i)
		{
			if (well_at(g, i)->strength < 0)
			{
				g->new_threat = "NEW - REPULSOR: RIDE IT FOR SPEED, OR IT SPITS YOU AT THE ROCK";
				g->met_repulsor = true;
				break;
			}
		}
	}

	g->reactor_pos = g->field.reactor_pos;
	g->reactor_hits = 0;
	g->reactor_dead = false;
	g->meltdown_vis = 0;
	g->turret_stun = 0;

	g->pod_attached = false;
	g->pod_delivered = false;
	g->pod_pos = g->field.orb_pos;
	g->tether_tension = 0;

	g->ship_pos = g->field.start_pos;
	g->ship_vel = zp_v2(0, 0);
	g->ship_ang = 0;
	g->ship_ang_vel = 0;
	g->fuel = kFuelMax;
	g->shield = kShieldMax;
	g->hull = kHullMax;
	g->shield_lock = 0;
	g->shield_pause = 0;
	g->shield_flash = 0;
	g->shield_prox = 0;
	g->shield_push = zp_v2(0, 0);
	g->dilation = 100;
	g->invuln = 1.6f;
	g->gun_cooldown = 0;
	g->fire_press = false;
	g->tractor_press = false;
	g->orb_released_while_held = false;
	g->thrusting = g->retro = g->tractor = false;
	g->slow_mo = false;
	g->msg_time = 0;
	g->thrust_vis = g->retro_vis = g->shield_vis = 0;
	g->pod_spin = 0;
	reset_effects(g);
	g->accum = 0;

	memset(&g->run, 0, sizeof g->run);
	g->fail_reason = "";

	g->bullet_count = 0;
	g->part_count = 0;
	g->shard_count = 0;

	g->cam_pos = g->ship_pos;
	g->mode_time = 0;
	g->mode = ZP_MODE_BRIEFING;
	g->level_ready = true;
	return true;
}

static void message(zp_game* g, const char* text, float seconds)
{
	snprintf(g->msg, sizeof g->msg, "%s", text);
	g->msg_time = seconds;
}

bool zp_game_init(zp_game* g, const zp_keys* keys, const dd_allocator* alloc)
{
	if (!keys || !alloc)
	{
		return false;
	}
	g->keys = keys;
	g->audio_event_count = 0;
	memset(&g->unsaved, 0, sizeof g->unsaved);

	/* The members the game starts from; everything not set here is zero. */
	g->mode = ZP_MODE_TITLE;
	g->ship_body = -1;
	g->pod_body = -1;
	g->fuel = 100;
	g->shield = kShieldMax;
	g->hull = kHullMax;
	g->dilation = 100;
	g->time_scale = 1.0f;
	g->cam_dist = 80.0f;
	g->view_w = 1600;
	g->view_h = 900;
	g->flash_col = zp_v3(1, 1, 1);
	g->well_boost = 1.0f;
	g->rng = zp_rng_make(kLandingSeed);
	g->shake_rng = zp_rng_make(4241);
	g->fail_reason = "";
	g->new_threat = NULL;
	g->audio_state.music_seed = 1;

	g->pedestal_figure = zp_build_pedestal();
	g->fuel_figure = zp_build_fuel_cell();
	g->turret_base = zp_build_turret_base();
	g->turret_barrel = zp_build_turret_barrel();
	g->factory_figure = zp_build_factory();
	g->factory_core = zp_build_factory_core();
	g->mine_figure = zp_build_mine();
	g->drone_figure = zp_build_drone();
	g->well_ring = zp_build_well_ring();
	g->well_core = zp_build_well_core();
	g->relic_figure = zp_build_relic();
	g->tank_figure = zp_build_tank();
	g->crate_figure = zp_build_crate();
	g->boulder_figure = zp_build_boulder();
	g->slab_figure = zp_build_slab();

	dd_arena_init_growable(&g->level, alloc, (size_t)16 << 20);
	dd_arena_init_growable(&g->scratch, alloc, (size_t)16 << 20);
	dd_arena_init_growable(&g->frame, alloc, (size_t)4 << 20);
	g->level_mark = dd_arena_save(&g->level);
	if (!dd_arena_reserve(&g->scratch, 1) || !dd_arena_reserve(&g->frame, 1))
	{
		zp_game_shutdown(g);
		return false;
	}

	zp_profile_load(&g->profile);
	if (!build_thumbnails(g) || !start_planet(g, 0))
	{
		zp_game_shutdown(g);
		return false;
	}
	g->mode = ZP_MODE_TITLE;
	g->mode_time = 0;
	update_audio(g);
	return true;
}

void zp_game_shutdown(zp_game* g)
{
	dd_arena_free(&g->frame);
	dd_arena_free(&g->scratch);
	dd_arena_free(&g->level);
}

void zp_game_set_muted(zp_game* g, bool muted)
{
	g->audio_state.muted = muted;
}

size_t zp_game_take_audio_events(zp_game* g, zp_audio_event* out, size_t cap)
{
	const size_t n = g->audio_event_count < cap ? g->audio_event_count : cap;
	for (size_t i = 0; i < n; ++i)
	{
		out[i] = g->audio_events[i];
	}
	g->audio_event_count = 0;
	return n;
}

bool zp_game_take_fullscreen_request(zp_game* g)
{
	const bool wanted = g->want_fullscreen;
	g->want_fullscreen = false;
	return wanted;
}

bool zp_game_take_screenshot_request(zp_game* g)
{
	const bool wanted = g->want_screenshot;
	g->want_screenshot = false;
	return wanted;
}

void zp_game_screenshot_saved(zp_game* g, bool saved)
{
	message(g, saved ? "SCREENSHOT SAVED" : "SCREENSHOT FAILED", 1.5f);
}

bool zp_game_take_record(zp_game* g, zp_attempt* out)
{
	const bool wanted = g->want_record;
	g->want_record = false;
	if (wanted)
	{
		*out = g->attempt;
	}
	return wanted;
}

void zp_game_record_saved(zp_game* g, const zp_attempt* attempt, bool saved, const zp_profile* record)
{
	/* Only the game's last attempt replaces the record in memory. The record a save read holds the saves that reached the disk and
	   this attempt, so the earlier attempts whose saves failed are counted into it again; this attempt is in it already. */
	if (attempt->number == g->attempts)
	{
		if (record != NULL)
		{
			g->profile = *record;
			zp_profile_absorb(&g->profile, &g->unsaved);
		}
		if (g->run.attempt == attempt->number)
		{
			g->run.save_failed = !saved;
		}
	}
	if (!saved)
	{
		(void)zp_profile_apply(&g->unsaved, attempt->planet, attempt->percent, attempt->relics, attempt->completed);
	}
}

void zp_game_set_view(zp_game* g, int32_t width, int32_t height)
{
	g->view_w = width > 1 ? width : 1;
	g->view_h = height > 1 ? height : 1;
}

zp_mode zp_game_mode(const zp_game* g)
{
	return g->mode;
}

int32_t zp_game_planet(const zp_game* g)
{
	return g->spec.index;
}

static const char* objective(const zp_game* g)
{
	if (g->pod_attached)
	{
		return "HAUL THE ORB TO THE EXIT";
	}
	if (!g->run.orb_reached)
	{
		return "TRACTOR THE ORB";
	}
	if (g->spec.reactor_hits > 0 && !g->reactor_dead)
	{
		return "BREAK THE FACTORY";
	}
	/* Let go of: leaving without it abandons the mission. */
	return "TRACTOR THE ORB";
}

/* ---- The agent's descriptions. The JSON is the game's own; the text is the same sentence the screen would speak. ---- */

static void jtext(txt_json_writer* w, const char* key, const char* value)
{
	txt_json_writer_member_text(w, dd_string_cstr(key), dd_string_cstr(value));
}

static void jint(txt_json_writer* w, const char* key, int64_t value)
{
	txt_json_writer_member_integer(w, dd_string_cstr(key), value);
}

static void jnum(txt_json_writer* w, const char* key, double value)
{
	txt_json_writer_member_number(w, dd_string_cstr(key), value);
}

static void jbool(txt_json_writer* w, const char* key, bool value)
{
	txt_json_writer_member_boolean(w, dd_string_cstr(key), value);
}

static void jkey(txt_json_writer* w, const char* key)
{
	txt_json_writer_key(w, dd_string_cstr(key));
}

/* Where formatted text is appended to a bounded buffer, and the room left there. text_grew takes snprintf's count, so the
   length is the one the whole text would have had and the caller can keep appending; what does not fit is dropped and the
   buffer stays NUL-terminated. */
static char* text_at(char* text, size_t cap, size_t len)
{
	return len < cap ? text + len : NULL;
}

static size_t text_room(size_t cap, size_t len)
{
	return len < cap ? cap - len : 0;
}

static size_t text_grew(size_t len, int n)
{
	return n > 0 ? len + (size_t)n : len;
}

static double round1(double v)
{
	return round(v * 10.0) / 10.0;
}

static int32_t live_score(const zp_game* g);

size_t zp_game_describe(const zp_game* g, txt_json_writer* json, char* text, size_t cap)
{
	static const char* const kScreens[] = {"title", "star map", "briefing", "flying", "ship lost", "results"};
	const char* screen = kScreens[(int)g->mode];
	jtext(json, "screen", screen);
	jbool(json, "muted", g->audio_state.muted);
	if (g->mode == ZP_MODE_TITLE)
	{
		return text_grew(0, snprintf(text_at(text, cap, 0), text_room(cap, 0), "%s",
		                             g->audio_state.muted ? "title (muted)" : "title"));
	}

	const int32_t planet = g->mode == ZP_MODE_GRID ? g->grid_sel : g->spec.index;
	const zp_level_spec* spec = g->mode == ZP_MODE_GRID ? &g->specs[g->grid_sel] : &g->spec;
	jint(json, "planet", planet + 1);
	jtext(json, "planet_name", spec->name);
	size_t len = text_grew(0, snprintf(text_at(text, cap, 0), text_room(cap, 0), "%s - planet %02d %s (%s)", screen,
	                                   planet + 1, spec->name, spec->archetype_name));
	if (g->mode == ZP_MODE_GRID)
	{
		const bool open = zp_profile_unlocked(&g->profile, planet);
		const zp_planet_record* record = zp_profile_at_c(&g->profile, planet);
		jbool(json, "unlocked", open);
		jint(json, "attempts", record->attempts);
		jint(json, "best", record->best_score);
		if (!open)
		{
			len = text_grew(len, snprintf(text_at(text, cap, len), text_room(cap, len), ", locked"));
		}
		else if (record->attempted)
		{
			len = text_grew(len, snprintf(text_at(text, cap, len), text_room(cap, len),
			                              ", best %d%%, attempts %" PRIu32, (int)record->best_score, record->attempts));
		}
		else
		{
			len = text_grew(len, snprintf(text_at(text, cap, len), text_room(cap, len), ", unflown"));
		}
		if (!g->level_ready && g->refused != ZP_REFUSED_NONE)
		{
			const char* called_off = g->refused == ZP_REFUSED_FLIGHT ? "flight" : "landing";
			jtext(json, "called_off", called_off);
			len = text_grew(len, snprintf(text_at(text, cap, len), text_room(cap, len),
			                              " (out of memory: the %s was called off)", called_off));
		}
	}
	else if (g->mode == ZP_MODE_RESULTS)
	{
		const char* outcome = g->run.completed ? "orbit achieved" : g->run.lost ? "ship lost" : "abandoned";
		jint(json, "score", g->run.percent);
		jbool(json, "completed", g->run.completed);
		jbool(json, "save_failed", g->run.save_failed);
		len = text_grew(len, snprintf(text_at(text, cap, len), text_room(cap, len), ": %s, score %d%%", outcome,
		                              g->run.percent));
		if (g->run.save_failed)
		{
			len = text_grew(len, snprintf(text_at(text, cap, len), text_room(cap, len), " (pilot record not saved)"));
		}
	}
	else
	{
		const int32_t score = live_score(g);
		jint(json, "score", score);
		jint(json, "fuel", (int)g->fuel);
		jint(json, "field", (int)g->shield);
		jint(json, "hull", (int)ceilf(g->hull));
		jbool(json, "paused", g->paused);
		jbool(json, "manual", g->show_help);
		len = text_grew(len, snprintf(text_at(text, cap, len), text_room(cap, len),
		                              ": score %d%%, fuel %d%%, field %d%%, hull %d%%", score, (int)g->fuel,
		                              (int)g->shield, (int)ceilf(g->hull)));
		if (g->mode == ZP_MODE_PLAYING)
		{
			jtext(json, "objective", objective(g));
			len = text_grew(len,
			                snprintf(text_at(text, cap, len), text_room(cap, len), ", objective %s", objective(g)));
		}
		if (g->paused)
		{
			len = text_grew(len, snprintf(text_at(text, cap, len), text_room(cap, len), " (paused)"));
		}
		if (g->show_help)
		{
			len = text_grew(len, snprintf(text_at(text, cap, len), text_room(cap, len), " (manual open)"));
		}
	}
	if (g->audio_state.muted)
	{
		len = text_grew(len, snprintf(text_at(text, cap, len), text_room(cap, len), " (muted)"));
	}
	return len;
}

size_t zp_game_describe_planets(const zp_game* g, txt_json_writer* json, char* text, size_t cap)
{
	jint(json, "count", ZP_PLANET_COUNT);
	jint(json, "selected", g->grid_sel + 1);
	jkey(json, "planets");
	txt_json_writer_array(json);
	int32_t unlocked_count = 0;
	for (int32_t i = 0; i < ZP_PLANET_COUNT; ++i)
	{
		const zp_level_spec* s = &g->specs[i];
		const bool open = zp_profile_unlocked(&g->profile, i);
		if (open)
		{
			++unlocked_count;
		}
		const zp_planet_record* rec = zp_profile_at_c(&g->profile, i);
		txt_json_writer_object(json);
		jint(json, "planet", i + 1);
		jtext(json, "name", s->name);
		jtext(json, "archetype", s->archetype_name);
		jnum(json, "gravity", round((double)s->gravity * 10.0) / 10.0);
		jbool(json, "unlocked", open);
		jbool(json, "attempted", rec->attempted);
		jint(json, "attempts", rec->attempts);
		jint(json, "best", rec->best_score);
		txt_json_writer_end_object(json);
	}
	txt_json_writer_end_array(json);
	jint(json, "unlocked", unlocked_count);
	return text_grew(0, snprintf(text_at(text, cap, 0), text_room(cap, 0), "%d planets (%d unlocked, selected %02d)",
	                             ZP_PLANET_COUNT, unlocked_count, g->grid_sel + 1));
}

/* A point of interest near the ship, sorted by distance. The sort is stable, so equal distances keep the order the lists hold them. */
typedef struct zp_poi
{
	const char* kind;
	zp_vec2 pos;
	double dist;
} zp_poi;

enum
{
	ZP_POI_CAP = 512
};

static double telemetry_distance(zp_vec2 a, zp_vec2 b)
{
	return hypot((double)(a.x - b.x), (double)(a.y - b.y));
}

size_t zp_game_describe_telemetry(const zp_game* g, txt_json_writer* json, char* text, size_t cap)
{
	const size_t described = zp_game_describe(g, json, text, cap);
	if (g->mode != ZP_MODE_BRIEFING && g->mode != ZP_MODE_PLAYING && g->mode != ZP_MODE_DYING)
	{
		return described;
	}

	size_t len = described;
	const double angle_deg = fmod((double)g->ship_ang * 180.0 / 3.14159265358979323846 + 360.0, 360.0);
	const double speed = hypot((double)g->ship_vel.x, (double)g->ship_vel.y);
	/* Field sample is negative in open air, positive inside rock; negate so positive means wall clearance. */
	const double clearance = -(double)zp_field_sample(&g->field, g->ship_pos);

	jkey(json, "ship");
	txt_json_writer_object(json);
	jnum(json, "x", round1((double)g->ship_pos.x));
	jnum(json, "y", round1((double)g->ship_pos.y));
	jnum(json, "vx", round1((double)g->ship_vel.x));
	jnum(json, "vy", round1((double)g->ship_vel.y));
	jnum(json, "speed", round1(speed));
	jnum(json, "angle_deg", round1(angle_deg));
	jnum(json, "wall_clearance", round1(clearance));
	jnum(json, "dilation", round1((double)g->dilation));
	jbool(json, "tractor", g->tractor);
	txt_json_writer_end_object(json);

	jkey(json, "orb");
	txt_json_writer_object(json);
	jnum(json, "x", round1((double)g->pod_pos.x));
	jnum(json, "y", round1((double)g->pod_pos.y));
	jbool(json, "attached", g->pod_attached);
	jbool(json, "delivered", g->pod_delivered);
	txt_json_writer_end_object(json);

	jkey(json, "factory");
	txt_json_writer_object(json);
	jnum(json, "x", round1((double)g->reactor_pos.x));
	jnum(json, "y", round1((double)g->reactor_pos.y));
	jbool(json, "destroyed", g->reactor_dead);
	jint(json, "hits", g->reactor_hits);
	jint(json, "hits_needed", g->spec.reactor_hits);
	txt_json_writer_end_object(json);
	jnum(json, "escape_y", round1((double)g->field.escape_y));

	int32_t turrets_alive = 0, mines_alive = 0, drones_alive = 0, fuels_alive = 0, relics_left = 0;
	zp_poi nearby[ZP_POI_CAP];
	size_t nearby_count = 0;
	for (size_t i = 0; i < g->turrets.len; ++i)
	{
		const zp_turret* t = &((const zp_turret*)g->turrets.p)[i];
		if (!t->alive)
		{
			continue;
		}
		++turrets_alive;
		const double d = telemetry_distance(t->pos, g->ship_pos);
		if (d <= 80.0 && nearby_count < ZP_POI_CAP)
		{
			nearby[nearby_count++] = (zp_poi){"turret", t->pos, d};
		}
	}
	for (size_t i = 0; i < g->mines.len; ++i)
	{
		const zp_mine* m = &((const zp_mine*)g->mines.p)[i];
		if (!m->alive)
		{
			continue;
		}
		++mines_alive;
		const double d = telemetry_distance(m->p, g->ship_pos);
		if (d <= 80.0 && nearby_count < ZP_POI_CAP)
		{
			nearby[nearby_count++] = (zp_poi){"mine", m->p, d};
		}
	}
	for (size_t i = 0; i < g->drones.len; ++i)
	{
		const zp_drone* dr = &((const zp_drone*)g->drones.p)[i];
		if (!dr->alive)
		{
			continue;
		}
		++drones_alive;
		const double d = telemetry_distance(dr->p, g->ship_pos);
		if (d <= 80.0 && nearby_count < ZP_POI_CAP)
		{
			nearby[nearby_count++] = (zp_poi){"drone", dr->p, d};
		}
	}
	for (size_t i = 0; i < g->fuel_cells.len; ++i)
	{
		const zp_fuel_cell* fc = &((const zp_fuel_cell*)g->fuel_cells.p)[i];
		if (!fc->alive)
		{
			continue;
		}
		++fuels_alive;
		const double d = telemetry_distance(fc->p, g->ship_pos);
		if (d <= 80.0 && nearby_count < ZP_POI_CAP)
		{
			nearby[nearby_count++] = (zp_poi){"fuel", fc->p, d};
		}
	}
	for (size_t i = 0; i < g->relics.len; ++i)
	{
		const zp_relic* rl = &((const zp_relic*)g->relics.p)[i];
		if (rl->taken)
		{
			continue;
		}
		++relics_left;
		const double d = telemetry_distance(rl->p, g->ship_pos);
		if (d <= 80.0 && nearby_count < ZP_POI_CAP)
		{
			nearby[nearby_count++] = (zp_poi){"relic", rl->p, d};
		}
	}

	for (size_t i = 1; i < nearby_count; ++i)
	{
		const zp_poi item = nearby[i];
		size_t j = i;
		while (j > 0 && item.dist < nearby[j - 1].dist)
		{
			nearby[j] = nearby[j - 1];
			--j;
		}
		nearby[j] = item;
	}

	jkey(json, "counts");
	txt_json_writer_object(json);
	jint(json, "turrets", turrets_alive);
	jint(json, "mines", mines_alive);
	jint(json, "drones", drones_alive);
	jint(json, "fuel_cells", fuels_alive);
	jint(json, "relics", relics_left);
	txt_json_writer_end_object(json);

	jkey(json, "nearby");
	txt_json_writer_array(json);
	for (size_t i = 0; i < nearby_count && i < 12; ++i)
	{
		const zp_poi* p = &nearby[i];
		txt_json_writer_object(json);
		jtext(json, "kind", p->kind);
		jnum(json, "x", round1((double)p->pos.x));
		jnum(json, "y", round1((double)p->pos.y));
		jnum(json, "dx", round1((double)(p->pos.x - g->ship_pos.x)));
		jnum(json, "dy", round1((double)(p->pos.y - g->ship_pos.y)));
		jnum(json, "distance", round1(p->dist));
		txt_json_writer_end_object(json);
	}
	txt_json_writer_end_array(json);

	len = text_grew(len, snprintf(text_at(text, cap, len), text_room(cap, len),
	                              " [ship (%.1f,%.1f) v=(%.1f,%.1f) ang %.0f deg, clearance %.1f]",
	                              (double)g->ship_pos.x, (double)g->ship_pos.y, (double)g->ship_vel.x,
	                              (double)g->ship_vel.y, angle_deg, clearance));
	return len;
}

bool zp_game_launch_planet(zp_game* g, int32_t index, bool briefing, bool pause_after)
{
	if (index < 0 || index >= ZP_PLANET_COUNT || !zp_profile_unlocked(&g->profile, index))
	{
		return false;
	}
	end_mission(g);
	if (!start_planet(g, index))
	{
		return false;
	}
	g->mode = briefing ? ZP_MODE_BRIEFING : ZP_MODE_PLAYING;
	g->mode_time = 0;
	g->show_help = false;
	g->paused = pause_after;
	return true;
}

void zp_game_return_to_grid(zp_game* g)
{
	leave_for_grid(g);
}

void zp_game_set_paused(zp_game* g, bool paused)
{
	if (g->mode == ZP_MODE_PLAYING || g->mode == ZP_MODE_BRIEFING)
	{
		g->paused = paused;
	}
}

void zp_game_set_manual(zp_game* g, bool show)
{
	const bool in_mission = g->mode == ZP_MODE_BRIEFING || g->mode == ZP_MODE_PLAYING || g->mode == ZP_MODE_DYING;
	g->show_help = in_mission && show;
}

bool zp_game_restart_planet(zp_game* g, bool pause_after)
{
	if (g->mode == ZP_MODE_BRIEFING || g->mode == ZP_MODE_PLAYING || g->mode == ZP_MODE_DYING ||
	    g->mode == ZP_MODE_RESULTS)
	{
		end_mission(g);
		if (!start_planet(g, g->spec.index))
		{
			return false;
		}
		g->mode = ZP_MODE_PLAYING;
		g->mode_time = 0;
		g->show_help = false;
		g->paused = pause_after;
	}
	return true;
}

/* ---- The frame: keys, the mode machine, the fixed step, and the grid. ---- */

static float aspect(const zp_game* g)
{
	return (float)g->view_w / (float)zp_maxi(1, g->view_h);
}

static void update_grid(zp_game* g)
{
	const int32_t c = g->grid_sel % ZP_PLANET_COLS, r = g->grid_sel / ZP_PLANET_COLS;
	int32_t nc = c, nr = r;
	if (zp_input_pressed(g->keys, ZP_KEY_LEFT))
	{
		nc = (c + ZP_PLANET_COLS - 1) % ZP_PLANET_COLS;
	}
	if (zp_input_pressed(g->keys, ZP_KEY_RIGHT))
	{
		nc = (c + 1) % ZP_PLANET_COLS;
	}
	if (zp_input_pressed(g->keys, ZP_KEY_UP))
	{
		nr = zp_maxi(0, r - 1);
	}
	if (zp_input_pressed(g->keys, ZP_KEY_DOWN))
	{
		nr = zp_mini(ZP_PLANET_ROWS - 1, r + 1);
	}
	if (nc != c || nr != r)
	{
		g->grid_sel = nr * ZP_PLANET_COLS + nc;
		audio_emit(g, ZP_SFX_UI, 1.0f + (float)(r - nr) * 0.08f, 0.45f, 0.0f);
	}
	if (zp_input_pressed(g->keys, ZP_KEY_START) || zp_input_pressed(g->keys, ZP_KEY_FIRE))
	{
		if (zp_profile_unlocked(&g->profile, g->grid_sel))
		{
			audio_emit(g, ZP_SFX_LAUNCH, 1.0f, 1.0f, 0.0f);
			/* Refused, the game stays on the star map, which says so. */
			(void)start_planet(g, g->grid_sel);
		}
		else
		{
			audio_emit(g, ZP_SFX_HULL_HIT, 0.7f, 0.5f, 0.0f);
		}
	}
}

/* The score rubric, in one place so the live HUD number and the results screen can never drift apart. */
static void rubric(bool orb_reached, bool orb_out, bool reactor_killed, bool has_reactor, float fuel, float hull,
                   int32_t relics, int32_t* obj, int32_t* fuel_s, int32_t* integ, int32_t* rel_s)
{
	int32_t o = 0;
	if (orb_reached)
	{
		o += 15;
	}
	/* With no factory to break, the orb carries the whole objective weight. */
	if (orb_out)
	{
		o += has_reactor ? 20 : 35;
	}
	if (has_reactor && reactor_killed)
	{
		o += 15;
	}
	*obj = o;
	*fuel_s = (int32_t)(20.0f * zp_saturatef(fuel / kFuelMax) + 0.5f);
	*integ = (int32_t)(20.0f * zp_saturatef(hull / kHullMax) + 0.5f);
	*rel_s = (int32_t)(10.0f * ((float)relics / 3.0f) + 0.5f);
}

/* The orb scores as out only once it has left the planet, as grade() counts it, so a tethered orb lost in a crash is
   not credited. */
static int32_t live_score(const zp_game* g)
{
	int32_t o, fu, in, re;
	rubric(g->run.orb_reached, g->run.orb_extracted, g->run.reactor_killed, g->spec.reactor_hits > 0, g->fuel, g->hull,
	       g->run.relics, &o, &fu, &in, &re);
	return zp_mini(100, o + fu + in + re);
}

/* Efficiency and integrity only count on a run that got out, so a crash can never earn a medal - but the objectives you did reach
   still show. */
static void grade(zp_game* g)
{
	g->run.fuel_left = g->fuel;
	g->run.hull_left = g->hull;
	rubric(g->run.orb_reached, g->run.orb_extracted, g->run.reactor_killed, g->spec.reactor_hits > 0, g->fuel, g->hull,
	       g->run.relics, &g->run.objective_score, &g->run.fuel_score, &g->run.integrity_score, &g->run.relic_score);

	if (!g->run.completed)
	{
		g->run.fuel_score = g->run.integrity_score = 0;
		g->run.objective_score /= 2;
		g->run.relic_score /= 2;
	}
	g->run.percent = zp_mini(100,
	                         g->run.objective_score + g->run.fuel_score + g->run.integrity_score + g->run.relic_score);
	g->run.medal = g->run.completed ? zp_medal_for(g->run.percent) : ZP_MEDAL_NONE;
}

static void finish_run(zp_game* g, bool completed)
{
	g->run.completed = completed;
	grade(g);
	/* The record in memory counts the attempt now; the app saves it off the loop thread and reports back. */
	g->run.improved = zp_profile_apply(&g->profile, g->spec.index, g->run.percent, g->run.relics, completed);
	g->run.save_failed = false;
	g->run.attempt = ++g->attempts;
	g->attempt.number = g->attempts;
	g->attempt.planet = g->spec.index;
	g->attempt.percent = g->run.percent;
	g->attempt.relics = g->run.relics;
	g->attempt.completed = completed;
	g->want_record = true;
	g->mode = ZP_MODE_RESULTS;
	g->mode_time = 0;
}

static void update_audio(zp_game* g)
{
	const bool playing = g->mode == ZP_MODE_PLAYING && !g->paused && !g->show_help;
	g->audio_state.thrust = playing ? zp_maxf(g->thrust_vis, g->retro_vis * 0.6f) * (g->slow_mo ? 0.55f : 1.0f) : 0.0f;
	g->audio_state.tractor = playing && g->tractor ? (g->pod_attached ? 1.0f : 0.55f) : 0.0f;
	g->audio_state.field = playing ? zp_length2(g->shield_push) : 0.0f;
	g->audio_state.tractor_tension = zp_saturatef(g->tether_tension * 0.5f);

	int32_t intensity = 1;
	if (g->mode == ZP_MODE_TITLE || g->mode == ZP_MODE_GRID || g->mode == ZP_MODE_RESULTS)
	{
		intensity = 0;
	}
	else if (g->mode == ZP_MODE_PLAYING && (g->reactor_hits > 0 || g->shield < 45.0f || g->hull < 45.0f))
	{
		intensity = 2;
	}
	g->audio_state.music_intensity = intensity;
	g->audio_state.music_seed = g->spec.seed;
}

void zp_game_step(zp_game* g, float dt)
{
	dt = zp_minf(dt, 0.05f);
	g->time += dt;

	if (zp_input_pressed(g->keys, ZP_KEY_FULLSCREEN))
	{
		g->want_fullscreen = true;
	}
	if (zp_input_pressed(g->keys, ZP_KEY_MUTE))
	{
		g->audio_state.muted = !g->audio_state.muted;
		audio_emit(g, ZP_SFX_UI, 1.0f, 1.0f, 0.0f);
		/* The key toggles, so it says which way it went: a session out of sight starts muted. */
		message(g, g->audio_state.muted ? "SOUND OFF" : "SOUND ON", 1.5f);
	}
	/* The manual is only ever drawn over a mission. Toggled anywhere else it would stay armed unseen and pop up over the next briefing. */
	const bool in_mission = g->mode == ZP_MODE_BRIEFING || g->mode == ZP_MODE_PLAYING || g->mode == ZP_MODE_DYING;
	if (!in_mission)
	{
		g->show_help = false;
	}
	else if (zp_input_pressed(g->keys, ZP_KEY_HELP))
	{
		g->show_help = !g->show_help;
	}

	/* Escape ladders out one step at a time: flying -> paused -> star map -> title -> quit. Leaving a mission for the star map ends its
	   attempt as zp_mission_counts_on_leave says. */
	if (zp_input_pressed(g->keys, ZP_KEY_QUIT))
	{
		if (g->mode == ZP_MODE_PLAYING && !g->paused)
		{
			g->paused = true;
		}
		else if (g->mode == ZP_MODE_PLAYING || g->mode == ZP_MODE_BRIEFING || g->mode == ZP_MODE_DYING ||
		         g->mode == ZP_MODE_RESULTS)
		{
			leave_for_grid(g);
		}
		else if (g->mode == ZP_MODE_GRID)
		{
			g->mode = ZP_MODE_TITLE;
			g->mode_time = 0;
		}
		else
		{
			g->quit = true;
		}
	}
	if (zp_input_pressed(g->keys, ZP_KEY_PAUSE) && (g->mode == ZP_MODE_PLAYING || g->mode == ZP_MODE_BRIEFING))
	{
		g->paused = !g->paused;
	}
	if (zp_input_pressed(g->keys, ZP_KEY_RESTART))
	{
		/* Refused, the game is on the star map, which says so. */
		(void)zp_game_restart_planet(g, false);
	}

	if (g->mode != ZP_MODE_BRIEFING || (!g->paused && !g->show_help))
	{
		g->mode_time += dt;
	}
	g->msg_time = zp_maxf(0.0f, g->msg_time - dt);

	switch (g->mode)
	{
	case ZP_MODE_TITLE:
	{
		g->cam_dist = 95.0f;
		const float half_h = ZP_VIEW_SLOPE * g->cam_dist;
		const float half_w = half_h * aspect(g);
		g->cam_pos.x += 7.0f * dt;
		if (g->cam_pos.x > g->field.max.x - half_w)
		{
			g->cam_pos.x = g->field.min.x + half_w;
		}
		g->cam_pos.y = zp_lerpf(g->cam_pos.y, g->field.start_pos.y - 22.0f, zp_damp(1.5f, dt));
		if (zp_input_pressed(g->keys, ZP_KEY_START) || zp_input_pressed(g->keys, ZP_KEY_FIRE))
		{
			audio_emit(g, ZP_SFX_UI, 1.0f, 1.0f, 0.0f);
			g->mode = ZP_MODE_GRID;
			g->mode_time = 0;
		}
		break;
	}

	case ZP_MODE_GRID: update_grid(g); break;

	case ZP_MODE_BRIEFING:
		g->cam_pos = zp_lerp2(g->cam_pos, g->ship_pos, zp_damp(3.0f, dt));
		g->cam_dist = zp_lerpf(g->cam_dist, 62.0f, zp_damp(2.0f, dt));
		if (!g->paused && !g->show_help && g->mode_time > 0.7f &&
		    (zp_input_pressed(g->keys, ZP_KEY_START) || zp_input_pressed(g->keys, ZP_KEY_FIRE) || g->mode_time > 5.0f))
		{
			g->mode = ZP_MODE_PLAYING;
			g->mode_time = 0;
			message(g,
			        g->spec.reactor_hits > 0 ? "BREAK THE FACTORY, LIFT THE ORB, CLIMB OUT"
			                                 : "LIFT THE ORB AND CLIMB OUT",
			        3.0f);
		}
		break;

	case ZP_MODE_PLAYING:
		/* Reading the manual should not cost you a planet. */
		if (!g->paused && !g->show_help)
		{
			g->slow_mo = zp_input_down(g->keys, ZP_KEY_SLOW) && g->dilation > 1.0f;
			g->time_scale = g->slow_mo ? 0.40f : 1.0f;
			g->dilation = zp_clampf(g->dilation + (g->slow_mo ? -34.0f : 13.0f) * dt, 0.0f, 100.0f);

			const float scaled = dt * g->time_scale;
			g->accum += scaled;
			int32_t steps = 0;
			g->tractor_press = g->tractor_press || zp_input_pressed(g->keys, ZP_KEY_TRACTOR);
			g->fire_press = g->fire_press || zp_input_pressed(g->keys, ZP_KEY_FIRE);
			while (g->accum >= kFixedDt && steps < 8 && g->mode == ZP_MODE_PLAYING)
			{
				simulate(g, kFixedDt);
				g->fire_press = false;
				g->tractor_press = false;
				g->accum -= kFixedDt;
				++steps;
				/* The world could not take what the step asked of it: the flight is called off and its memory given back. */
				if (g->level.failed)
				{
					drop_level(g, ZP_REFUSED_FLIGHT);
					break;
				}
			}
			update_camera(g, dt * g->time_scale, dt);
		}
		else
		{
			g->fire_press = false;
			g->tractor_press = false;
		}
		break;

	case ZP_MODE_DYING:
		update_particles(g, dt);
		update_camera(g, dt, dt);
		if (g->mode_time > 2.0f)
		{
			finish_run(g, false);
		}
		break;

	case ZP_MODE_RESULTS:
		update_particles(g, dt);
		g->cam_dist = zp_lerpf(g->cam_dist, 105.0f, zp_damp(1.2f, dt));
		if (g->mode_time > 0.5f && (zp_input_pressed(g->keys, ZP_KEY_START) || zp_input_pressed(g->keys, ZP_KEY_FIRE)))
		{
			leave_for_grid(g);
		}
		break;
	}

	update_audio(g);
	g->shake_offset = zp_mul2(zp_rng_in_disc(&g->shake_rng), g->shake * kShakeDistance);
	if (zp_input_pressed(g->keys, ZP_KEY_SHOT))
	{
		g->want_screenshot = true;
	}
}

/* Wells are the whole reason the caverns feel alive: the same field bends the player, the pod on its rope, loose mines, drones,
   every bullet on the screen and the debris. Nothing gets a special case. */
static zp_vec2 well_accel(const zp_game* g, zp_vec2 p)
{
	zp_vec2 a = zp_v2(0, 0);
	for (size_t i = 0; i < g->wells.len; ++i)
	{
		const zp_well* w = &((const zp_well*)g->wells.p)[i];
		if (!w->alive)
		{
			continue;
		}
		const zp_vec2 d = zp_sub2(w->pos, p);
		const float dist = zp_length2(d);
		if (dist > w->radius || dist < 1e-3f)
		{
			continue;
		}
		const float t = dist / w->radius;
		const float k = 1.0f - t;
		/* Near-inverse falloff with a capped core, so the centre is violent but never numerically explosive. */
		const float mag = w->strength * k * k / zp_maxf(0.25f, t);
		a = zp_add2(a, zp_mul2(d, mag * g->well_boost / dist));
	}
	return a;
}

static void emit(zp_game* g, zp_vec2 p, zp_vec2 v, int32_t count, zp_vec3 c0, zp_vec3 c1, float size_min,
                 float size_max, float life_min, float life_max, float spread, float speed, bool collide, int32_t type);
static void update_ship(zp_game* g, float dt);
static void update_rope(zp_game* g, float dt);
static void update_props(zp_game* g, float dt);
static void update_bullets(zp_game* g, float dt);
static void update_turrets(zp_game* g, float dt);
static void update_mines(zp_game* g, float dt);
static void update_drones(zp_game* g, float dt);
static float field_absorb(zp_game* g, float cost, zp_vec2 at);
static void hull_hit(zp_game* g, float damage, zp_vec2 at, zp_vec2 away, const char* reason);

static void simulate(zp_game* g, float dt)
{
	g->sim_time += dt;
	g->invuln = zp_maxf(0.0f, g->invuln - dt);
	g->turret_stun = zp_maxf(0.0f, g->turret_stun - dt);
	g->shield_flash = zp_maxf(0.0f, g->shield_flash - dt * 3.0f);
	/* A failing reactor drags the fields with it, on the flight's clock: g->time runs on through pauses and menus. */
	g->well_boost = 1.0f + g->meltdown_vis * (0.55f + 0.45f * sinf(g->sim_time * 2.3f));
	for (size_t i = 0; i < g->wells.len; ++i)
	{
		zp_well* w = well_at(g, i);
		w->flare = zp_maxf(0.0f, w->flare - dt * 3.0f);
	}

	update_ship(g, dt);
	update_rope(g, dt);

	/* The wells bend every rigid body, not just the player. Nothing gets a special case, which is why they read as part of the world. */
	if (g->wells.len > 0)
	{
		for (int32_t i = 0; i < zp_world_body_count(&g->world); ++i)
		{
			if (!zp_world_valid(&g->world, i))
			{
				continue;
			}
			zp_body* b = zp_world_body(&g->world, i);
			if (zp_body_static(b))
			{
				continue;
			}
			const zp_vec2 a = well_accel(g, b->pos);
			if (zp_length_sq2(a) > 1e-4f)
			{
				b->force = zp_add2(b->force, zp_mul2(a, b->mass));
				zp_world_wake(&g->world, i);
			}
		}
	}

	zp_world_step(&g->world, dt);

	zp_body* sb = zp_world_body(&g->world, g->ship_body);
	sb->ang = g->ship_ang;
	g->ship_pos = sb->pos;
	g->ship_vel = sb->vel;
	g->pod_pos = zp_world_body(&g->world, g->pod_body)->pos;

	/* A contact is what the field could not push away, so it goes straight to the hull. Rock, crates, tanks and the orb all arrive
	   through the same door. */
	if (sb->impact > kImpactFree)
	{
		hull_hit(g, (sb->impact - kImpactFree) * kImpactScale, sb->impact_pos, sb->impact_normal, "HULL CRUSHED");
	}

	update_props(g, dt);
	update_bullets(g, dt);
	update_turrets(g, dt);
	update_mines(g, dt);
	update_drones(g, dt);
	update_particles(g, dt);

	/* Fuel cells. */
	for (size_t i = 0; i < g->fuel_cells.len; ++i)
	{
		zp_fuel_cell* f = fuel_at(g, i);
		if (!f->alive)
		{
			continue;
		}
		f->phase += dt * 1.6f;
		const float d = zp_length2(zp_sub2(f->p, g->ship_pos));
		const float grab = g->tractor ? 3.0f : 5.0f;
		if (d < grab)
		{
			f->alive = false;
			g->fuel = zp_minf(kFuelMax, g->fuel + 34.0f);
			audio_emit(g, ZP_SFX_PICKUP, zp_rng_range(&g->rng, 0.95f, 1.1f), 1.0f, 0.0f);
			emit(g, f->p, zp_v2(0, 0), 40, zp_v3(0.4f, 2.0f, 1.0f), zp_v3(0.1f, 0.4f, 0.6f), 0.5f, 1.6f, 0.3f, 0.9f,
			     ZP_TAU, 22.0f, false, 0);
			message(g, "FUEL CELL ABSORBED", 1.4f);
		}
		else if (g->tractor && d < 13.0f)
		{
			const zp_vec2 pull = zp_mul2(zp_normalize2(zp_sub2(g->ship_pos, f->p)), 26.0f * dt);
			f->p = zp_add2(f->p, pull);
		}
	}

	for (size_t i = 0; i < g->relics.len; ++i)
	{
		zp_relic* rl = relic_at(g, i);
		if (rl->taken)
		{
			continue;
		}
		rl->phase += dt * 1.3f;
		if (zp_length2(zp_sub2(rl->p, g->ship_pos)) < 4.2f)
		{
			rl->taken = true;
			++g->run.relics;
			audio_emit(g, ZP_SFX_PICKUP, 1.35f, 1.0f, 0.0f);
			audio_emit(g, ZP_SFX_PICKUP, 1.7f, 0.8f, 0.12f);
			emit(g, rl->p, zp_v2(0, 0), 60, zp_v3(2.6f, 2.2f, 0.6f), zp_v3(0.8f, 0.4f, 0.1f), 0.5f, 1.8f, 0.3f, 1.0f,
			     ZP_TAU, 24.0f, false, 0);
			char buf[64];
			snprintf(buf, sizeof buf, "RELIC RECOVERED  %d/%d", g->run.relics, (int)g->relics.len);
			message(g, buf, 2.0f);
		}
	}

	/* The factory going up leaves the caverns unsettled for a few seconds, but nothing is counting down - running dry is the only way to lose time. */
	g->meltdown_vis = zp_lerpf(g->meltdown_vis, 0.0f, zp_damp(0.7f, dt));

	/* Escape check. Climbing out without the orb is abandoning the mission, not finishing it - otherwise flying straight up off the spawn scores a medal. */
	if (g->mode == ZP_MODE_PLAYING && g->ship_pos.y > g->field.escape_y)
	{
		if (!g->pod_attached)
		{
			g->fail_reason = "ABANDONED - THE ORB IS STILL DOWN THERE";
			audio_emit(g, ZP_SFX_UNLATCH, 0.7f, 1.0f, 0.0f);
			finish_run(g, false);
			return;
		}
		g->run.orb_extracted = true;
		g->pod_delivered = true;
		audio_emit(g, ZP_SFX_LAUNCH, 1.0f, 1.0f, 0.0f);
		audio_emit(g, ZP_SFX_PICKUP, 1.0f, 0.9f, 0.15f);
		audio_emit(g, ZP_SFX_PICKUP, 1.25f, 0.9f, 0.35f);
		audio_emit(g, ZP_SFX_PICKUP, 1.5f, 0.9f, 0.55f);
		finish_run(g, true);
	}
}

static zp_particle particle_defaults(void)
{
	zp_particle p;
	memset(&p, 0, sizeof p);
	p.max_life = 1;
	p.size = 1;
	p.drag = 1.0f;
	return p;
}

static void push_bullet(zp_game* g, zp_bullet b)
{
	if (g->bullet_count < ZP_MAX_BULLETS)
	{
		g->bullets[g->bullet_count++] = b;
	}
}

/* The field's push off a surface at this gap from the hull, one over distance squared: a cushion that can be felt before it bites. */
static float push_at(float gap)
{
	if (gap >= kPushReach)
	{
		return 0.0f;
	}
	const float near = zp_maxf(gap, 0.45f);
	return zp_minf(kPushStiff * (kPushReach * kPushReach / (near * near) - 1.0f), kPushPeak);
}

/* The field's push off one body, which takes the equal and opposite one. A loose body gives way, so the pair part as fast as the
   ship leaves rock; one still held pushes back like rock. Adds to push, and returns how hard this one was. */
static float push_off(zp_game* g, const zp_body* ship, int32_t body, bool held, float strength, zp_vec2* push)
{
	const zp_body* other = zp_world_body_c(&g->world, body);
	if (!zp_body_touches_circle(other, ship->pos, kShipRadius + kPushReach))
	{
		return 0.0f;
	}
	zp_vec2 at, n;
	const float gap = zp_body_gap(other, ship->pos, &at, &n) - kShipRadius;
	const float share = held ? 1.0f : other->mass / (other->mass + ship->mass);
	const float a = strength * share * push_at(gap);
	*push = zp_add2(*push, zp_mul2(n, a));
	zp_world_apply_force_at(&g->world, body, zp_mul2(n, -a * ship->mass), at);
	return a;
}

/* Holds the ship off everything solid: rock, props and the orb. The field pays for the change of speed it gives, so leaning on it is free and stopping a
   dive is not, and its last quarter pushes weaker and weaker: the bubble goes soft before it goes. */
static void repel(zp_game* g, zp_body* b, float dt)
{
	zp_vec2 push = zp_v2(0, 0);
	float effort = 0.0f;
	if (g->shield_lock <= 0.0f && g->shield > 0.0f)
	{
		const float strength = zp_saturatef(g->shield / kPushFull);
		const zp_vec2 grad = zp_field_gradient(&g->field, b->pos);
		const float gl = zp_length2(grad);
		if (gl > 1e-4f)
		{
			const float a = strength * push_at(-zp_field_sample(&g->field, b->pos) / gl - kShipRadius);
			push = zp_mul2(grad, -a / gl);
			effort = a;
		}
		for (size_t i = 0; i < g->props.len; ++i)
		{
			const zp_prop* p = &((const zp_prop*)g->props.p)[i];
			if (!p->alive || !zp_world_valid(&g->world, p->body))
			{
				continue;
			}
			const bool held = (p->joint_a >= 0 && zp_world_joint(&g->world, p->joint_a)->alive) ||
			                  (p->joint_b >= 0 && zp_world_joint(&g->world, p->joint_b)->alive);
			effort += push_off(g, b, p->body, held, strength, &push);
		}
		effort += push_off(g, b, g->pod_body, false, strength, &push);
		b->force = zp_add2(b->force, zp_mul2(push, b->mass));
		g->shield = zp_maxf(0.0f, g->shield - zp_maxf(0.0f, effort - kPushFree) * kPushCost * dt);
	}
	g->shield_prox = zp_maxf(zp_maxf(0.0f, g->shield_prox - dt * 3.0f), zp_saturatef(effort * 0.0375f));
	const float hard = zp_length2(push);
	const zp_vec2 toward = hard > 1e-4f ? zp_mul2(push, -zp_saturatef((hard - kPushFree) * 0.03f) / hard) : push;
	g->shield_push = zp_lerp2(g->shield_push, toward, zp_damp(14.0f, dt));
}

static void update_ship(zp_game* g, float dt)
{
	if (g->mode != ZP_MODE_PLAYING)
	{
		return;
	}
	zp_body* b = zp_world_body(&g->world, g->ship_body);

	const float turn = (zp_input_down(g->keys, ZP_KEY_RIGHT) ? 1.0f : 0.0f) -
	                   (zp_input_down(g->keys, ZP_KEY_LEFT) ? 1.0f : 0.0f);
	g->ship_ang_vel = zp_lerpf(g->ship_ang_vel, -turn * kAngRate, zp_damp(22.0f, dt));
	g->ship_ang += g->ship_ang_vel * dt;
	b->ang = g->ship_ang;

	const zp_vec2 up = up_from_angle(g->ship_ang);

	g->thrusting = zp_input_down(g->keys, ZP_KEY_UP) && g->fuel > 0.0f;
	g->retro = zp_input_down(g->keys, ZP_KEY_DOWN) && g->fuel > 0.0f && !g->thrusting;
	g->tractor = zp_input_down(g->keys, ZP_KEY_TRACTOR);

	if (g->thrusting)
	{
		/* Hauling the orb diverts reactor power to the main drive. */
		const float power = kThrustAcc * (g->pod_attached ? 1.45f : 1.0f);
		b->force = zp_add2(b->force, zp_mul2(up, power * b->mass));
		g->fuel -= (g->pod_attached ? 8.0f : 6.6f) * dt;
		g->thrust_vis = zp_minf(1.0f, g->thrust_vis + dt * 6.0f);
	}
	else
	{
		g->thrust_vis = zp_maxf(0.0f, g->thrust_vis - dt * 5.0f);
	}
	/* The retro is deliberately weaker than the main drive. Flip and burn stays the fast way; nudging backwards stays the safe one. */
	if (g->retro)
	{
		b->force = zp_sub2(b->force, zp_mul2(up, kRetroAcc * b->mass));
		g->fuel -= 4.2f * dt;
		g->retro_vis = zp_minf(1.0f, g->retro_vis + dt * 7.0f);
	}
	else
	{
		g->retro_vis = zp_maxf(0.0f, g->retro_vis - dt * 6.0f);
	}
	if (g->tractor || g->pod_attached)
	{
		g->fuel -= 1.2f * dt;
	}

	/* The field comes back on its own, paid for out of the same tank that runs the engines. A heavy knock puts it out for a moment first, and
	   a lighter hit only holds the recharge back. */
	g->shield_lock = zp_maxf(0.0f, g->shield_lock - dt);
	g->shield_pause = zp_maxf(0.0f, g->shield_pause - dt);
	if (g->shield_lock <= 0.0f && g->shield_pause <= 0.0f && g->shield < kShieldMax && g->fuel > 0.0f)
	{
		float add = zp_minf(kShieldRecharge * dt, kShieldMax - g->shield);
		float cost = add * kShieldFuelCost;
		if (cost > g->fuel)
		{
			add *= g->fuel / zp_maxf(cost, 1e-4f);
			cost = g->fuel;
		}
		g->shield += add;
		g->fuel -= cost;
	}
	repel(g, b, dt);

	/* Almost invisible until it does something. A field you can always see is wallpaper; one that flares on a hit is information. */
	const float bubble = g->shield_lock > 0.0f ? 0.0f : 0.045f + g->shield_flash * 1.10f + g->shield_prox * 0.90f;
	g->shield_vis = zp_lerpf(g->shield_vis, bubble, zp_damp(14.0f, dt));

	/* Emergency reserve: never leaves the player completely stranded. */
	if (g->fuel < 10.0f)
	{
		g->fuel = zp_minf(10.0f, g->fuel + 1.8f * dt);
	}
	g->fuel = zp_clampf(g->fuel, 0.0f, kFuelMax);

	/* Soft terminal velocity. A hard clamp reads as an invisible wall; drag that ramps in reads as air, and warns you before the ceiling arrives. */
	const float sp = zp_length2(b->vel);
	if (sp > kSoftSpeed)
	{
		const float over = (sp - kSoftSpeed) / (kMaxSpeed - kSoftSpeed);
		b->force = zp_sub2(b->force, zp_mul2(b->vel, over * over * 55.0f * b->mass / zp_maxf(sp, 1e-3f)));
	}
	if (sp > kMaxSpeed * 1.4f)
	{
		b->vel = zp_mul2(b->vel, kMaxSpeed * 1.4f / sp);
	}

	g->gun_cooldown -= dt;
	if ((g->fire_press || zp_input_down(g->keys, ZP_KEY_FIRE)) && g->gun_cooldown <= 0)
	{
		g->gun_cooldown = 0.17f;
		zp_bullet bl;
		memset(&bl, 0, sizeof bl);
		bl.p = zp_add2(g->ship_pos, zp_mul2(up, 2.2f));
		bl.v = zp_add2(zp_mul2(up, kBulletSpeed), zp_mul2(g->ship_vel, 0.35f));
		bl.life = 1.8f;
		bl.player = true;
		bl.hue = 0.12f;
		push_bullet(g, bl);
		b->vel = zp_sub2(b->vel, zp_mul2(up, 1.1f));
		audio_emit(g, ZP_SFX_SHOT, zp_rng_range(&g->rng, 0.94f, 1.08f), 0.9f, 0.0f);
		emit(g, bl.p, zp_mul2(up, 6.0f), 6, zp_v3(3.0f, 2.4f, 1.2f), zp_v3(1.0f, 0.3f, 0.1f), 0.4f, 0.9f, 0.06f, 0.18f,
		     0.7f, 10.0f, false, 0);
	}

	const float plume = zp_maxf(g->thrust_vis, g->retro_vis);
	if (plume > 0.02f)
	{
		const bool main_drive = g->thrust_vis >= g->retro_vis;
		const zp_vec2 out = main_drive ? zp_neg2(up) : up;
		const zp_vec2 tail = zp_add2(g->ship_pos, zp_mul2(out, 1.25f));
		const int32_t n = 1 + (int32_t)(plume * 5.0f);
		for (int32_t i = 0; i < n; ++i)
		{
			const zp_vec2 dir = zp_add2(out, zp_mul2(zp_mul2(zp_perp2(up), zp_rng_signed1(&g->rng)), 0.28f));
			zp_particle p = particle_defaults();
			p.p = zp_add2(tail, zp_mul2(zp_rng_in_disc(&g->rng), 0.5f));
			p.v = zp_add2(g->ship_vel,
			              zp_mul2(zp_mul2(zp_normalize2(dir), zp_rng_range(&g->rng, 20.0f, 46.0f)), plume));
			p.max_life = zp_rng_range(&g->rng, 0.22f, 0.5f);
			p.life = p.max_life;
			p.size = zp_rng_range(&g->rng, 0.30f, 0.85f) * (main_drive ? 1.0f : 0.65f);
			p.growth = 0.8f;
			p.col0 = main_drive ? zp_v3(1.10f, 1.55f, 2.10f) : zp_v3(1.60f, 1.20f, 2.20f);
			p.col1 = zp_v3(0.75f, 0.10f, 0.48f);
			p.drag = 2.6f;
			p.gravity = 0.15f;
			p.collide = true;
			p.z = zp_rng_range(&g->rng, -0.7f, 0.7f);
			p.stretch = 0.7f;
			p.type = 0;
			if (g->part_count < ZP_MAX_PARTICLES)
			{
				g->parts[g->part_count++] = p;
			}
		}
	}
}

/* Takes the rope's joints and links out of the world. */
static void cut_rope(zp_game* g)
{
	for (size_t i = 0; i < g->rope_joint_count; ++i)
	{
		zp_world_remove_joint(&g->world, g->rope_joints[i]);
	}
	for (size_t i = 0; i < g->rope_link_count; ++i)
	{
		zp_world_remove_body(&g->world, g->rope_links[i]);
	}
	g->rope_joint_count = 0;
	g->rope_link_count = 0;
}

/* A single distance constraint is a stick. A short chain drapes, whips and wraps, and the swing is the whole point of hauling the thing.
   Where the world refuses a link or a joint, the part of the rope already made is cut and the orb stays where it is; the step's
   caller sees the refusal. */
static void latch_orb(zp_game* g)
{
	if (g->pod_attached)
	{
		return;
	}
	g->rope_link_count = 0;
	g->rope_joint_count = 0;

	const float seg = kTetherLen / (ZP_ROPE_LINKS + 1);
	int32_t prev = g->ship_body;
	zp_vec2 prev_local = zp_v2(0, -1.1f);
	for (int32_t i = 0; i < ZP_ROPE_LINKS; ++i)
	{
		zp_body lb = zp_body_make();
		lb.pos = zp_lerp2(g->ship_pos, g->pod_pos, (float)(i + 1) / (ZP_ROPE_LINKS + 1));
		lb.shape = zp_make_circle(0.55f);
		lb.restitution = 0.02f;
		lb.friction = 0.30f;
		lb.lin_damp = 0.35f;
		lb.flags = ZP_BF_NO_SLEEP;
		const int32_t id = zp_world_add_body(&g->world, lb, 0.18f);
		if (id < 0)
		{
			cut_rope(g);
			return;
		}
		g->rope_links[g->rope_link_count++] = id;
		const int32_t joint = zp_world_add_distance(&g->world, prev, id, prev_local, zp_v2(0, 0), seg, true, 0);
		if (joint < 0)
		{
			cut_rope(g);
			return;
		}
		g->rope_joints[g->rope_joint_count++] = joint;
		prev = id;
		prev_local = zp_v2(0, 0);
	}
	const int32_t last = zp_world_add_distance(&g->world, prev, g->pod_body, prev_local, zp_v2(0, 0), seg, true, 0);
	if (last < 0)
	{
		cut_rope(g);
		return;
	}
	g->rope_joints[g->rope_joint_count++] = last;
	g->pod_attached = true;
	g->run.orb_reached = true;

	zp_world_wake(&g->world, g->pod_body);
	audio_emit(g, ZP_SFX_LATCH, 1.0f, 1.0f, 0.0f);
	message(g, "ORB TETHERED - IT SWINGS, SO FLY LIKE IT DOES", 2.4f);
	emit(g, g->pod_pos, zp_v2(0, 0), 50, zp_v3(2.4f, 1.2f, 3.0f), zp_v3(0.5f, 0.1f, 0.8f), 0.5f, 1.8f, 0.3f, 0.9f,
	     ZP_TAU, 20.0f, false, 0);
}

static void release_orb(zp_game* g)
{
	if (!g->pod_attached)
	{
		return;
	}
	g->pod_attached = false;
	cut_rope(g);
	audio_emit(g, ZP_SFX_UNLATCH, 1.0f, 1.0f, 0.0f);
	message(g, "ORB RELEASED", 1.5f);
}

static void update_rope(zp_game* g, float dt)
{
	g->pod_spin += dt * 1.1f;
	if (g->mode != ZP_MODE_PLAYING)
	{
		return;
	}

	const float d = zp_length2(zp_sub2(g->pod_pos, g->ship_pos));
	if (!g->tractor || g->tractor_press)
	{
		g->orb_released_while_held = false;
	}
	if (!g->pod_attached)
	{
		if (g->tractor && !g->orb_released_while_held && d < 17.0f)
		{
			zp_body* ob = zp_world_body(&g->world, g->pod_body);
			ob->force = zp_add2(ob->force, zp_mul2(zp_normalize2(zp_sub2(g->ship_pos, g->pod_pos)), 22.0f * ob->mass));
			zp_world_wake(&g->world, g->pod_body);
			if (d < 8.5f)
			{
				latch_orb(g);
			}
		}
		g->tether_tension = zp_lerpf(g->tether_tension, 0.0f, zp_damp(6.0f, dt));
		return;
	}

	/* Latched is a state, not a key you hold. Hauling the orb up a shaft is already work; making the player pin a key down for it is not. */
	if (g->tractor_press)
	{
		release_orb(g);
		g->orb_released_while_held = g->tractor;
		return;
	}
	float load = 0;
	for (size_t i = 0; i < g->rope_joint_count; ++i)
	{
		const int32_t j = g->rope_joints[i];
		if (j >= 0 && j < zp_world_joint_count(&g->world))
		{
			load = zp_maxf(load, zp_world_joint(&g->world, j)->load);
		}
	}
	g->tether_tension = zp_lerpf(g->tether_tension, zp_saturatef(load / 26.0f), zp_damp(8.0f, dt));
}

static void explode(zp_game* g, zp_vec2 p, float scale, zp_vec3 col, bool big);
static void blast(zp_game* g, zp_vec2 at, float radius, float damage, zp_vec3 col);
static void add_shockwave(zp_game* g, zp_vec2 world, float strength);
static void detonate_mine(zp_game* g, zp_mine* m);
static void kill_well(zp_game* g, zp_well* w);

static int32_t prop_at(const zp_game* g, zp_vec2 p, float radius)
{
	for (size_t i = 0; i < g->props.len; ++i)
	{
		const zp_prop* pr = &((const zp_prop*)g->props.p)[i];
		if (!pr->alive || !zp_world_valid(&g->world, pr->body))
		{
			continue;
		}
		if (zp_body_touches_circle(zp_world_body_c(&g->world, pr->body), p, radius))
		{
			return (int32_t)i;
		}
	}
	return -1;
}

static void destroy_prop(zp_game* g, zp_prop* p, bool violent)
{
	if (!p->alive)
	{
		return;
	}
	p->alive = false;
	const zp_vec2 at = zp_world_valid(&g->world, p->body) ? zp_world_body_c(&g->world, p->body)->pos : p->anchor_a;
	const float r = p->radius;

	if (p->joint_a >= 0)
	{
		zp_world_remove_joint(&g->world, p->joint_a);
	}
	if (p->joint_b >= 0)
	{
		zp_world_remove_joint(&g->world, p->joint_b);
	}
	p->joint_a = -1;
	p->joint_b = -1;
	zp_world_remove_body(&g->world, p->body);
	p->body = -1;

	if (p->kind == ZP_PROP_TANK)
	{
		audio_emit(g, ZP_SFX_EXPLODE_SMALL, zp_rng_range(&g->rng, 0.62f, 0.82f), 1.0f, 0.0f);
		blast(g, at, 12.0f + r * 4.0f, 36.0f, zp_v3(2.8f, 1.3f, 0.3f));
	}
	else
	{
		explode(g, at, violent ? 0.9f : 0.5f, zp_v3(1.1f, 1.2f, 1.6f), false);
		audio_emit(g, ZP_SFX_EXPLODE_SMALL, zp_rng_range(&g->rng, 1.1f, 1.35f), 0.55f, 0.0f);
	}
}

static void hurt_prop(zp_game* g, zp_prop* p, float dmg)
{
	if (!p->alive || dmg <= 0)
	{
		return;
	}
	p->hp -= dmg;
	p->flash = 1.0f;
	if (p->hp > 0)
	{
		return;
	}
	/* Tanks always go off through the fuse, so a chain reaction can never recurse through Blast. */
	if (p->kind == ZP_PROP_TANK)
	{
		if (p->fuse < 0)
		{
			p->fuse = 0.0f;
		}
	}
	else
	{
		destroy_prop(g, p, true);
	}
}

static void update_props(zp_game* g, float dt)
{
	for (size_t pi = 0; pi < g->props.len; ++pi)
	{
		zp_prop* p = &((zp_prop*)g->props.p)[pi];
		if (!p->alive)
		{
			continue;
		}
		p->flash = zp_maxf(0.0f, p->flash - dt * 3.0f);

		if (p->fuse >= 0)
		{
			p->fuse -= dt;
			if (p->fuse <= 0)
			{
				destroy_prop(g, p, true);
				continue;
			}
		}
		if (!zp_world_valid(&g->world, p->body))
		{
			continue;
		}
		zp_body* b = zp_world_body(&g->world, p->body);

		const float threshold = p->kind == ZP_PROP_TANK ? 26.0f : 55.0f;
		if (b->impact > threshold)
		{
			hurt_prop(g, p, (b->impact - threshold) * 0.22f);
			emit(g, b->impact_pos, zp_mul2(b->impact_normal, 8.0f), 4, zp_v3(1.4f, 1.2f, 1.0f),
			     zp_v3(0.4f, 0.35f, 0.3f), 0.25f, 0.7f, 0.2f, 0.6f, 1.4f, 9.0f, true, 0);
		}

		/* A leg or a pin letting go is the loudest hint in the game that something is about to move. */
		const int32_t js[2] = {p->joint_a, p->joint_b};
		for (int32_t k = 0; k < 2; ++k)
		{
			const int32_t j = js[k];
			if (j < 0 || j >= zp_world_joint_count(&g->world))
			{
				continue;
			}
			if (!zp_world_joint(&g->world, j)->just_broke)
			{
				continue;
			}
			audio_emit(g, ZP_SFX_HULL_HIT, zp_rng_range(&g->rng, 1.4f, 1.8f), 0.45f, 0.0f);
			emit(g, b->pos, zp_v2(0, 0), 10, zp_v3(1.8f, 1.5f, 1.1f), zp_v3(0.5f, 0.4f, 0.3f), 0.25f, 0.7f, 0.2f, 0.7f,
			     ZP_TAU, 12.0f, true, 0);
		}
	}
}

static bool hit_player_bullet(zp_game* g, zp_bullet* b)
{
	const int32_t pi = prop_at(g, b->p, 0.4f);
	if (pi >= 0)
	{
		zp_prop* pr = &((zp_prop*)g->props.p)[(size_t)pi];
		if (zp_world_valid(&g->world, pr->body))
		{
			zp_world_apply_impulse(&g->world, pr->body, zp_mul2(zp_normalize2(b->v), 3.0f), b->p);
		}
		hurt_prop(g, pr, 1.5f);
		emit(g, b->p, zp_v2(0, 0), 8, zp_v3(2.6f, 1.8f, 1.0f), zp_v3(0.7f, 0.3f, 0.1f), 0.3f, 0.9f, 0.1f, 0.35f, ZP_TAU,
		     14.0f, false, 0);
		return true;
	}
	for (size_t i = 0; i < g->turrets.len; ++i)
	{
		zp_turret* t = turret_at(g, i);
		if (!t->alive || zp_length2(zp_sub2(t->pos, b->p)) >= 2.6f)
		{
			continue;
		}
		t->alive = false;
		explode(g, t->pos, 1.1f, zp_v3(2.6f, 0.9f, 0.6f), false);
		audio_emit(g, ZP_SFX_EXPLODE_SMALL, zp_rng_range(&g->rng, 0.9f, 1.1f), 1.0f, 0.0f);
		add_shockwave(g, t->pos, 0.5f);
		return true;
	}
	/* Popping a mine from a safe distance is the reward for noticing it parked next to something else worth killing. */
	for (size_t i = 0; i < g->mines.len; ++i)
	{
		zp_mine* m = mine_at(g, i);
		if (!m->alive || zp_length2(zp_sub2(m->p, b->p)) >= 2.2f)
		{
			continue;
		}
		detonate_mine(g, m);
		return true;
	}
	for (size_t i = 0; i < g->drones.len; ++i)
	{
		zp_drone* d = drone_at(g, i);
		if (!d->alive || zp_length2(zp_sub2(d->p, b->p)) >= 2.4f)
		{
			continue;
		}
		d->hp -= 1.0f;
		d->v = zp_add2(d->v, zp_mul2(zp_normalize2(b->v), 5.0f));
		if (d->hp <= 0)
		{
			d->alive = false;
			explode(g, d->p, 1.3f, zp_v3(2.6f, 0.8f, 0.5f), false);
			audio_emit(g, ZP_SFX_EXPLODE_SMALL, zp_rng_range(&g->rng, 1.0f, 1.2f), 1.0f, 0.0f);
		}
		else
		{
			audio_emit(g, ZP_SFX_SHIELD_HIT, 1.4f, 0.5f, 0.0f);
			emit(g, b->p, zp_v2(0, 0), 8, zp_v3(3.0f, 1.2f, 0.6f), zp_v3(0.8f, 0.2f, 0.1f), 0.3f, 0.9f, 0.1f, 0.35f,
			     ZP_TAU, 16.0f, false, 0);
		}
		return true;
	}
	for (size_t i = 0; i < g->wells.len; ++i)
	{
		zp_well* w = well_at(g, i);
		if (!w->alive || zp_length2(zp_sub2(w->pos, b->p)) >= 3.6f)
		{
			continue;
		}
		w->hp -= 1.0f;
		w->flare = 1.0f;
		audio_emit(g, ZP_SFX_REACTOR_HIT, 1.3f, 0.7f, 0.0f);
		emit(g, b->p, zp_v2(0, 0), 14, zp_v3(2.0f, 1.6f, 3.0f), zp_v3(0.4f, 0.2f, 0.9f), 0.35f, 1.2f, 0.15f, 0.5f,
		     ZP_TAU, 20.0f, false, 0);
		if (w->hp <= 0)
		{
			kill_well(g, w);
		}
		return true;
	}
	if (g->spec.reactor_hits > 0 && !g->reactor_dead && zp_length2(zp_sub2(g->reactor_pos, b->p)) < 5.0f)
	{
		++g->reactor_hits;
		g->turret_stun = 6.0f;
		audio_emit(g, ZP_SFX_REACTOR_HIT, 1.0f + (float)g->reactor_hits * 0.05f, 1.0f, 0.0f);
		emit(g, b->p, zp_v2(0, 0), 30, zp_v3(3.0f, 2.0f, 0.6f), zp_v3(1.0f, 0.2f, 0.05f), 0.4f, 1.6f, 0.2f, 0.7f,
		     ZP_TAU, 26.0f, false, 0);
		g->shake = zp_maxf(g->shake, 0.5f);
		if (g->reactor_hits >= g->spec.reactor_hits)
		{
			g->reactor_dead = true;
			g->run.reactor_killed = true;
			/* Breaking the factory buys you the rest of the planet in silence. No countdown - fuel is the only clock here. */
			g->turret_stun = 1.0e9f;
			g->meltdown_vis = 1.0f;
			explode(g, g->reactor_pos, 2.4f, zp_v3(3.0f, 1.2f, 0.3f), true);
			blast(g, g->reactor_pos, 22.0f, 30.0f, zp_v3(2.8f, 1.2f, 0.3f));
			add_shockwave(g, g->reactor_pos, 1.0f);
			audio_emit(g, ZP_SFX_EXPLODE_BIG, 1.0f, 1.0f, 0.0f);
			g->flash = 1.0f;
			g->flash_col = zp_v3(1.0f, 0.45f, 0.15f);
			message(g, "FACTORY DESTROYED - DEFENCES DEAD", 4.0f);
		}
		else
		{
			char buf[96];
			snprintf(buf, sizeof buf, "FACTORY %d/%d - DEFENCES OFFLINE", g->reactor_hits, g->spec.reactor_hits);
			message(g, buf, 2.0f);
		}
		return true;
	}
	return false;
}

static bool hit_enemy_bullet(zp_game* g, zp_bullet* b)
{
	/* Turrets have no idea what is floating in front of them. */
	for (size_t i = 0; i < g->mines.len; ++i)
	{
		zp_mine* m = mine_at(g, i);
		if (!m->alive || zp_length2(zp_sub2(m->p, b->p)) >= 2.2f)
		{
			continue;
		}
		detonate_mine(g, m);
		return true;
	}
	const int32_t pi = prop_at(g, b->p, 0.4f);
	if (pi >= 0)
	{
		hurt_prop(g, &((zp_prop*)g->props.p)[(size_t)pi], 1.2f);
		return true;
	}
	/* A field too weak to turn a shot lets it fly on to the hull. */
	const bool live = g->shield_lock <= 0.0f && g->shield > kBulletShieldCost + 1.0f;
	const float rad = live ? 3.2f : kShipRadius + 0.5f;
	if (zp_length2(zp_sub2(b->p, g->ship_pos)) >= rad || g->invuln > 0)
	{
		return false;
	}

	const zp_vec2 n = zp_normalize2(zp_sub2(b->p, g->ship_pos));
	if (live)
	{
		/* A field deflects; it does not swallow. The shot comes back out still lethal, and can kill whatever fired it. */
		const float inward = zp_minf(0.0f, zp_dot2(b->v, n));
		b->p = zp_add2(g->ship_pos, zp_mul2(n, rad + 0.4f));
		b->v = zp_sub2(b->v, zp_mul2(n, 2.0f * inward));
		b->player = true;
		b->hue = 0.45f;
		b->life = zp_maxf(b->life, 1.4f);
		audio_emit(g, ZP_SFX_SHIELD_HIT, zp_rng_range(&g->rng, 1.25f, 1.55f), 0.85f, 0.0f);
		emit(g, b->p, zp_mul2(n, 18.0f), 12, zp_v3(0.9f, 2.6f, 3.6f), zp_v3(0.2f, 0.5f, 1.0f), 0.3f, 0.9f, 0.1f, 0.35f,
		     1.3f, 22.0f, false, 0);
		(void)field_absorb(g, kBulletShieldCost, b->p);
		return false;
	}
	hull_hit(g, kBulletHullCost, b->p, n, "HULL BREACHED");
	return true;
}

static void update_bullets(zp_game* g, float dt)
{
	for (size_t i = 0; i < g->bullet_count;)
	{
		zp_bullet* b = &g->bullets[i];
		/* Shots are massless enough to ignore the planet but not a singularity, so firing across a well means leading the curve. */
		b->v = zp_add2(b->v, zp_mul2(zp_mul2(well_accel(g, b->p), 0.9f), dt));
		b->p = zp_add2(b->p, zp_mul2(b->v, dt));
		b->life -= dt;
		bool dead = b->life <= 0;

		if (!dead && zp_field_solid(&g->field, b->p))
		{
			const zp_vec2 gr = zp_field_gradient(&g->field, b->p);
			const zp_vec2 n = zp_length2(gr) > 1e-4f ? zp_mul2(zp_normalize2(gr), -1.0f) : zp_v2(0, 1);
			emit(g, b->p, zp_mul2(n, 14.0f), 10, zp_v3(3.0f, 2.0f, 1.0f), zp_v3(0.8f, 0.15f, 0.05f), 0.3f, 0.9f, 0.1f,
			     0.35f, 1.5f, 18.0f, false, 0);
			dead = true;
		}

		if (!dead)
		{
			dead = b->player ? hit_player_bullet(g, b) : hit_enemy_bullet(g, b);
		}

		if (dead)
		{
			/* Swap-remove, as the game has always done it: the last bullet takes the dead one's slot, and the order that gives is part of the trace. */
			g->bullets[i] = g->bullets[g->bullet_count - 1];
			--g->bullet_count;
		}
		else
		{
			++i;
		}
	}
}

/* Turrets and drones see the ship along a clear line. The first three units out of a and the last two into b are not tested, so a
   turret's own rock and the target's skin never hide it. */
static bool line_of_sight(const zp_game* g, zp_vec2 a, zp_vec2 b)
{
	const zp_vec2 d = zp_sub2(b, a);
	const float len = zp_length2(d);
	if (len <= 5.0f)
	{
		return true;
	}
	const zp_vec2 step = zp_div2(d, len);
	return zp_field_segment_clear(&g->field, zp_add2(a, zp_mul2(step, 3.0f)), zp_sub2(b, zp_mul2(step, 2.0f)));
}

static float wrap_angle(float a)
{
	while (a > ZP_PI)
	{
		a -= ZP_TAU;
	}
	while (a < -ZP_PI)
	{
		a += ZP_TAU;
	}
	return a;
}

static void update_turrets(zp_game* g, float dt)
{
	if (g->mode != ZP_MODE_PLAYING)
	{
		return;
	}
	for (size_t i = 0; i < g->turrets.len; ++i)
	{
		zp_turret* t = turret_at(g, i);
		if (!t->alive)
		{
			continue;
		}
		const zp_vec2 to_ship = zp_sub2(g->ship_pos, t->pos);
		const float d = zp_length2(to_ship);
		float want = t->base_angle;
		const bool can_see = d < 165.0f && line_of_sight(g, zp_add2(t->pos, zp_mul2(t->normal, 2.0f)), g->ship_pos);

		if (can_see)
		{
			const float travel = d / zp_maxf(g->spec.bullet_speed, 1.0f);
			const zp_vec2 lead = zp_add2(g->ship_pos, zp_mul2(zp_mul2(g->ship_vel, travel), 0.75f));
			want = atan2f(lead.y - t->pos.y, lead.x - t->pos.x);
			float rel = wrap_angle(want - t->base_angle);
			rel = zp_clampf(rel, -1.35f, 1.35f); /* turrets cannot shoot through their own rock */
			want = t->base_angle + rel;
		}
		t->aim += wrap_angle(want - t->aim) * zp_damp(6.0f, dt);
		t->tracking = can_see && g->turret_stun <= 0;

		t->cooldown -= dt;
		if (can_see && g->turret_stun <= 0 && t->cooldown <= 0 && fabsf(wrap_angle(t->aim - want)) < 0.2f)
		{
			t->cooldown = g->spec.fire_interval * zp_rng_range(&g->rng, 0.8f, 1.25f);
			zp_bullet b;
			memset(&b, 0, sizeof b);
			const zp_vec2 dir = zp_from_angle(t->aim);
			b.p = zp_add2(t->pos, zp_mul2(dir, 3.0f));
			b.v = zp_mul2(dir, g->spec.bullet_speed);
			b.life = 3.0f;
			b.player = false;
			b.hue = 0.95f;
			push_bullet(g, b);
			audio_emit(g, ZP_SFX_ENEMY_SHOT, zp_rng_range(&g->rng, 0.9f, 1.1f), zp_saturatef(1.0f - d / 200.0f) * 0.9f,
			           0.0f);
			emit(g, b.p, zp_mul2(dir, 8.0f), 5, zp_v3(3.0f, 0.8f, 1.2f), zp_v3(0.6f, 0.05f, 0.2f), 0.3f, 0.8f, 0.06f,
			     0.18f, 0.6f, 8.0f, false, 0);
		}
	}
}

/* A blast is the shared currency between mines, dying drones and dying wells: it hurts, it shoves, and it sets off whatever else is lying around. */
static void blast(zp_game* g, zp_vec2 at, float radius, float damage, zp_vec3 col)
{
	explode(g, at, radius * 0.14f, col, radius > 13.0f);

	for (size_t i = 0; i < g->turrets.len; ++i)
	{
		zp_turret* t = turret_at(g, i);
		if (!t->alive)
		{
			continue;
		}
		if (zp_length2(zp_sub2(t->pos, at)) < radius * 0.75f)
		{
			t->alive = false;
			explode(g, t->pos, 1.1f, zp_v3(2.6f, 0.9f, 0.6f), false);
			audio_emit(g, ZP_SFX_EXPLODE_SMALL, zp_rng_range(&g->rng, 0.85f, 1.0f), 1.0f, 0.0f);
		}
	}
	for (size_t i = 0; i < g->drones.len; ++i)
	{
		zp_drone* d = drone_at(g, i);
		if (!d->alive)
		{
			continue;
		}
		const zp_vec2 delta = zp_sub2(d->p, at);
		const float dist = zp_length2(delta);
		if (dist > radius)
		{
			continue;
		}
		const float k = 1.0f - dist / radius;
		d->v = zp_add2(d->v, zp_mul2(zp_normalize2(delta), radius * 4.0f * k));
		d->hp -= damage * k * 0.1f;
		if (d->hp <= 0)
		{
			d->alive = false;
			explode(g, d->p, 1.2f, zp_v3(2.6f, 0.7f, 0.5f), false);
			audio_emit(g, ZP_SFX_EXPLODE_SMALL, zp_rng_range(&g->rng, 1.0f, 1.15f), 1.0f, 0.0f);
		}
	}
	for (size_t i = 0; i < g->mines.len; ++i)
	{
		zp_mine* m = mine_at(g, i);
		if (!m->alive)
		{
			continue;
		}
		const float dist = zp_length2(zp_sub2(m->p, at));
		if (dist > radius * 1.5f || dist < 1e-3f)
		{
			continue;
		}
		m->v = zp_add2(m->v,
		               zp_mul2(zp_normalize2(zp_sub2(m->p, at)), radius * 2.5f * (1.0f - dist / (radius * 1.5f))));
		/* Sympathetic detonation, staggered so a cluster ripples instead of firing as one indistinguishable bang. */
		if (m->fuse <= 0 || m->fuse > 0.22f)
		{
			m->fuse = zp_rng_range(&g->rng, 0.10f, 0.24f);
		}
	}

	/* One radial impulse for every rigid body in range: ship, orb, rope links, crates and drums all get shoved by the same call. */
	zp_world_apply_blast(&g->world, at, radius, radius * 5.5f);

	for (size_t i = 0; i < g->props.len; ++i)
	{
		zp_prop* p = &((zp_prop*)g->props.p)[i];
		if (!p->alive || !zp_world_valid(&g->world, p->body))
		{
			continue;
		}
		const float dist = zp_length2(zp_sub2(zp_world_body_c(&g->world, p->body)->pos, at));
		if (dist > radius * 1.35f)
		{
			continue;
		}
		const float k = 1.0f - dist / (radius * 1.35f);
		/* Sympathetic detonation is staggered, so a cluster ripples instead of firing as one indistinguishable bang. */
		if (p->kind == ZP_PROP_TANK)
		{
			if (p->fuse < 0)
			{
				p->fuse = zp_rng_range(&g->rng, 0.08f, 0.28f);
			}
		}
		else
		{
			hurt_prop(g, p, damage * k * 0.30f);
		}
	}

	const float ds = zp_length2(zp_sub2(g->ship_pos, at));
	if (ds < radius && g->mode == ZP_MODE_PLAYING)
	{
		const float k = 1.0f - ds / radius;
		const float through = field_absorb(g, damage * k, g->ship_pos);
		hull_hit(g, through, g->ship_pos, zp_v2(0, 0), "HULL BREACHED");
	}

	add_shockwave(g, at, zp_saturatef(radius / 18.0f));
}

static void detonate_mine(zp_game* g, zp_mine* m)
{
	m->alive = false;
	audio_emit(g, ZP_SFX_EXPLODE_SMALL, zp_rng_range(&g->rng, 0.7f, 0.85f), 1.0f, 0.0f);
	const float s = g->spec.mine_strength;
	blast(g, m->p, 7.0f + 6.5f * s, 14.0f + 22.0f * s, zp_v3(2.6f, 1.3f, 0.3f));
}

/* Whether the field throws off mines and drones, as it does while it flares from a hit. Offline there is no field to do it. */
static bool field_sweeps(const zp_game* g)
{
	return g->mode == ZP_MODE_PLAYING && g->shield_lock <= 0.0f && g->shield_flash > 0.25f;
}

static void update_mines(zp_game* g, float dt)
{
	for (size_t i = 0; i < g->mines.len; ++i)
	{
		zp_mine* m = mine_at(g, i);
		if (!m->alive)
		{
			continue;
		}
		m->phase += dt * (1.0f + (m->fuse > 0 ? 6.0f : 0.0f));

		/* Almost buoyant, so mines hang where they were laid but a well, a blast or the shield can send them somewhere far more interesting. */
		m->v.y -= g->spec.gravity * 0.10f * dt;
		m->v = zp_add2(m->v, zp_mul2(zp_mul2(well_accel(g, m->p), 1.35f), dt));
		m->v = zp_mul2(m->v, 1.0f - zp_damp(0.55f, dt));

		/* A flare throws a mine clear and leaves its fuse alone: the player did not ask for it, so it must only ever help. */
		if (field_sweeps(g))
		{
			const zp_vec2 delta = zp_sub2(m->p, g->ship_pos);
			const float dist = zp_length2(delta);
			if (dist < 4.4f && dist > 1e-3f)
			{
				m->v = zp_add2(m->v, zp_mul2(delta, 90.0f * dt / dist));
				emit(g, m->p, zp_v2(0, 0), 2, zp_v3(0.8f, 2.4f, 3.4f), zp_v3(0.2f, 0.5f, 1.0f), 0.3f, 0.8f, 0.1f, 0.3f,
				     ZP_TAU, 12.0f, false, 0);
			}
		}

		const float speed = zp_length2(m->v);
		if (speed > 34.0f)
		{
			m->v = zp_mul2(m->v, 34.0f / speed);
		}

		zp_vec2 next = zp_add2(m->p, zp_mul2(m->v, dt));
		zp_vec2 n = zp_v2(0, 0);
		float depth = 0;
		if (zp_field_sphere_hit(&g->field, next, 1.4f, &n, &depth))
		{
			next = zp_add2(next, zp_mul2(n, depth + 0.01f));
			const float vn = zp_dot2(m->v, n);
			if (vn < 0)
			{
				m->v = zp_sub2(m->v, zp_mul2(n, vn * 1.5f));
			}
			m->v = zp_mul2(m->v, 0.6f);
		}
		m->p = next;

		if (g->mode != ZP_MODE_PLAYING)
		{
			continue;
		}

		const float d = zp_length2(zp_sub2(g->ship_pos, m->p));
		/* A young mine notices you late and gives you longer to leave. */
		const float arm_at = 10.0f + 7.0f * g->spec.mine_strength;
		const float fuse_len = 1.55f - 0.50f * g->spec.mine_strength;
		if (m->fuse <= 0 && d < arm_at)
		{
			m->fuse = fuse_len;
			audio_emit(g, ZP_SFX_TICK, 1.5f, zp_saturatef(1.0f - d / 40.0f) * 0.8f, 0.0f);
		}
		if (m->fuse > 0)
		{
			const float before = m->fuse;
			m->fuse -= dt;
			/* Beep rate doubles over the fuse so the ear tracks the countdown. */
			const float rate = zp_lerpf(4.0f, 14.0f, 1.0f - zp_saturatef(m->fuse / fuse_len));
			if (floorf(before * rate) != floorf(m->fuse * rate))
			{
				audio_emit(g, ZP_SFX_TICK, 1.7f + (1.0f - m->fuse) * 0.6f, zp_saturatef(1.0f - d / 45.0f) * 0.55f,
				           0.0f);
			}
			if (m->fuse <= 0 || d < 2.8f)
			{
				detonate_mine(g, m);
			}
		}
	}
}

static void update_drones(zp_game* g, float dt)
{
	const float ds = g->spec.drone_strength;
	const float sight_range = 70.0f + 40.0f * ds;
	for (size_t i = 0; i < g->drones.len; ++i)
	{
		zp_drone* d = drone_at(g, i);
		if (!d->alive)
		{
			continue;
		}

		const zp_vec2 to_ship = zp_sub2(g->ship_pos, d->p);
		const float dist = zp_length2(to_ship);
		const bool see = g->mode == ZP_MODE_PLAYING && dist < sight_range && g->turret_stun <= 0 &&
		                 line_of_sight(g, d->p, g->ship_pos);
		d->hunting = see;

		zp_vec2 want;
		if (see)
		{
			const zp_vec2 lead = zp_add2(g->ship_pos, zp_mul2(g->ship_vel, 0.30f));
			want = zp_normalize2(zp_sub2(lead, d->p));
		}
		else
		{
			d->wander += dt * 0.8f;
			want = zp_normalize2(zp_sub2(zp_add2(d->home, zp_mul2(zp_from_angle(d->wander), 15.0f)), d->p));
		}

		/* Steer off the rock before touching it. Without this they simply grind along the wall and stop reading as pilots. */
		const float f = zp_field_sample(&g->field, d->p);
		if (f > -11.0f)
		{
			const zp_vec2 gr = zp_field_gradient(&g->field, d->p);
			if (zp_length2(gr) > 1e-4f)
			{
				want = zp_normalize2(
					zp_add2(want, zp_mul2(zp_mul2(zp_normalize2(gr), -1.0f), 2.4f * zp_saturatef(1.0f + f / 11.0f))));
			}
		}

		const float acc = see ? (28.0f + 26.0f * ds) : 17.0f;
		d->v = zp_add2(d->v, zp_mul2(want, acc * dt));
		d->v = zp_add2(d->v, zp_mul2(zp_mul2(well_accel(g, d->p), 0.85f), dt)); /* easily dragged into the rock */
		d->v = zp_mul2(d->v, 1.0f - zp_damp(see ? 1.0f : 1.9f, dt));
		const float max_speed = see ? (24.0f + 19.0f * ds) : 15.0f;
		const float sp = zp_length2(d->v);
		if (sp > max_speed)
		{
			d->v = zp_mul2(d->v, max_speed / sp);
		}
		d->thrust = zp_lerpf(d->thrust, zp_saturatef(sp / max_speed), zp_damp(6.0f, dt));
		if (sp > 0.5f)
		{
			d->ang = atan2f(d->v.y, d->v.x) - ZP_PI * 0.5f;
		}

		zp_vec2 next = zp_add2(d->p, zp_mul2(d->v, dt));
		zp_vec2 n = zp_v2(0, 0);
		float depth = 0;
		if (zp_field_sphere_hit(&g->field, next, 1.5f, &n, &depth))
		{
			next = zp_add2(next, zp_mul2(n, depth + 0.01f));
			const float vn = zp_dot2(d->v, n);
			if (vn < 0)
			{
				d->hp -= zp_saturatef(-vn / 26.0f) * 2.2f; /* a well can smear them */
				d->v = zp_sub2(d->v, zp_mul2(n, vn * 1.2f));
			}
			d->v = zp_mul2(d->v, 0.7f);
		}
		d->p = next;

		if (g->mode != ZP_MODE_PLAYING)
		{
			continue;
		}

		/* Field contact: a hard swat, and it kills. */
		if (field_sweeps(g) && dist < 4.2f)
		{
			d->hp -= dt * 9.0f;
			if (dist > 1e-3f)
			{
				d->v = zp_sub2(d->v, zp_mul2(zp_normalize2(to_ship), 70.0f * dt));
			}
		}
		else if (dist < kShipRadius + 1.8f && g->invuln <= 0)
		{
			d->hp = 0;
			const float through = field_absorb(g, 8.0f + 13.0f * ds, d->p);
			hull_hit(g, through, d->p, zp_v2(0, 0), "HULL BREACHED");
			zp_world_apply_impulse(&g->world, g->ship_body, zp_mul2(zp_normalize2(d->v), 22.0f), g->ship_pos);
		}

		if (d->hp <= 0)
		{
			d->alive = false;
			explode(g, d->p, 1.3f, zp_v3(2.6f, 0.8f, 0.5f), false);
			audio_emit(g, ZP_SFX_EXPLODE_SMALL, zp_rng_range(&g->rng, 1.0f, 1.2f), 1.0f, 0.0f);
		}
	}
}

static void kill_well(zp_game* g, zp_well* w)
{
	w->alive = false;
	audio_emit(g, ZP_SFX_EXPLODE_BIG, w->strength > 0 ? 1.15f : 0.95f, 1.0f, 0.0f);
	g->flash = zp_maxf(g->flash, 0.6f);
	g->flash_col = w->strength > 0 ? zp_v3(0.7f, 0.65f, 1.0f) : zp_v3(0.6f, 1.0f, 1.0f);
	/* Collapsing the emitter dumps the whole field back out as one blast. */
	blast(g, w->pos, w->radius * 0.42f, 26.0f, zp_v3(1.6f, 1.2f, 3.0f));
	message(g, w->strength > 0 ? "SINGULARITY COLLAPSED" : "REPULSOR COLLAPSED", 2.0f);
}

static void update_particles(zp_game* g, float dt)
{
	for (size_t i = 0; i < g->part_count;)
	{
		zp_particle* p = &g->parts[i];
		p->life -= dt;
		if (p->life <= 0)
		{
			g->parts[i] = g->parts[g->part_count - 1];
			--g->part_count;
			continue;
		}
		p->v.y -= g->spec.gravity * p->gravity * dt;
		p->v = zp_add2(p->v, zp_mul2(zp_mul2(well_accel(g, p->p), 0.8f), dt));
		p->v = zp_mul2(p->v, 1.0f - zp_damp(p->drag, dt));
		zp_vec2 next = zp_add2(p->p, zp_mul2(p->v, dt));
		if (p->collide && zp_field_solid(&g->field, next))
		{
			const zp_vec2 gr = zp_field_gradient(&g->field, next);
			if (zp_length2(gr) > 1e-4f)
			{
				const zp_vec2 n = zp_mul2(zp_normalize2(gr), -1.0f);
				p->v = zp_mul2(zp_sub2(p->v, zp_mul2(n, 2.0f * zp_dot2(p->v, n))), 0.45f);
				p->life *= 0.7f;
				next = zp_add2(p->p, zp_mul2(p->v, dt));
			}
		}
		p->p = next;
		++i;
	}

	for (size_t i = 0; i < g->shard_count;)
	{
		zp_shard* s = &g->shards[i];
		s->life -= dt;
		if (s->life <= 0)
		{
			g->shards[i] = g->shards[g->shard_count - 1];
			--g->shard_count;
			continue;
		}
		s->v.y -= g->spec.gravity * 0.55f * dt;
		s->v = zp_add2(s->v, zp_mul2(zp_mul2(well_accel(g, s->p), 0.9f), dt));
		s->v = zp_mul2(s->v, 1.0f - zp_damp(0.35f, dt));
		zp_vec2 next = zp_add2(s->p, zp_mul2(s->v, dt));
		if (zp_field_solid(&g->field, next))
		{
			const zp_vec2 gr = zp_field_gradient(&g->field, next);
			if (zp_length2(gr) > 1e-4f)
			{
				const zp_vec2 n = zp_mul2(zp_normalize2(gr), -1.0f);
				s->v = zp_mul2(zp_sub2(s->v, zp_mul2(n, 2.0f * zp_dot2(s->v, n))), 0.5f);
				next = zp_add2(s->p, zp_mul2(s->v, dt));
			}
		}
		s->p = next;
		s->q = zp_quat_mul(zp_quat_from_axis_angle(s->axis, s->spin * dt), s->q);
		++i;
	}

	g->shake = zp_maxf(0.0f, g->shake - dt * 1.6f);
	g->flash = zp_maxf(0.0f, g->flash - dt * 2.2f);
	for (int32_t i = 0; i < ZP_SHOCKS; ++i)
	{
		zp_shock* s = &g->shocks[i];
		if (s->strength > 0)
		{
			s->t += dt;
			if (s->t > 1.1f)
			{
				s->strength = 0;
			}
		}
	}
}

static void update_camera(zp_game* g, float dt, float real_dt)
{
	(void)dt;
	zp_vec2 look = zp_add2(g->ship_pos, zp_mul2(g->ship_vel, 0.20f));
	if (g->pod_attached)
	{
		look = zp_lerp2(look, zp_mul2(zp_add2(g->ship_pos, g->pod_pos), 0.5f), 0.35f);
	}

	const float speed = zp_length2(g->ship_vel);
	float target = 46.0f + speed * 0.26f + (g->pod_attached ? 6.0f : 0.0f) + g->meltdown_vis * 8.0f;
	if (g->slow_mo)
	{
		target -= 6.0f;
	}
	g->cam_dist = zp_lerpf(g->cam_dist, target, zp_damp(2.5f, real_dt));

	const float half_h = ZP_VIEW_SLOPE * g->cam_dist;
	const float half_w = half_h * aspect(g);
	const zp_vec2 lo = g->field.min;
	const zp_vec2 hi = g->field.max;
	if (hi.x - lo.x > half_w * 2)
	{
		look.x = zp_clampf(look.x, lo.x + half_w, hi.x - half_w);
	}
	look.y = zp_clampf(look.y, lo.y + half_h, g->field.escape_y + half_h * 0.9f);

	g->cam_pos = zp_lerp2(g->cam_pos, look, zp_damp(7.0f, real_dt));
}

static void kill_ship(zp_game* g, const char* reason)
{
	if (g->mode != ZP_MODE_PLAYING)
	{
		return;
	}
	g->fail_reason = reason;
	g->run.lost = true;
	g->mode = ZP_MODE_DYING;
	g->mode_time = 0;
	release_orb(g);
	g->thrust_vis = 0;
	g->retro_vis = 0;
	explode(g, g->ship_pos, 2.0f, zp_v3(2.6f, 1.6f, 3.2f), true);
	add_shockwave(g, g->ship_pos, 1.0f);
	g->flash = 0.8f;
	g->flash_col = zp_v3(0.7f, 0.85f, 1.0f);
	audio_emit(g, ZP_SFX_EXPLODE_BIG, 0.9f, 1.0f, 0.0f);
}

/* The field takes what it can of a shot, a blast or a ram, and returns what gets past it. Offline, it takes nothing. */
static float field_absorb(zp_game* g, float cost, zp_vec2 at)
{
	if (g->mode != ZP_MODE_PLAYING || g->invuln > 0 || cost <= 0)
	{
		return 0.0f;
	}
	const float taken = g->shield_lock > 0.0f ? 0.0f : zp_minf(cost, g->shield);
	if (taken <= 0.0f)
	{
		return cost;
	}
	g->shield -= taken;
	g->shield_flash = 1.0f;
	g->shield_pause = zp_maxf(g->shield_pause, 0.30f);
	g->shake = zp_maxf(g->shake, zp_saturatef(taken / 60.0f));
	audio_emit(g, ZP_SFX_SHIELD_HIT, zp_rng_range(&g->rng, 0.8f, 1.15f), zp_saturatef(0.4f + taken / 60.0f), 0.0f);
	emit(g, at, zp_v2(0, 0), (int32_t)zp_clampf(taken * 0.5f, 6.0f, 24.0f), zp_v3(0.7f, 2.2f, 3.2f),
	     zp_v3(0.1f, 0.35f, 0.9f), 0.35f, 1.3f, 0.12f, 0.45f, ZP_TAU, 18.0f, false, 0);
	return cost - taken;
}

/* The only route damage takes to the ship: rock, props and the orb where they were touched, and what got past the field of anything else. */
static void hull_hit(zp_game* g, float damage, zp_vec2 at, zp_vec2 away, const char* reason)
{
	if (g->mode != ZP_MODE_PLAYING || g->invuln > 0 || damage <= 0)
	{
		return;
	}
	const bool hard = damage > kHardHit;
	const int32_t before = (int32_t)ceilf(g->hull);
	g->hull = zp_maxf(0.0f, g->hull - damage);
	emit(g, at, zp_mul2(away, 12.0f), (int32_t)zp_clampf(damage, 8.0f, 40.0f), zp_v3(3.2f, 1.9f, 0.8f),
	     zp_v3(0.9f, 0.2f, 0.05f), 0.3f, 1.1f, 0.15f, 0.6f, 1.8f, 20.0f, true, 0);
	audio_emit(g, ZP_SFX_HULL_HIT, zp_rng_range(&g->rng, 0.75f, 0.95f), zp_saturatef(0.55f + damage / 50.0f), 0.0f);
	g->shake = zp_maxf(g->shake, zp_saturatef(0.25f + damage / 45.0f));
	if (g->hull <= 0.0f)
	{
		kill_ship(g, reason);
		return;
	}

	char buf[64];
	const int32_t lost = zp_maxi(1, before - (int32_t)ceilf(g->hull));
	/* A heavy knock takes the emitter offline. Those seconds are the tensest in the game, and the player generated them. */
	if (hard)
	{
		g->shield_lock = kLockout;
		g->flash = zp_maxf(g->flash, 0.45f);
		g->flash_col = zp_v3(1.2f, 0.55f, 0.25f);
		audio_emit(g, ZP_SFX_ALARM, 0.7f, 0.7f, 0.0f);
		snprintf(buf, sizeof buf, "HULL -%d%%   FIELD OFFLINE", (int)lost);
	}
	else
	{
		g->shield_pause = zp_maxf(g->shield_pause, 0.30f);
		snprintf(buf, sizeof buf, "HULL -%d%%", (int)lost);
	}
	message(g, buf, 1.6f);
}

static void add_shockwave(zp_game* g, zp_vec2 world, float strength)
{
	int32_t best = 0;
	for (int32_t i = 1; i < ZP_SHOCKS; ++i)
	{
		if (g->shocks[i].strength < g->shocks[best].strength)
		{
			best = i;
		}
	}
	g->shocks[best].world = world;
	g->shocks[best].t = 0;
	g->shocks[best].strength = strength;
}

static void emit(zp_game* g, zp_vec2 p, zp_vec2 v, int32_t count, zp_vec3 c0, zp_vec3 c1, float size_min,
                 float size_max, float life_min, float life_max, float spread, float speed, bool collide, int32_t type)
{
	for (int32_t i = 0; i < count; ++i)
	{
		if (g->part_count >= ZP_MAX_PARTICLES)
		{
			return;
		}
		zp_particle q = particle_defaults();
		const float a = zp_rng_signed1(&g->rng) * spread * 0.5f;
		const zp_vec2 dir = zp_length2(v) > 1e-3f ? zp_rotate2(zp_normalize2(v), a) : zp_rng_unit_vec(&g->rng);
		q.p = zp_add2(p, zp_mul2(zp_rng_in_disc(&g->rng), 0.6f));
		q.v = zp_add2(zp_mul2(v, 0.35f), zp_mul2(dir, speed * zp_rng_range(&g->rng, 0.35f, 1.35f)));
		q.max_life = zp_rng_range(&g->rng, life_min, life_max);
		q.life = q.max_life;
		q.size = zp_rng_range(&g->rng, size_min, size_max);
		q.growth = 1.1f;
		q.col0 = c0;
		q.col1 = c1;
		q.drag = 1.8f;
		q.gravity = 0.25f;
		q.collide = collide;
		q.z = zp_rng_range(&g->rng, -1.0f, 1.0f);
		q.stretch = 0.4f;
		q.type = type;
		g->parts[g->part_count++] = q;
	}
}

static void explode(zp_game* g, zp_vec2 p, float scale, zp_vec3 col, bool big)
{
	emit(g, p, zp_v2(0, 0), (int32_t)(60 * scale), zp_mul3(col, 1.6f), zp_v3(0.6f, 0.1f, 0.05f), 0.6f * scale,
	     2.6f * scale, 0.25f, 1.0f, ZP_TAU, 30.0f * scale, true, 0);
	emit(g, p, zp_v2(0, 0), (int32_t)(18 * scale), zp_v3(3.0f, 2.6f, 2.2f), col, 0.4f * scale, 1.2f * scale, 0.1f, 0.4f,
	     ZP_TAU, 55.0f * scale, false, 0);

	/* Ring puff. */
	for (int32_t i = 0; i < (int32_t)(3 * scale); ++i)
	{
		if (g->part_count >= ZP_MAX_PARTICLES)
		{
			break;
		}
		zp_particle q = particle_defaults();
		q.p = p;
		q.v = zp_v2(0, 0);
		q.max_life = zp_rng_range(&g->rng, 0.35f, 0.7f);
		q.life = q.max_life;
		q.size = 2.0f * scale;
		q.growth = 14.0f * scale;
		q.col0 = zp_mul3(col, 2.0f);
		q.col1 = zp_mul3(col, 0.2f);
		q.drag = 3.0f;
		q.gravity = 0;
		q.collide = false;
		q.type = 1;
		q.z = 0;
		g->parts[g->part_count++] = q;
	}

	const int32_t shard_count = (int32_t)(14 * scale);
	for (int32_t i = 0; i < shard_count; ++i)
	{
		if (g->shard_count >= ZP_MAX_SHARDS)
		{
			break;
		}
		zp_shard s;
		memset(&s, 0, sizeof s);
		s.q = zp_v4(0, 0, 0, 1);
		s.axis = zp_v3(0, 0, 1);
		s.spin = 1;
		s.max_life = 1;
		s.size = 1;
		s.p = zp_add2(p, zp_mul2(zp_rng_in_disc(&g->rng), scale));
		const zp_vec2 dir = zp_rng_unit_vec(&g->rng);
		const float speed = zp_rng_range(&g->rng, 8.0f, 40.0f);
		s.v = zp_mul2(zp_mul2(dir, speed), scale);
		/* The axis's components are drawn right to left, as MSVC evaluates a constructor's arguments. */
		const float az = zp_rng_signed1(&g->rng) + 0.4f;
		const float ay = zp_rng_signed1(&g->rng);
		const float ax = zp_rng_signed1(&g->rng);
		s.axis = zp_normalize3(zp_v3(ax, ay, az));
		s.spin = zp_rng_range(&g->rng, -9.0f, 9.0f);
		s.max_life = zp_rng_range(&g->rng, 0.9f, 2.4f);
		s.life = s.max_life;
		s.size = zp_rng_range(&g->rng, 0.35f, 1.1f) * scale;
		s.col = zp_mul3(col, zp_rng_range(&g->rng, 0.5f, 1.3f));
		g->shards[g->shard_count++] = s;
	}

	if (big)
	{
		g->shake = zp_maxf(g->shake, 1.2f * scale);
		add_shockwave(g, p, 0.8f * scale);
	}
	else
	{
		g->shake = zp_maxf(g->shake, 0.35f * scale);
	}
}

/* The game's own accessors for the HUD: the rubric as it stands, and the objective line. */
int32_t zp_game_live_score(const zp_game* g)
{
	return live_score(g);
}

const char* zp_game_objective(const zp_game* g)
{
	return objective(g);
}
