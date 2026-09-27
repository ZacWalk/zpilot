/* zpilot - the frame: what the screen shows and where it is drawn. The shapes, colours and positions are the game's own; the draw list
   is libdesktop's. */
#include "font.h"
#include "game.h"

#include <stdio.h>
#include <string.h>

/* The colours the frame is inked in. The hex values are the game's; zp_hex snaps them to the palette grid. */
static zp_vec4 ink_edge(void)
{
	return zp_hex(0x99F4FF, 1.0f);
}

static zp_vec4 ink_edge_hot(void)
{
	return zp_hex(0xFF7733, 1.0f);
}

static zp_vec4 ink_cyan(void)
{
	return zp_hex(0x77DDFF, 1.0f);
}

static zp_vec4 ink_warm(void)
{
	return zp_hex(0xFFAA44, 1.0f);
}

static zp_vec4 ink_red(void)
{
	return zp_hex(0xFF5566, 1.0f);
}

static zp_vec4 ink_green(void)
{
	return zp_hex(0x66EE99, 1.0f);
}

static zp_vec4 ink_violet(void)
{
	return zp_hex(0xCC88FF, 1.0f);
}

static zp_vec4 ink_gold(void)
{
	return zp_hex(0xFFDD55, 1.0f);
}

static zp_vec4 ink_white(void)
{
	return zp_hex(0xFFFFFF, 1.0f);
}

/* The boundary is the collision line: one bright ink, one constant width. */
static const float kEdgeWidth = 0.54f;
/* A particle smaller than this on screen is one square block. */
static const float kBlockPx = 7.0f;
/* Lines either side of a title raster bar's centre. */
static const int32_t kBarLines = 12;
/* How fast the star map's sky drifts by at most, in world units a second. */
static const float kMapDrift = 3.0f;
/* The screens are laid out at 1600x900 and grow with the height. Below these they shrink to fit: the height the manual needs, and the
   width the star map needs for its longest names across their cards. Never below kUiMinScale, under which the strokes are too thin to read. */
static const float kUiFitHeight = 780.0f;
static const float kUiFitWidth = 1280.0f;
static const float kUiMinScale = 0.5f;

static float ui_scale(float w, float h)
{
	return zp_maxf(kUiMinScale, zp_minf(zp_minf(zp_maxf(1.0f, h / 900.0f), h / kUiFitHeight), w / kUiFitWidth));
}

static float up_angle_offset(void)
{
	return ZP_PI * 0.5f;
}

static zp_vec2 up_from_angle(float a)
{
	return zp_from_angle(a + up_angle_offset());
}

static float face_wall(zp_vec2 n)
{
	return atan2f(n.y, n.x) - ZP_PI * 0.5f;
}

static zp_vec3 cross3(zp_vec3 a, zp_vec3 b)
{
	return zp_v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

/* Rotates v by the unit quaternion q. */
static zp_vec3 rotate_quat(zp_vec4 q, zp_vec3 v)
{
	const zp_vec3 u = zp_v3(q.x, q.y, q.z);
	const zp_vec3 t = zp_mul3(cross3(u, v), 2.0f);
	return zp_add3(zp_add3(v, zp_mul3(t, q.w)), cross3(u, t));
}

/* A four pointed star, for sparks that are meant to read as hot. */
static void spark(zp_renderer* r, zp_vec2 p, float size, float angle, zp_vec4 colour)
{
	zp_vec2 pts[8];
	for (int32_t i = 0; i < 8; ++i)
	{
		const float rad = (i & 1) ? size * 0.28f : size;
		pts[i] = zp_add2(p, zp_mul2(zp_from_angle(angle + ZP_TAU * (float)i / 8.0f), rad));
	}
	zp_renderer_poly(r, pts, 8, zp_fill_solid(colour), zp_v4(0, 0, 0, 0), 0, false);
}

static void dashed_ring(zp_renderer* r, zp_vec2 c, float radius, int32_t segments, int32_t skip_every, float phase,
                        float width_px, zp_vec4 colour)
{
	for (int32_t i = 0; i < segments; ++i)
	{
		if ((i % skip_every) == 0)
		{
			continue;
		}
		const float a0 = ZP_TAU * (float)i / (float)segments + phase;
		const float a1 = ZP_TAU * (float)(i + 1) / (float)segments + phase;
		zp_renderer_line(r, zp_add2(c, zp_mul2(zp_from_angle(a0), radius)),
		                 zp_add2(c, zp_mul2(zp_from_angle(a1), radius)), width_px, colour);
	}
}

static zp_look plain_look(const zp_game* g)
{
	zp_look l;
	l.accent = zp_v4(1, 1, 1, 1);
	l.flash = 0;
	l.alpha = 1;
	l.rock = zp_v4(g->terrain.stone.x, g->terrain.stone.y, g->terrain.stone.z, 1.0f);
	return l;
}

static bool near_point(const zp_game* g, zp_vec2 p, float reach)
{
	return zp_renderer_visible(&g->r, p, p, reach);
}

static void render_effects(zp_game* g);
static void render_hud(zp_game* g);
static void render_title(zp_game* g);
static void render_results(zp_game* g);
static void render_grid(zp_game* g);

/* The game's own accessors for the HUD: the rubric as it stands, and the objective line. */
int32_t zp_game_live_score(const zp_game* g);
const char* zp_game_objective(const zp_game* g);

/* The lamps one picture gathers, in the draw's own storage: gathering reads the game and writes nothing of it. */
typedef struct zp_lamp_set
{
	zp_lamp lamps[ZP_MAX_LAMPS];
	size_t count;
} zp_lamp_set;

static void add_lamp(const zp_game* g, zp_lamp_set* set, zp_vec2 p, float radius, zp_vec3 col)
{
	if (!zp_renderer_visible(&g->r, p, p, radius))
	{
		return;
	}
	if (set->count >= ZP_MAX_LAMPS)
	{
		return;
	}
	zp_lamp* l = &set->lamps[set->count++];
	l->pos = p;
	l->radius = radius;
	l->colour = col;
}

static float lamp_strength(const zp_lamp* l)
{
	return zp_maxf(l->colour.x, zp_maxf(l->colour.y, l->colour.z));
}

/* There are no fixtures in a mine shaft. Every lamp in the frame belongs to something the player owns, wants or has just set off,
   which is why an explosion floods the walls and a dead planet is dark. */
static void gather_lights(const zp_game* g, zp_lamp_set* set)
{
	set->count = 0;
	if (g->mode == ZP_MODE_GRID || g->mode == ZP_MODE_TITLE)
	{
		return;
	}

	for (int32_t i = 0; i < ZP_SHOCKS; ++i)
	{
		const zp_shock* s = &g->shocks[i];
		if (s->strength <= 0)
		{
			continue;
		}
		const float k = zp_saturatef(1.0f - s->t / 1.1f);
		add_lamp(g, set, s->world, 34.0f + s->t * 60.0f, zp_mul3(zp_v3(3.2f, 1.5f, 0.55f), k * k * s->strength * 2.4f));
	}

	if (g->mode != ZP_MODE_DYING)
	{
		const zp_vec2 plume = zp_sub2(g->ship_pos, zp_mul2(up_from_angle(g->ship_ang), 1.7f));
		add_lamp(g, set, plume, 15.0f + g->thrust_vis * 26.0f,
		         zp_mul3(zp_v3(0.26f, 0.55f, 1.05f), 0.35f + g->thrust_vis * 1.8f));
		if (g->shield_vis > 0.01f)
		{
			add_lamp(g, set, g->ship_pos, 19.0f, zp_mul3(zp_v3(0.30f, 1.00f, 1.75f), g->shield_vis * 1.1f));
		}
	}

	if (!g->pod_delivered)
	{
		add_lamp(g, set, g->pod_pos, 17.0f, zp_mul3(zp_v3(0.80f, 0.28f, 1.15f), 0.55f + g->tether_tension * 0.8f));
	}

	if (!g->reactor_dead && g->spec.reactor_hits > 0)
	{
		const float dmg = (float)g->reactor_hits / (float)g->spec.reactor_hits;
		add_lamp(g, set, g->reactor_pos, 38.0f + dmg * 14.0f,
		         zp_mul3(zp_v3(1.50f, 0.70f, 0.20f), 0.85f + dmg * 1.6f + 0.15f * sinf(g->time * 4.0f)));
	}

	for (size_t i = 0; i < g->wells.len; ++i)
	{
		const zp_well* w = &((const zp_well*)g->wells.p)[i];
		if (!w->alive)
		{
			continue;
		}
		const zp_vec3 col = w->strength > 0 ? zp_v3(0.55f, 0.40f, 1.60f) : zp_v3(0.25f, 1.35f, 1.15f);
		add_lamp(g, set, w->pos, w->radius * 0.85f, zp_mul3(col, 0.30f + w->flare));
	}

	for (size_t i = 0; i < g->mines.len; ++i)
	{
		const zp_mine* m = &((const zp_mine*)g->mines.p)[i];
		if (!m->alive || m->fuse <= 0)
		{
			continue;
		}
		const float beat = fmodf(m->phase, 1.0f) > 0.42f ? 1.0f : 0.1f;
		add_lamp(g, set, m->p, 17.0f, zp_mul3(zp_v3(2.20f, 1.60f, 1.10f), beat));
	}

	for (size_t i = 0; i < g->props.len; ++i)
	{
		const zp_prop* p = &((const zp_prop*)g->props.p)[i];
		if (!p->alive || p->fuse < 0 || !zp_world_valid(&g->world, p->body))
		{
			continue;
		}
		add_lamp(g, set, zp_world_body_c(&g->world, p->body)->pos, 16.0f, zp_v3(2.40f, 1.00f, 0.25f));
	}

	for (size_t i = 0; i < g->relics.len; ++i)
	{
		const zp_relic* rl = &((const zp_relic*)g->relics.p)[i];
		if (rl->taken)
		{
			continue;
		}
		add_lamp(g, set, rl->p, 12.0f,
		         zp_mul3(zp_v3(0.95f, 0.72f, 0.22f), 0.5f + 0.15f * sinf(g->time * 3.4f + rl->phase)));
	}

	for (size_t i = 0; i < g->fuel_cells.len; ++i)
	{
		const zp_fuel_cell* fc = &((const zp_fuel_cell*)g->fuel_cells.p)[i];
		if (!fc->alive)
		{
			continue;
		}
		add_lamp(g, set, fc->p, 11.0f,
		         zp_mul3(zp_v3(0.12f, 0.80f, 0.46f), 0.5f + 0.2f * sinf(g->time * 3.0f + fc->phase)));
	}

	/* The budget is small on purpose: a scene lit by everything is lit by nothing, so beyond it the brightest win. Brightest first,
	   too, as the bore only pools the first few. A stable insertion sort: equal lamps keep the order they were gathered in. */
	for (size_t i = 1; i < set->count; ++i)
	{
		const zp_lamp item = set->lamps[i];
		size_t j = i;
		while (j > 0 && lamp_strength(&set->lamps[j - 1]) < lamp_strength(&item))
		{
			set->lamps[j] = set->lamps[j - 1];
			--j;
		}
		set->lamps[j] = item;
	}
	if (set->count > ZP_MAX_LIGHTS)
	{
		set->count = ZP_MAX_LIGHTS;
	}
}

/* On a blackout planet only the ship's own light reaches the rock. Lamps and blasts are drawn after this, so they still burn through the dark. */
static void render_darkness(zp_game* g)
{
	const bool in_mission = g->mode == ZP_MODE_PLAYING || g->mode == ZP_MODE_DYING || g->mode == ZP_MODE_BRIEFING;
	const float darkness = g->spec.darkness * (in_mission ? 1.0f : 0.0f);
	if (darkness <= 0.0f)
	{
		return;
	}
	const float torch = 62.0f + g->shield_vis * 55.0f + g->thrust_vis * 14.0f;
	const float w = zp_renderer_width(&g->r), h = zp_renderer_height(&g->r);
	const zp_vec2 screen[4] = {zp_v2(0, 0), zp_v2(w, 0), zp_v2(w, h), zp_v2(0, h)};
	zp_renderer_screen_poly(&g->r, screen, 4,
	                        zp_fill_radial(zp_renderer_to_screen(&g->r, g->ship_pos),
	                                       torch * zp_renderer_scale(&g->r) * 0.8f, zp_v4(0, 0, 0.02f, 0.0f),
	                                       zp_v4(0, 0, 0.02f, 0.96f * darkness)),
	                        zp_v4(0, 0, 0, 0), 0, false);
}

static void render_world(zp_game* g)
{
	zp_renderer* r = &g->r;
	const zp_look plain = plain_look(g);

	for (size_t i = 0; i < g->fuel_cells.len; ++i)
	{
		const zp_fuel_cell* fc = &((const zp_fuel_cell*)g->fuel_cells.p)[i];
		if (!fc->alive || !near_point(g, fc->p, 3.0f))
		{
			continue;
		}
		const zp_vec2 n = i < g->field.fuel_normal.len ? ((const zp_vec2*)g->field.fuel_normal.p)[i] : zp_v2(0, 1);
		const float pulse = 0.6f + 0.4f * sinf(g->time * 3.0f + fc->phase);
		zp_look l = plain;
		l.accent = zp_ocs(0.20f + 0.25f * pulse, 0.65f + 0.35f * pulse, 0.40f + 0.2f * pulse, 1.0f);
		zp_draw_figure(r, &g->fuel_figure, fc->p, face_wall(n), zp_v2(1, 1), &l);
		/* Stencilled straight off the originals: a tank that says FUEL needs no legend. */
		zp_draw_glyph_text_world(r, "FUEL", zp_add2(fc->p, zp_mul2(n, 0.35f)), 0.68f, zp_ocs(0.85f, 1.0f, 0.85f, 1.0f),
		                         0.13f, 0.70f);
	}

	/* The cradle the orb was standing in. It stays behind once you lift it, so the chamber still reads as somewhere something was kept. */
	if (near_point(g, g->field.orb_pos, 4.0f))
	{
		zp_draw_figure(r, &g->pedestal_figure, zp_sub2(g->field.orb_pos, zp_mul2(g->field.orb_normal, 1.7f)),
		               face_wall(g->field.orb_normal), zp_v2(1, 1), &plain);
	}

	for (size_t i = 0; i < g->turrets.len; ++i)
	{
		const zp_turret* t = &((const zp_turret*)g->turrets.p)[i];
		if (!t->alive || !near_point(g, t->pos, 5.0f))
		{
			continue;
		}
		const bool stunned = g->turret_stun > 0;
		const float beat = 0.7f + 0.3f * sinf(g->time * (stunned ? 3.0f : 7.0f) + t->pos.x);
		zp_look l = plain;
		l.accent = stunned ? zp_ocs(0.25f * beat, 0.45f * beat, 1.0f * beat, 1.0f)
		                   : zp_ocs(1.0f * beat, 0.25f * beat, 0.3f * beat, 1.0f);
		zp_draw_figure(r, &g->turret_barrel, t->pos, t->aim - ZP_PI * 0.5f, zp_v2(1, 1), &l);
		zp_draw_figure(r, &g->turret_base, t->pos, t->base_angle - ZP_PI * 0.5f, zp_v2(1, 1), &l);
	}

	/* Gravity wells. The emitter is drab on purpose: the field drawn round it is what the player actually has to read. */
	for (size_t i = 0; i < g->wells.len; ++i)
	{
		const zp_well* w = &((const zp_well*)g->wells.p)[i];
		if (!w->alive || !near_point(g, w->pos, w->radius))
		{
			continue;
		}
		const bool pull = w->strength > 0;
		const float spin = g->time * (pull ? 1.6f : -1.2f);
		const zp_vec3 tint = pull ? zp_v3(0.55f, 0.45f, 1.0f) : zp_v3(0.3f, 1.0f, 0.9f);
		zp_renderer_glow(r, w->pos, 4.0f + w->flare * 3.0f + sinf(g->time * 6.0f) * 0.4f,
		                 zp_ocs3(tint, 0.45f + 0.3f * w->flare));
		zp_draw_figure(r, &g->well_ring, w->pos, spin, zp_v2(1, 1), &plain);
		const float pulse = 1.0f + 0.22f * sinf(g->time * 5.0f) + w->flare * 0.5f;
		zp_look l = plain;
		l.accent = zp_ocs3(zp_mul3(tint, 0.8f + 0.2f * w->flare), 1.0f);
		zp_draw_figure(r, &g->well_core, w->pos, -spin * 1.7f, zp_v2(pulse, pulse), &l);
	}

	/* Drift mines: a slow amber heartbeat, then a hard white strobe on the fuse. */
	for (size_t i = 0; i < g->mines.len; ++i)
	{
		const zp_mine* m = &((const zp_mine*)g->mines.p)[i];
		if (!m->alive || !near_point(g, m->p, 3.0f))
		{
			continue;
		}
		const bool lit = m->fuse > 0;
		const float beat = lit ? (fmodf(m->phase, 1.0f) > 0.42f ? 1.0f : 0.05f) : 0.35f + 0.3f * sinf(m->phase * 2.0f);
		const zp_vec3 hot = lit ? zp_v3(1.0f, 0.95f, 0.85f) : zp_v3(1.0f, 0.62f, 0.15f);
		zp_renderer_glow(r, m->p, 1.6f + beat * 1.4f, zp_ocs3(hot, 0.35f + 0.4f * beat));
		zp_look l = plain;
		l.accent = zp_ocs3(zp_mul3(hot, 0.35f + 0.65f * beat), 1.0f);
		zp_draw_figure(r, &g->mine_figure, m->p, m->phase * 0.3f + m->spin, zp_v2(1, 1), &l);
	}

	for (size_t i = 0; i < g->drones.len; ++i)
	{
		const zp_drone* d = &((const zp_drone*)g->drones.p)[i];
		if (!d->alive || !near_point(g, d->p, 3.0f))
		{
			continue;
		}
		const float eye = d->hunting ? 0.75f + 0.25f * sinf(g->time * 14.0f) : 0.35f;
		zp_look l = plain;
		l.accent = zp_ocs(1.0f * eye, 0.35f * eye, 0.25f * eye, 1.0f);
		zp_draw_figure(r, &g->drone_figure, d->p, d->ang, zp_v2(1, 1), &l);
	}

	/* Physics props. Every planet has exactly one authored set piece; it is the thing the player is meant to remember, so it is lit to be noticed. */
	for (size_t i = 0; i < g->props.len; ++i)
	{
		const zp_prop* p = &((const zp_prop*)g->props.p)[i];
		if (!p->alive || !zp_world_valid(&g->world, p->body))
		{
			continue;
		}
		const zp_body* b = zp_world_body_c(&g->world, p->body);
		if (!near_point(g, b->pos, b->shape.bound + 1.0f))
		{
			continue;
		}
		zp_look l = plain;
		l.flash = zp_saturatef(p->flash * 0.7f +
		                       (p->signature ? 0.10f + 0.08f * sinf(g->time * 2.2f + b->pos.x) : 0.0f));
		if (p->kind == ZP_PROP_TANK)
		{
			const float lit = 0.55f + 0.25f * sinf(g->time * 3.0f + b->pos.x) + p->flash + (p->fuse >= 0 ? 0.6f : 0.0f);
			l.accent = zp_ocs(1.0f, 0.35f + 0.35f * zp_saturatef(lit), 0.08f + 0.3f * zp_saturatef(lit - 0.6f), 1.0f);
			if (p->fuse >= 0)
			{
				zp_renderer_glow(r, b->pos, p->radius * 2.6f, zp_ocs(1.0f, 0.55f, 0.15f, 0.55f));
			}
			zp_draw_figure(r, &g->tank_figure, b->pos, b->ang, zp_v2(p->radius, p->radius), &l);
		}
		else if (p->kind == ZP_PROP_BOULDER)
		{
			zp_draw_figure(r, &g->boulder_figure, b->pos, b->ang, zp_v2(p->radius, p->radius), &l);
		}
		else if (p->kind == ZP_PROP_CRATE)
		{
			zp_draw_figure(r, &g->crate_figure, b->pos, b->ang, zp_v2(p->half_w, p->half_h), &l);
		}
		else
		{
			zp_draw_figure(r, &g->slab_figure, b->pos, b->ang, zp_v2(p->half_w, p->half_h), &l);
		}
	}

	/* Relics turn like a coin on its edge. */
	for (size_t i = 0; i < g->relics.len; ++i)
	{
		const zp_relic* rl = &((const zp_relic*)g->relics.p)[i];
		if (rl->taken || !near_point(g, rl->p, 4.0f))
		{
			continue;
		}
		const zp_vec2 n = i < g->field.relic_normal.len ? ((const zp_vec2*)g->field.relic_normal.p)[i] : zp_v2(0, 1);
		const float pulse = 0.7f + 0.3f * sinf(g->time * 3.4f + rl->phase);
		zp_renderer_glow(r, rl->p, 2.4f + sinf(g->time * 4.0f + rl->phase) * 0.4f, zp_ocs(1.0f, 0.8f, 0.3f, 0.45f));
		zp_look l = plain;
		l.accent = zp_ocs(1.0f * pulse, 0.78f * pulse, 0.22f * pulse, 1.0f);
		zp_draw_figure(r, &g->relic_figure, rl->p, face_wall(n), zp_v2(zp_maxf(0.12f, fabsf(cosf(rl->phase))), 1.0f),
		               &l);
	}

	/* Factory: the housing is bolted to the wall, only the core turns. */
	if (!g->reactor_dead && g->spec.reactor_hits > 0 && near_point(g, g->reactor_pos, 8.0f))
	{
		const float dmg = (float)g->reactor_hits / (float)g->spec.reactor_hits;
		zp_look house = plain;
		house.flash = dmg * 0.25f;
		zp_draw_figure(r, &g->factory_figure, g->reactor_pos, face_wall(g->field.reactor_normal), zp_v2(1, 1), &house);
		const float pulse = 1.0f + 0.18f * sinf(g->time * (3.0f + dmg * 9.0f));
		zp_look core = plain;
		core.accent = zp_ocs(1.0f, 0.62f - dmg * 0.35f, 0.18f, 1.0f);
		zp_draw_figure(r, &g->factory_core, zp_add2(g->reactor_pos, zp_mul2(g->field.reactor_normal, 0.6f)),
		               -g->time * 0.35f, zp_v2(pulse, pulse), &core);
	}

	if ((!g->pod_delivered || g->pod_attached) && near_point(g, g->pod_pos, 3.0f))
	{
		zp_draw_orb(r, g->pod_pos, g->pod_spin, 0.4f + g->tether_tension);
	}

	/* Ship. One hull, rolling slowly about its own long axis so the fins swing round and it reads as a solid object rather than a card. */
	if (g->mode != ZP_MODE_DYING && g->mode != ZP_MODE_TITLE && g->mode != ZP_MODE_GRID)
	{
		zp_look l = plain;
		l.alpha = g->invuln > 0 ? (fmodf(g->time * 12.0f, 1.0f) > 0.45f ? 1.0f : 0.35f) : 1.0f;
		const float buffet = g->meltdown_vis * (0.045f * sinf(g->time * 21.3f) + 0.028f * sinf(g->time * 13.7f));
		zp_draw_ship(r, g->ship_pos, g->ship_ang + buffet, g->time * 0.55f, 1.0f,
		             0.25f + g->thrust_vis * 0.75f + g->retro_vis * 0.4f, &l);
	}
	if (g->mode == ZP_MODE_TITLE)
	{
		/* Hung in front of the slice, so it stands larger than the plane's scale. */
		zp_draw_ship(r, zp_add2(g->cam_pos, zp_v2(0.0f, 7.4f)), sinf(g->time * 0.6f) * 0.25f, g->time * 0.9f, 4.9f,
		             0.6f, &plain);
	}
}

static void render_effects(zp_game* g)
{
	zp_renderer* r = &g->r;
	const float w = zp_renderer_width(r), h = zp_renderer_height(r);

	for (size_t i = 0; i < g->part_count; ++i)
	{
		const zp_particle* p = &g->parts[i];
		const float u = 1.0f - p->life / p->max_life;
		const float alpha = (1.0f - u) * (1.0f - u);
		if (alpha < 0.02f)
		{
			continue;
		}
		const float size = p->size * (1.0f + u * p->growth);
		/* Particles drift a little either side of the plane, so they slide by at slightly different rates. */
		const zp_vec2 s = zp_renderer_to_screen_depth(r, p->p, p->z);
		const float px = size * zp_renderer_scale_at(r, p->z) * 0.8f;
		if (s.x + px < 0 || s.y + px < 0 || s.x - px > w || s.y - px > h)
		{
			continue;
		}
		/* Authored for an additive glow; drawn over the scene instead, they need the extra heat to burn rather than smoulder. */
		const zp_vec4 c = zp_ocs3(zp_xyz4(zp_hot(zp_mul3(zp_lerp3(p->col0, p->col1, u * u), 1.6f), 1.0f)), alpha);
		if (p->type == 1)
		{
			zp_renderer_ring(r, p->p, size, zp_maxf(1.5f, px * 0.10f), zp_with_alpha(c, alpha * 0.8f), 20);
			continue;
		}
		const float stretch = p->stretch * zp_saturatef(zp_length2(p->v) / 45.0f);
		if (stretch > 0.12f && px > 1.5f)
		{
			const zp_vec2 d = zp_normalize2(p->v);
			const zp_vec2 tail = zp_v2(-d.x * size * stretch * 2.6f * zp_renderer_scale(r),
			                           d.y * size * stretch * 2.6f * zp_renderer_scale(r));
			zp_renderer_screen_line(r, zp_add2(s, tail), s, zp_maxf(1.5f, px * 0.7f), c);
		}
		else if (px <= kBlockPx)
		{
			zp_renderer_rect(r, s.x - px * 0.5f, s.y - px * 0.5f, px, px, c);
		}
		else
		{
			zp_vec2 oct[8];
			for (int32_t k = 0; k < 8; ++k)
			{
				oct[k] = zp_add2(s, zp_mul2(zp_from_angle(ZP_TAU * ((float)k + 0.5f) / 8.0f), px * 0.5f));
			}
			zp_renderer_screen_poly(r, oct, 8, zp_fill_solid(c), zp_v4(0, 0, 0, 0), 0, false);
		}
	}

	/* Debris: flat-shaded triangles tumbling in 3D, foreshortened as they turn and lit by how squarely they face the camera. */
	static const zp_vec3 kShard[3] = {{1.0f, 0.0f, 0.0f}, {-0.5f, 0.85f, 0.1f}, {-0.45f, -0.8f, -0.1f}};
	for (size_t i = 0; i < g->shard_count; ++i)
	{
		const zp_shard* s = &g->shards[i];
		const float u = 1.0f - s->life / s->max_life;
		const float size = s->size * (1.0f - u * 0.5f);
		zp_vec2 tri[3];
		for (int32_t k = 0; k < 3; ++k)
		{
			const zp_vec3 v = rotate_quat(s->q, zp_mul3(kShard[k], size));
			tri[k] = zp_add2(s->p, zp_v2(v.x, v.y));
		}
		const float facing = fabsf(rotate_quat(s->q, zp_v3(0, 0, 1)).z);
		zp_renderer_poly(r, tri, 3,
		                 zp_fill_solid(zp_ocs3(zp_xyz4(zp_hot(zp_mul3(s->col, 0.35f + 0.65f * facing), 1.0f)),
		                                       (1.0f - u) * (1.0f - u))),
		                 zp_v4(0, 0, 0, 0), 0, false);
	}

	/* Bullets. Hue says where a shot came from: yours, theirs, or one the field just sent back the way it came. */
	for (size_t i = 0; i < g->bullet_count; ++i)
	{
		const zp_bullet* b = &g->bullets[i];
		if (!zp_renderer_visible(r, b->p, b->p, 2.0f))
		{
			continue;
		}
		const zp_vec4 c = zp_ocs3(zp_hsv(b->hue, 0.72f, 1.0f), 1.0f);
		const zp_vec2 dir = zp_normalize2(b->v);
		zp_renderer_glow(r, b->p, 1.5f, zp_with_alpha(c, 0.55f));
		zp_renderer_line(r, zp_sub2(b->p, zp_mul2(dir, 1.1f)), zp_add2(b->p, zp_mul2(dir, 0.45f)),
		                 zp_maxf(2.0f, 0.36f * zp_renderer_scale(r)), zp_mix(c, ink_white(), 0.55f));
	}

	/* Engine plume core. */
	if (g->thrust_vis > 0.02f && g->mode == ZP_MODE_PLAYING)
	{
		const zp_vec2 up = up_from_angle(g->ship_ang);
		for (int32_t i = 0; i < 4; ++i)
		{
			const float f = (float)i / 3.0f;
			const zp_vec2 p = zp_sub2(g->ship_pos, zp_mul2(up, 1.15f + f * 1.9f * g->thrust_vis));
			const float s = (1.05f - f * 0.62f) * g->thrust_vis;
			const zp_vec3 c = zp_lerp3(zp_v3(1.3f, 1.9f, 2.7f), zp_v3(0.8f, 0.15f, 0.6f), f);
			zp_renderer_glow(r, p, s * 1.6f, zp_hot(c, 0.9f - f * 0.45f));
		}
	}

	/* Shield bubble. Faint enough to ignore until it engages. */
	if (g->shield_vis > 0.01f)
	{
		enum
		{
			kSeg = 22
		};
		zp_vec2 ring[kSeg];
		const float rad = 3.0f + g->shield_vis * 0.5f + sinf(g->time * 9.0f) * 0.12f;
		for (int32_t i = 0; i < kSeg; ++i)
		{
			const float a = ZP_TAU * (float)i / (float)kSeg;
			ring[i] = zp_add2(g->ship_pos,
			                  zp_mul2(zp_from_angle(a), rad * (1.0f + 0.12f * sinf(a * 5.0f + g->time * 7.0f))));
		}
		const float k = zp_saturatef(g->shield_vis);
		zp_renderer_poly(r, ring, kSeg,
		                 zp_fill_radial(g->ship_pos, rad * 1.1f, zp_ocs(0.3f, 0.8f, 1.0f, 0.0f),
		                                zp_ocs(0.35f, 0.85f, 1.0f, 0.30f * k)),
		                 zp_ocs(0.55f, 0.95f, 1.0f, 0.95f * k), 2.0f, false);

		/* The side being pushed flares, so the bubble says which wall is doing it. */
		const float hard = zp_length2(g->shield_push);
		if (hard > 0.03f)
		{
			const zp_vec2 toward = zp_div2(g->shield_push, hard);
			for (int32_t i = 0; i < kSeg; ++i)
			{
				const zp_vec2 a = ring[i], c = ring[(i + 1) % kSeg];
				const zp_vec2 mid = zp_sub2(zp_mul2(zp_add2(a, c), 0.5f), g->ship_pos);
				const float facing = (zp_dot2(zp_normalize2(mid), toward) - 0.35f) / 0.65f;
				if (facing > 0.0f)
				{
					zp_renderer_line(r, a, c, (0.18f + 0.42f * facing * hard) * zp_renderer_scale(r),
					                 zp_ocs(0.75f, 1.0f, 1.0f, zp_saturatef(hard * (0.35f + facing))));
				}
			}
			zp_renderer_glow(r, zp_add2(g->ship_pos, zp_mul2(toward, rad)), 1.2f + 2.2f * hard,
			                 zp_hot(zp_v3(0.4f, 1.3f, 2.2f), 0.75f * hard));
		}
	}

	/* Tether: a short chain of links, so the rope drapes and whips instead of behaving like a stick. */
	if (g->pod_attached && g->rope_link_count > 0)
	{
		zp_vec2 prev = zp_sub2(g->ship_pos, zp_mul2(up_from_angle(g->ship_ang), 1.1f));
		const zp_vec4 col = zp_mix(zp_hex(0x66DDFF, 1.0f), zp_hex(0xFF6688, 1.0f), g->tether_tension);
		const float width = (0.32f + g->tether_tension * 0.28f) * zp_renderer_scale(r);
		for (size_t i = 0; i <= g->rope_link_count; ++i)
		{
			const zp_vec2 cur = i < g->rope_link_count && zp_world_valid(&g->world, g->rope_links[i])
			                        ? zp_world_body_c(&g->world, g->rope_links[i])->pos
			                        : g->pod_pos;
			zp_renderer_line(r, prev, cur, width, col);
			zp_renderer_block(r, cur, width * 1.6f, zp_mix(col, ink_white(), 0.4f));
			prev = cur;
		}
		spark(r, zp_sub2(g->ship_pos, zp_mul2(up_from_angle(g->ship_ang), 1.1f)), 1.2f, g->time * 3.0f,
		      zp_mix(col, ink_white(), 0.5f));
		spark(r, g->pod_pos, 2.0f, -g->time * 2.0f, zp_with_alpha(zp_mix(col, ink_white(), 0.3f), 0.8f));
	}

	/* Prop frames. A leg still standing is a promise that the drum has not moved yet. */
	for (size_t i = 0; i < g->props.len; ++i)
	{
		const zp_prop* p = &((const zp_prop*)g->props.p)[i];
		if (!p->alive || !zp_world_valid(&g->world, p->body))
		{
			continue;
		}
		const zp_body* pb = zp_world_body_c(&g->world, p->body);
		const int32_t js[2] = {p->joint_a, p->joint_b};
		for (int32_t k = 0; k < 2; ++k)
		{
			const int32_t j = js[k];
			if (j < 0 || j >= zp_world_joint_count(&g->world))
			{
				continue;
			}
			const zp_joint* jt = zp_world_joint(&g->world, j);
			if (!jt->alive)
			{
				continue;
			}
			const float strain = zp_saturatef(jt->load / zp_maxf(jt->break_impulse, 1.0f));
			const zp_vec4 c = zp_mix(zp_hex(0x5577AA, 1.0f), zp_hex(0xFFAA44, 1.0f), strain);
			zp_renderer_line(r, jt->local_b, zp_body_to_world(pb, jt->local_a),
			                 zp_maxf(2.0f, 0.42f * zp_renderer_scale(r)), c);
			zp_renderer_block(r, jt->local_b, zp_maxf(3.0f, 0.6f * zp_renderer_scale(r)), zp_mix(c, ink_white(), 0.3f));
		}
	}

	/* Tractor beam searching for the orb or the nearest fuel. */
	if (g->tractor && !g->pod_attached && g->mode == ZP_MODE_PLAYING)
	{
		zp_vec2 target = g->pod_pos;
		float best = zp_length2(zp_sub2(g->pod_pos, g->ship_pos));
		for (size_t i = 0; i < g->fuel_cells.len; ++i)
		{
			const zp_fuel_cell* f = &((const zp_fuel_cell*)g->fuel_cells.p)[i];
			if (!f->alive)
			{
				continue;
			}
			const float d = zp_length2(zp_sub2(f->p, g->ship_pos));
			if (d < best)
			{
				best = d;
				target = f->p;
			}
		}
		if (best < 26.0f)
		{
			const zp_vec2 d = zp_normalize2(zp_sub2(target, g->ship_pos));
			const zp_vec2 n = zp_perp2(d);
			for (int32_t k = 0; k < 3; ++k)
			{
				const float ph = g->time * 5.0f + (float)k * 2.1f;
				const float spread = 1.6f * (0.4f + 0.6f * sinf(ph));
				zp_renderer_line(r, zp_add2(g->ship_pos, zp_mul2(d, 1.5f)), zp_add2(target, zp_mul2(n, spread)), 2.0f,
				                 zp_ocs(0.4f, 0.9f, 1.0f, 0.55f));
			}
			zp_renderer_glow(r, target, 3.0f + sinf(g->time * 8.0f) * 0.6f, zp_ocs(0.4f, 0.9f, 1.0f, 0.55f));
		}
	}

	/* Gravity fields. Motes spiral in on an attractor and out on a repulsor, and the dashed rim marks exactly where the pull starts - the
	   player has to be able to judge the edge from outside it. */
	for (size_t i = 0; i < g->wells.len; ++i)
	{
		const zp_well* wl = &((const zp_well*)g->wells.p)[i];
		if (!wl->alive || !zp_renderer_visible(r, wl->pos, wl->pos, wl->radius))
		{
			continue;
		}
		const bool pull = wl->strength > 0;
		const zp_vec3 col = pull ? zp_v3(0.65f, 0.5f, 1.0f) : zp_v3(0.35f, 1.0f, 0.85f);
		enum
		{
			kArms = 5,
			kBeads = 9
		};
		for (int32_t a = 0; a < kArms; ++a)
		{
			for (int32_t k = 0; k < kBeads; ++k)
			{
				const float t = fmodf(g->time * 0.42f + (float)k * (1.0f / (float)kBeads) + (float)a * 0.017f, 1.0f);
				const float rr = pull ? 1.0f - t : t; /* 0 at the core, 1 at the rim */
				const float ang = (float)a * (ZP_TAU / (float)kArms) + rr * 4.2f * (pull ? 1.0f : -1.0f) +
				                  g->time * 0.5f;
				const zp_vec2 p = zp_add2(wl->pos, zp_mul2(zp_from_angle(ang), 2.2f + rr * (wl->radius - 2.2f)));
				const float bright = (1.0f - rr) * (1.0f - rr) * 0.8f + 0.2f;
				zp_renderer_block(r, p, zp_maxf(2.0f, (0.25f + (1.0f - rr) * 0.45f) * zp_renderer_scale(r)),
				                  zp_ocs3(zp_mul3(col, bright * (1.0f + wl->flare)), 0.9f));
			}
		}
		dashed_ring(r, wl->pos, wl->radius, 40, 3, g->time * (pull ? 0.25f : -0.25f), 2.0f,
		            zp_ocs3(zp_mul3(col, 0.7f), 0.55f));
	}

	/* Mines: a proximity ring that closes as the fuse runs, so the danger zone is a shape on screen and not a number the player has to remember. */
	for (size_t i = 0; i < g->mines.len; ++i)
	{
		const zp_mine* m = &((const zp_mine*)g->mines.p)[i];
		if (!m->alive || m->fuse <= 0)
		{
			continue;
		}
		const float shrink = zp_saturatef(m->fuse / 1.05f);
		dashed_ring(r, m->p, 3.0f + shrink * 9.5f, 18, 2, -m->phase, 2.5f,
		            zp_ocs(1.0f, 0.45f, 0.15f, 0.55f + 0.45f * (1.0f - shrink)));
	}

	/* Drones: an exhaust wisp, and a lock-on tick to the ship while committed. */
	for (size_t i = 0; i < g->drones.len; ++i)
	{
		const zp_drone* d = &((const zp_drone*)g->drones.p)[i];
		if (!d->alive)
		{
			continue;
		}
		const zp_vec2 back = zp_sub2(d->p, zp_mul2(zp_from_angle(d->ang + ZP_PI * 0.5f), 1.3f));
		zp_renderer_glow(r, back, 0.5f + d->thrust * 1.1f,
		                 zp_ocs(0.3f + 0.7f * d->thrust, 0.25f * d->thrust, 0.15f, 0.8f));
		if (!d->hunting)
		{
			continue;
		}
		const zp_vec2 dir = zp_normalize2(zp_sub2(g->ship_pos, d->p));
		const float pulse = 0.35f + 0.35f * sinf(g->time * 9.0f);
		zp_renderer_line(r, zp_add2(d->p, zp_mul2(dir, 2.2f)), zp_add2(d->p, zp_mul2(dir, 5.0f + pulse * 4.0f)), 2.0f,
		                 zp_ocs(1.0f, 0.3f, 0.2f, pulse + 0.2f));
	}

	/* Turret telegraph: the muzzle charges over the last moments before a shot, so being hit is something you saw coming. */
	for (size_t i = 0; i < g->turrets.len; ++i)
	{
		const zp_turret* t = &((const zp_turret*)g->turrets.p)[i];
		if (!t->alive || !t->tracking)
		{
			continue;
		}
		const float charge = zp_saturatef(1.0f - t->cooldown / 0.45f);
		if (charge < 0.02f)
		{
			continue;
		}
		const zp_vec2 muzzle = zp_add2(t->pos, zp_mul2(zp_from_angle(t->aim), 3.0f));
		zp_renderer_glow(r, muzzle, 0.6f + charge * 1.8f, zp_ocs(1.0f, 0.3f, 0.45f, 0.9f * charge));
		spark(r, muzzle, 0.3f + charge * 1.1f, g->time * 6.0f, zp_ocs(1.0f, 0.75f, 0.8f, charge));
	}

	/* Factory danger halo. */
	if (!g->reactor_dead && g->spec.reactor_hits > 0)
	{
		const float dmg = (float)g->reactor_hits / (float)g->spec.reactor_hits;
		const float rad = 6.0f + dmg * 3.0f + sinf(g->time * (4.0f + dmg * 10.0f)) * 0.6f;
		dashed_ring(r, g->reactor_pos, rad, 26, 3, g->time * 0.6f, 2.5f,
		            zp_ocs(0.7f + dmg * 0.3f, 0.5f - dmg * 0.25f, 0.15f, 0.55f + dmg * 0.4f));
	}

	/* The exit gate across the top of the map. */
	if (g->mode != ZP_MODE_TITLE)
	{
		const float y = g->field.escape_y;
		const float x0 = g->cam_pos.x - 90.0f, x1 = g->cam_pos.x + 90.0f;
		enum
		{
			kGateSeg = 22
		};
		for (int32_t i = 1; i < kGateSeg; i += 2)
		{
			const float pulse = 0.5f + 0.5f * sinf(g->time * 3.0f + (float)i * 0.6f);
			zp_renderer_line(r, zp_v2(zp_lerpf(x0, x1, (float)i / kGateSeg), y),
			                 zp_v2(zp_lerpf(x0, x1, (float)(i + 1) / kGateSeg), y),
			                 zp_maxf(2.0f, 0.35f * zp_renderer_scale(r)),
			                 zp_ocs(0.25f, 0.6f + 0.4f * pulse, 0.45f, 0.75f));
		}
	}

	/* Shockwaves: a hard ring with a soft one behind it, thrown out by anything big enough to go off. */
	for (int32_t i = 0; i < ZP_SHOCKS; ++i)
	{
		const zp_shock* s = &g->shocks[i];
		if (s->strength <= 0)
		{
			continue;
		}
		const float k = zp_saturatef(1.0f - s->t / 1.1f);
		const float rad = 3.0f + s->t * 30.0f * (0.6f + 0.4f * s->strength);
		zp_renderer_ring(r, s->world, rad, 2.0f + 7.0f * s->strength * k,
		                 zp_ocs(1.0f, 0.85f, 0.6f, 0.75f * k * s->strength), 40);
		zp_renderer_ring(r, s->world, rad * 0.86f, 1.0f + 14.0f * s->strength * k,
		                 zp_ocs(1.0f, 0.5f, 0.2f, 0.25f * k * s->strength), 40);
	}
}

static const float kFuelMaxDraw = 100.0f;
static const float kShieldMaxDraw = 100.0f;
static const float kHullMaxDraw = 100.0f;

typedef struct zp_thumb_block
{
	int32_t x0, x1, level, y0;
} zp_thumb_block;

static int32_t thumb_tone(uint8_t v)
{
	return v < 90 ? 0 : (v < 200 ? 1 : 3);
}

static zp_vec4 thumb_colour(int32_t level, float dim, bool completed)
{
	if (level == 0)
	{
		return zp_ocs3(zp_mul3(zp_v3(0.10f, 0.13f, 0.20f), dim), 0.9f);
	}
	const float k = 0.55f + (float)level * 0.15f;
	return completed ? zp_ocs3(zp_mul3(zp_v3(0.35f, 1.0f, 0.75f), k * dim), 1.0f)
	                 : zp_ocs3(zp_mul3(zp_v3(0.30f, 0.62f, 1.0f), k * dim), 1.0f);
}

/* The radar maps the plane's box onto its panel, y up. */
static zp_vec2 radar_point(float rx, float ry, float rw, float rh, zp_vec2 lo, zp_vec2 hi, zp_vec2 w)
{
	return zp_v2(rx + (w.x - lo.x) / (hi.x - lo.x) * rw, ry + (1.0f - (w.y - lo.y) / (hi.y - lo.y)) * rh);
}

static void radar_dot(zp_renderer* r, float rx, float ry, float rw, float rh, zp_vec2 lo, zp_vec2 hi, float s,
                      zp_vec2 w, zp_vec4 c, float sz)
{
	const zp_vec2 p = radar_point(rx, ry, rw, rh, lo, hi, w);
	zp_renderer_rect(r, p.x - sz * s * 0.5f, p.y - sz * s * 0.5f, sz * s, sz * s, c);
}

static void hud_panel(zp_renderer* r, zp_vec2 tl, zp_vec2 size, float alpha)
{
	zp_renderer_rect(r, tl.x, tl.y, size.x, size.y, zp_v4(0.02f, 0.035f, 0.09f, alpha));
	const zp_vec4 light = zp_with_alpha(zp_hex(0x6688BB, 1.0f), alpha);
	const zp_vec4 dark = zp_with_alpha(zp_hex(0x000011, 1.0f), alpha);
	zp_renderer_rect(r, tl.x, tl.y, size.x, 1.0f, light);
	zp_renderer_rect(r, tl.x, tl.y, 1.0f, size.y, light);
	zp_renderer_rect(r, tl.x, tl.y + size.y - 1.0f, size.x, 1.0f, dark);
	zp_renderer_rect(r, tl.x + size.x - 1.0f, tl.y, 1.0f, size.y, dark);
}

static void hud_frame(zp_renderer* r, zp_vec2 tl, zp_vec2 size, zp_vec4 col, float w)
{
	zp_renderer_rect(r, tl.x, tl.y, size.x, w, col);
	zp_renderer_rect(r, tl.x, tl.y + size.y - w, size.x, w, col);
	zp_renderer_rect(r, tl.x, tl.y, w, size.y, col);
	zp_renderer_rect(r, tl.x + size.x - w, tl.y, w, size.y, col);
}

/* Glass sized to a block of centred text lines. */
static void centred_panel(zp_renderer* r, float cx, float top, float width, float height, float pad, float alpha)
{
	hud_panel(r, zp_v2(cx - width * 0.5f - pad, top - pad), zp_v2(width + pad * 2, height + pad * 2), alpha);
}

/* A segmented gauge: lit blocks with a bright top, the empty ones dark. */
static void gauge(zp_renderer* r, zp_vec2 pos, float w, float h, float frac, zp_vec4 col)
{
	hud_frame(r, zp_v2(pos.x - 2, pos.y - 2), zp_v2(w + 4, h + 4), zp_scale_colour(col, 0.45f), 1.0f);
	const int32_t blocks = 20;
	const float pitch = w / (float)blocks;
	const float lit = zp_saturatef(frac) * (float)blocks;
	for (int32_t i = 0; i < blocks; ++i)
	{
		const float x = pos.x + (float)i * pitch;
		if ((float)i + 0.5f <= lit)
		{
			zp_renderer_rect(r, x, pos.y, pitch - 2.0f, h, col);
			zp_renderer_rect(r, x, pos.y, pitch - 2.0f, zp_maxf(1.0f, h * 0.25f), zp_mix(col, ink_white(), 0.5f));
		}
		else
		{
			zp_renderer_rect(r, x, pos.y, pitch - 2.0f, h, zp_scale_colour(col, 0.16f));
		}
	}
}

static zp_vec4 medal_colour(int32_t medal)
{
	switch (medal)
	{
	case ZP_MEDAL_GOLD: return zp_hex(0xFFDD55, 1.0f);
	case ZP_MEDAL_SILVER: return zp_hex(0xDDEEFF, 1.0f);
	case ZP_MEDAL_BRONZE: return zp_hex(0xEE9955, 1.0f);
	default: return zp_hex(0x6688AA, 1.0f);
	}
}

static void text_centred(zp_renderer* r, const char* text, zp_vec2 centre_top, float size, zp_vec4 colour,
                         float thickness, bool shadow)
{
	zp_draw_glyph_text_centred(r, text, centre_top, size, colour, thickness, 0.70f, shadow);
}

static void text_left(zp_renderer* r, const char* text, zp_vec2 top_left, float size, zp_vec4 colour, float thickness)
{
	zp_draw_glyph_text(r, text, top_left, size, colour, thickness, 0.70f, false);
}

static void render_hud(zp_game* g)
{
	zp_renderer* r = &g->r;
	const float w = zp_renderer_width(r), h = zp_renderer_height(r);
	const float s = ui_scale(w, h);
	char buf[160];

	/* Anything critical pulses, because a bar that is merely short is easy to miss mid-manoeuvre. */
	const float alarm = 0.55f + 0.45f * sinf(g->time * 9.0f);
	const zp_vec4 fuel_col = g->fuel < 25 ? zp_scale_colour(ink_red(), alarm) : ink_green();
	const bool locked = g->shield_lock > 0.0f;
	const zp_vec4 shield_col = locked ? zp_scale_colour(ink_red(), alarm)
	                                  : (g->shield < 30 ? ink_warm() : zp_hex(0x55AAFF, 1.0f));
	const zp_vec4 hull_col = g->hull < 35 ? zp_scale_colour(ink_red(), alarm) : ink_white();

	const float x = 26 * s, bw = 250 * s, bh = 16 * s, gap = 30 * s;
	float y = 26 * s;
	hud_panel(r, zp_v2(x - 14 * s, y - 12 * s), zp_v2(84 * s + bw + 28 * s, gap * 3 + bh + 24 * s), 0.72f);
	text_left(r, "FUEL", zp_v2(x, y), 15 * s, g->fuel < 25 ? fuel_col : ink_cyan(), 1.6f * s);
	gauge(r, zp_v2(x + 84 * s, y), bw, bh, g->fuel / kFuelMaxDraw, fuel_col);
	y += gap;
	text_left(r, locked ? "DOWN" : "FIELD", zp_v2(x, y), 15 * s, locked ? shield_col : ink_cyan(), 1.6f * s);
	gauge(r, zp_v2(x + 84 * s, y), bw, bh, g->shield / kShieldMaxDraw, shield_col);
	y += gap;
	text_left(r, "HULL", zp_v2(x, y), 15 * s, g->hull < 35 ? hull_col : ink_cyan(), 1.6f * s);
	gauge(r, zp_v2(x + 84 * s, y), bw, bh, g->hull / kHullMaxDraw, hull_col);
	y += gap;
	text_left(r, "WARP", zp_v2(x, y), 15 * s, ink_cyan(), 1.6f * s);
	gauge(r, zp_v2(x + 84 * s, y), bw, bh, g->dilation / 100.0f, ink_violet());

	/* The score is the rubric as it stands, so the player can watch fuel and hull damage eat into it while they fly. */
	const int32_t live = zp_game_live_score(g);
	snprintf(buf, sizeof buf, "SCORE %d%%", live);
	const float score_w = zp_glyph_text_width(buf, 22 * s, 0.70f);
	char level_buf[160];
	snprintf(level_buf, sizeof level_buf, "%02d  %s", g->spec.index + 1, g->spec.name);
	const float level_w = zp_glyph_text_width(level_buf, 14 * s, 0.70f);
	char stat_buf[160];
	snprintf(stat_buf, sizeof stat_buf, "BEST %d%%   RELICS %d/%d",
	         (int)zp_profile_at_c(&g->profile, g->spec.index)->best_score, g->run.relics, (int)g->relics.len);
	const float stat_w = zp_glyph_text_width(stat_buf, 13 * s, 0.70f);
	const float cluster_w = zp_maxf(score_w, zp_maxf(level_w, stat_w));
	hud_panel(r, zp_v2(w - cluster_w - 40 * s, 14 * s), zp_v2(cluster_w + 26 * s, 96 * s), 0.72f);
	const zp_vec4 score_col = live >= 90 ? ink_gold() : (live >= 70 ? zp_hex(0xDDEEFF, 1.0f) : ink_warm());
	text_left(r, buf, zp_v2(w - score_w - 26 * s, 24 * s), 22 * s, score_col, 1.9f * s);
	text_left(r, level_buf, zp_v2(w - level_w - 26 * s, 56 * s), 14 * s, ink_cyan(), 1.3f * s);
	text_left(r, stat_buf, zp_v2(w - stat_w - 26 * s, 78 * s), 13 * s, ink_green(), 1.2f * s);

	/* Persistent objective line: the briefing scrolls away, this does not. */
	if (g->mode == ZP_MODE_PLAYING)
	{
		const char* goal = zp_game_objective(g);
		const float gw = zp_glyph_text_width(goal, 14 * s, 0.70f);
		/* A window too narrow for it between the gauges and the score has it below them. */
		const float half = gw * 0.5f + 20 * s;
		const bool fits = w * 0.5f - half > 374 * s && w * 0.5f + half < w - cluster_w - 40 * s;
		const float goal_y = fits ? 26 * s : 162 * s;
		centred_panel(r, w * 0.5f, goal_y, gw, 14 * s, 12 * s, 0.6f);
		text_centred(r, goal, zp_v2(w * 0.5f, goal_y), 14 * s, ink_green(), 1.2f * s, false);
	}

	/* Objective markers for anything off screen. */
	const struct
	{
		zp_vec2 world;
		zp_vec4 col;
		const char* label;
		bool show;
	} markers[3] = {
		{g->pod_pos, ink_violet(), "ORB", !g->pod_attached},
		{g->reactor_pos, ink_warm(), "FCTY", g->spec.reactor_hits > 0 && !g->reactor_dead},
		{zp_v2(g->ship_pos.x, g->field.escape_y), ink_green(), "EXIT", g->pod_attached},
	};
	for (int32_t i = 0; i < 3; ++i)
	{
		if (!markers[i].show)
		{
			continue;
		}
		const zp_vec2 at = zp_renderer_to_screen(r, markers[i].world);
		if (at.x > w * 0.06f && at.x < w * 0.94f && at.y > h * 0.08f && at.y < h * 0.92f)
		{
			continue;
		}
		const zp_vec2 dir = zp_normalize2(zp_sub2(markers[i].world, g->ship_pos));
		const zp_vec2 c = zp_v2(w * 0.5f, h * 0.5f);
		const float rad = zp_minf(w, h) * 0.36f;
		const zp_vec2 p = zp_v2(c.x + dir.x * rad, c.y - dir.y * rad);
		const zp_vec2 d = zp_v2(dir.x, -dir.y);
		const zp_vec2 n = zp_perp2(d);
		const zp_vec2 arrow[3] = {zp_add2(p, zp_mul2(d, 12 * s)),
		                          zp_add2(zp_sub2(p, zp_mul2(d, 7 * s)), zp_mul2(n, 8 * s)),
		                          zp_sub2(zp_sub2(p, zp_mul2(d, 7 * s)), zp_mul2(n, 8 * s))};
		zp_renderer_screen_poly(r, arrow, 3, zp_fill_solid(markers[i].col), zp_scale_colour(markers[i].col, 0.3f), 1.5f,
		                        false);
		text_centred(r, markers[i].label, zp_v2(p.x, p.y + 12 * s), 11 * s, markers[i].col, 1.0f * s, true);
	}

	/* Radar. */
	{
		const float rw = 250 * s, rh = 150 * s;
		const float rx = w - rw - 26 * s, ry = h - rh - 26 * s;
		hud_panel(r, zp_v2(rx - 12 * s, ry - 12 * s), zp_v2(rw + 24 * s, rh + 24 * s), 0.72f);
		hud_frame(r, zp_v2(rx, ry), zp_v2(rw, rh), zp_ocs(0.2f, 0.45f, 0.65f, 0.6f), 1.0f);

		const zp_vec2 lo = g->field.min, hi = g->field.max;
		for (size_t i = 1; i < g->field.path.len; ++i)
		{
			const zp_vec2 a = ((const zp_vec2*)g->field.path.p)[i - 1];
			const zp_vec2 b = ((const zp_vec2*)g->field.path.p)[i];
			zp_renderer_screen_line(r, radar_point(rx, ry, rw, rh, lo, hi, a), radar_point(rx, ry, rw, rh, lo, hi, b),
			                        2.0f * s, zp_ocs(0.12f, 0.3f, 0.45f, 0.8f));
		}
		for (size_t i = 0; i < g->turrets.len; ++i)
		{
			const zp_turret* t = &((const zp_turret*)g->turrets.p)[i];
			if (t->alive)
			{
				radar_dot(r, rx, ry, rw, rh, lo, hi, s, t->pos, zp_ocs(1.0f, 0.3f, 0.35f, 1.0f), 3.0f);
			}
		}
		for (size_t i = 0; i < g->wells.len; ++i)
		{
			const zp_well* wl = &((const zp_well*)g->wells.p)[i];
			if (!wl->alive)
			{
				continue;
			}
			const zp_vec4 c = wl->strength > 0 ? zp_ocs(0.7f, 0.55f, 1.0f, 1.0f) : zp_ocs(0.35f, 1.0f, 0.85f, 1.0f);
			const zp_vec2 a = radar_point(rx, ry, rw, rh, lo, hi, wl->pos);
			const float rr = wl->radius / (hi.x - lo.x) * rw;
			enum
			{
				kSeg = 16
			};
			for (int32_t k = 1; k < kSeg; k += 2)
			{
				const float a0 = ZP_TAU * (float)k / (float)kSeg, a1 = ZP_TAU * (float)(k + 1) / (float)kSeg;
				zp_renderer_screen_line(r, zp_add2(a, zp_mul2(zp_from_angle(a0), rr)),
				                        zp_add2(a, zp_mul2(zp_from_angle(a1), rr)), 1.0f, zp_with_alpha(c, 0.5f));
			}
			radar_dot(r, rx, ry, rw, rh, lo, hi, s, wl->pos, c, 4.0f);
		}
		for (size_t i = 0; i < g->mines.len; ++i)
		{
			const zp_mine* m = &((const zp_mine*)g->mines.p)[i];
			if (m->alive)
			{
				radar_dot(r, rx, ry, rw, rh, lo, hi, s, m->p,
				          m->fuse > 0 ? zp_ocs(1.0f, 0.9f, 0.7f, 1.0f) : zp_ocs(0.9f, 0.55f, 0.15f, 1.0f),
				          m->fuse > 0 ? 4.0f : 3.0f);
			}
		}
		for (size_t i = 0; i < g->drones.len; ++i)
		{
			const zp_drone* d = &((const zp_drone*)g->drones.p)[i];
			if (d->alive)
			{
				radar_dot(r, rx, ry, rw, rh, lo, hi, s, d->p, zp_ocs(1.0f, 0.35f, 0.3f, 1.0f),
				          d->hunting ? 5.0f : 3.0f);
			}
		}
		for (size_t i = 0; i < g->fuel_cells.len; ++i)
		{
			const zp_fuel_cell* f = &((const zp_fuel_cell*)g->fuel_cells.p)[i];
			if (f->alive)
			{
				radar_dot(r, rx, ry, rw, rh, lo, hi, s, f->p, zp_ocs(0.3f, 0.95f, 0.55f, 1.0f), 3.0f);
			}
		}
		for (size_t i = 0; i < g->relics.len; ++i)
		{
			const zp_relic* rl = &((const zp_relic*)g->relics.p)[i];
			if (!rl->taken)
			{
				radar_dot(r, rx, ry, rw, rh, lo, hi, s, rl->p, ink_gold(), 4.0f);
			}
		}
		for (size_t i = 0; i < g->props.len; ++i)
		{
			const zp_prop* p = &((const zp_prop*)g->props.p)[i];
			if (p->alive && p->kind == ZP_PROP_TANK && zp_world_valid(&g->world, p->body))
			{
				radar_dot(r, rx, ry, rw, rh, lo, hi, s, zp_world_body_c(&g->world, p->body)->pos,
				          zp_ocs(1.0f, 0.6f, 0.15f, 1.0f), 3.0f);
			}
		}
		if (!g->reactor_dead && g->spec.reactor_hits > 0)
		{
			radar_dot(r, rx, ry, rw, rh, lo, hi, s, g->reactor_pos, ink_warm(), 6.0f);
		}
		radar_dot(r, rx, ry, rw, rh, lo, hi, s, g->pod_pos, ink_violet(), 5.0f);
		radar_dot(r, rx, ry, rw, rh, lo, hi, s, g->ship_pos, ink_white(), 6.0f);
		const zp_vec2 ey = radar_point(rx, ry, rw, rh, lo, hi, zp_v2(lo.x, g->field.escape_y));
		zp_renderer_rect(r, rx, ey.y, rw, 1.0f, zp_ocs(0.2f, 0.8f, 0.45f, 0.6f));
	}

	if (g->msg_time > 0 && g->msg[0] != '\0')
	{
		const float a = zp_saturatef(g->msg_time * 2.0f);
		const float mw = zp_glyph_text_width(g->msg, 18 * s, 0.70f);
		centred_panel(r, w * 0.5f, h - 130 * s, mw, 18 * s, 16 * s, 0.72f * a);
		zp_draw_glyph_text_centred(r, g->msg, zp_v2(w * 0.5f, h - 130 * s), 18 * s,
		                           zp_with_alpha(zp_hex(0xBBEEFF, 1.0f), a), 1.5f * s, 0.70f, false);
	}

	/* The manual replaces the centre cards rather than being read through them. */
	if (g->mode == ZP_MODE_BRIEFING && !g->show_help)
	{
		snprintf(buf, sizeof buf, "GRAVITY %.1f   TURRETS %d   DRUMS %d", (double)g->spec.gravity, (int)g->turrets.len,
		         g->spec.tank_count);
		centred_panel(r, w * 0.5f, h * 0.30f, zp_glyph_text_width(buf, 13 * s, 0.70f) * 1.15f, 210 * s, 30 * s, 0.78f);
		text_centred(r, buf, zp_v2(w * 0.5f, h * 0.30f + 100 * s), 13 * s, ink_cyan(), 1.1f * s, false);
		if (g->mines.len > 0 || g->drones.len > 0 || g->wells.len > 0)
		{
			snprintf(buf, sizeof buf, "MINES %d   DRONES %d   GRAVITY WELLS %d", (int)g->mines.len, (int)g->drones.len,
			         (int)g->wells.len);
			text_centred(r, buf, zp_v2(w * 0.5f, h * 0.30f + 122 * s), 13 * s, ink_warm(), 1.1f * s, false);
		}
		zp_draw_chrome_text_centred(r, g->spec.name, zp_v2(w * 0.5f, h * 0.30f), 44 * s, 5.0f * s, 0.78f);
		text_centred(r, g->spec.archetype_name, zp_v2(w * 0.5f, h * 0.30f + 60 * s), 20 * s, ink_warm(), 1.6f * s,
		             false);
		text_centred(r, "ONE SHIP - THE FIELD PUSHES, THE HULL GETS HURT", zp_v2(w * 0.5f, h * 0.30f + 150 * s), 15 * s,
		             ink_green(), 1.3f * s, false);
		text_centred(r, g->paused ? "PAUSED - P TO RESUME" : "ENTER TO LAUNCH", zp_v2(w * 0.5f, h * 0.30f + 174 * s),
		             16 * s, ink_cyan(), 1.4f * s, false);
	}

	/* One hazard is introduced per level; this is where it gets named. */
	if (g->new_threat && !g->show_help && (g->mode == ZP_MODE_BRIEFING || g->mode_time < 7.0f))
	{
		const float a = g->mode == ZP_MODE_BRIEFING ? 1.0f : zp_saturatef(7.0f - g->mode_time);
		const float nw = zp_glyph_text_width(g->new_threat, 15 * s, 0.70f);
		centred_panel(r, w * 0.5f, h - 176 * s, nw, 15 * s, 14 * s, 0.75f * a);
		text_centred(r, g->new_threat, zp_v2(w * 0.5f, h - 176 * s), 15 * s, zp_with_alpha(ink_warm(), a), 1.4f * s,
		             false);
	}

	/* A briefing says so in its own card, which this one would cover. */
	if (g->paused && !g->show_help && g->mode != ZP_MODE_BRIEFING)
	{
		centred_panel(r, w * 0.5f, h * 0.4f, zp_glyph_text_width("P TO RESUME   ESC FOR THE STAR MAP", 14 * s, 0.70f),
		              102 * s, 30 * s, 0.8f);
		zp_draw_chrome_text_centred(r, "PAUSED", zp_v2(w * 0.5f, h * 0.4f), 46 * s, 5.5f * s, 0.78f);
		text_centred(r, "P TO RESUME   ESC FOR THE STAR MAP", zp_v2(w * 0.5f, h * 0.4f + 64 * s), 14 * s, ink_cyan(),
		             1.2f * s, false);
	}

	if (g->slow_mo)
	{
		text_centred(r, "WARP", zp_v2(w * 0.5f, h - 60 * s), 14 * s, ink_violet(), 1.2f * s, true);
	}

	if (g->show_help)
	{
		static const char* const kManual[] = {
			"ZPILOT  FLIGHT MANUAL",
			"",
			"LEFT / RIGHT ... ROTATE",
			"UP ............ MAIN THRUST",
			"DOWN .......... RETRO THRUST",
			"SPACE ......... CANNON",
			"SHIFT ......... TETHER / RELEASE THE ORB",
			"TAB ........... WARP - SLOWS EVERYTHING",
			"",
			"THE FIELD PUSHES YOU OFF ANYTHING SOLID AND",
			"BOUNCES SHOTS BACK. HARD PUSHES DRAIN IT, AND IT",
			"COMES BACK BY ITSELF FOR FUEL. TOO FAST OR TOO",
			"DRAINED, YOU HIT, AND THE HULL PAYS. THE HULL",
			"NEVER COMES BACK. ONE SHIP PER PLANET.",
			"",
			"SHOOT A DRUM TO CLEAR A NEST, BLOW A HOLE, OR",
			"LAUNCH YOURSELF. THEY SET EACH OTHER OFF.",
			"THE ORB SWINGS ON ITS ROPE - USE IT. YOU ONLY",
			"FINISH A PLANET BY CARRYING IT OUT THE TOP.",
			"",
			"THREE RELICS ARE HIDDEN OFF THE FAST LINE.",
			"THE SCORE IS FUEL LEFT, HULL LEFT AND RELICS.",
			"",
			"F1 HELP   F3 MUTE   F11 FULLSCREEN",
			"P PAUSE   R RETRY   ESC STAR MAP",
		};
		const int32_t n = (int32_t)(sizeof kManual / sizeof kManual[0]);
		const float ls = 15 * s, pad = 34 * s;
		const float available = h - 16 * s;
		const float pad_y = zp_clampf((available - (float)n * ls) * 0.25f, 0, pad);
		const float lh = zp_clampf((available - 2.0f * pad_y - ls) / (float)(n - 1), ls, 27 * s);
		float wide = 0;
		for (int32_t i = 0; i < n; ++i)
		{
			wide = zp_maxf(wide, zp_glyph_text_width(kManual[i], ls, 0.70f));
		}
		const float block_h = (float)(n - 1) * lh + ls;
		const float x0 = w * 0.5f - wide * 0.5f, y0 = h * 0.5f - block_h * 0.5f;

		hud_panel(r, zp_v2(x0 - pad, y0 - pad_y), zp_v2(wide + pad * 2, block_h + pad_y * 2), 0.97f);
		hud_frame(r, zp_v2(x0 - pad * 0.6f, y0 - pad_y * 0.6f), zp_v2(wide + pad * 1.2f, block_h + pad_y * 1.2f),
		          zp_ocs(0.25f, 0.6f, 0.85f, 0.8f), zp_maxf(1.0f, 1.0f * s));
		for (int32_t i = 0; i < n; ++i)
		{
			text_left(r, kManual[i], zp_v2(x0, y0 + (float)i * lh), ls, i == 0 ? ink_warm() : zp_hex(0x99CCFF, 1.0f),
			          1.2f * s);
		}
	}
}

static void render_title(zp_game* g)
{
	zp_renderer* r = &g->r;
	const float w = zp_renderer_width(r), h = zp_renderer_height(r);
	const float s = ui_scale(w, h);

	/* Raster bars sweeping behind the logo: each one a copper ramp, a palette colour per line, up to a bright centre line and back down. */
	const float logo_top = h * 0.16f;
	for (int32_t i = 0; i < 3; ++i)
	{
		const float cy = logo_top + 46 * s + sinf(g->time * 1.3f + (float)i * 2.1f) * 62 * s;
		const zp_vec3 hot = zp_hsv(0.55f + (float)i * 0.13f, 0.75f, 1.0f);
		const zp_vec3 cool = zp_hsv(0.55f + (float)i * 0.13f, 0.9f, 0.25f);
		for (int32_t line = -kBarLines; line <= kBarLines; ++line)
		{
			const float k = 1.0f - fabsf((float)line) / (float)kBarLines;
			zp_renderer_rect(r, 0, cy + ((float)line - 0.5f) * s, w, s, zp_ocs3(zp_lerp3(cool, hot, k * k), 1.0f));
		}
	}

	const float wob = sinf(g->time * 1.5f) * 3.0f * s;
	zp_draw_chrome_text_centred(r, "ZPILOT", zp_v2(w * 0.5f, logo_top + wob), 92 * s, 11.0f * s, 0.78f);
	text_centred(r, "THIRTY FIVE PLANETS - ONE SHIP EACH", zp_v2(w * 0.5f, logo_top + 118 * s), 16 * s, ink_warm(),
	             1.4f * s, true);

	const float a = 0.55f + 0.45f * sinf(g->time * 3.0f);
	text_centred(r, "PRESS ENTER FOR THE STAR MAP", zp_v2(w * 0.5f, h * 0.62f), 24 * s,
	             zp_mix(zp_hex(0x337755, 1.0f), zp_hex(0x88FFCC, 1.0f), a), 1.8f * s, true);

	static const char* const kKeys[] = {"ROTATE  LEFT / RIGHT      THRUST  UP      RETRO  DOWN",
	                                    "FIRE  SPACE      TETHER  SHIFT      WARP  TAB", "F1 MANUAL      R RETRY"};
	float y = h * 0.74f;
	float wide = 0;
	for (int32_t i = 0; i < 3; ++i)
	{
		wide = zp_maxf(wide, zp_glyph_text_width(kKeys[i], 14 * s, 0.70f));
	}
	centred_panel(r, w * 0.5f, y, wide, 74 * s, 26 * s, 0.7f);
	for (int32_t i = 0; i < 3; ++i)
	{
		text_centred(r, kKeys[i], zp_v2(w * 0.5f, y), 14 * s, zp_hex(0x88CCEE, 1.0f), 1.1f * s, false);
		y += 30 * s;
	}
	text_centred(r, "AFTER THRUST 1986 BY JEREMY C SMITH", zp_v2(w * 0.5f, h - 54 * s), 12 * s, zp_hex(0x7799BB, 1.0f),
	             1.0f * s, true);
}

static void render_grid(zp_game* g)
{
	zp_renderer* r = &g->r;
	const float w = zp_renderer_width(r), h = zp_renderer_height(r);
	const float s = ui_scale(w, h);
	char buf[160];

	zp_draw_chrome_text_centred(r, "STAR MAP", zp_v2(w * 0.5f, 22 * s), 34 * s, 4.5f * s, 0.78f);
	snprintf(buf, sizeof buf, "COMPLETION %d%%   GOLD %d/%d   SILVER+ %d/%d",
	         (int)(zp_profile_total_percent(&g->profile) / ZP_PLANET_COUNT),
	         (int)zp_profile_medal_count(&g->profile, ZP_MEDAL_GOLD), ZP_PLANET_COUNT,
	         (int)zp_profile_medal_count(&g->profile, ZP_MEDAL_SILVER), ZP_PLANET_COUNT);
	text_centred(r, buf, zp_v2(w * 0.5f, 68 * s), 14 * s, ink_warm(), 1.2f * s, false);
	if (!g->level_ready && g->refused != ZP_REFUSED_NONE)
	{
		text_centred(r,
		             g->refused == ZP_REFUSED_FLIGHT ? "OUT OF MEMORY - THE FLIGHT WAS CALLED OFF"
		                                             : "OUT OF MEMORY - THE LANDING WAS CALLED OFF",
		             zp_v2(w * 0.5f, 90 * s), 13 * s, ink_red(), 1.1f * s, false);
	}

	/* The cards take the width, unless the rows and the detail strip under them would then run off the bottom: a wide,
	   short window sizes them by its height instead. */
	const float pad = 13 * s;
	const float y0 = h * 0.135f;
	const float detail_h = 80 * s;
	const float fit_h = ((h - y0 - detail_h) / (float)ZP_PLANET_ROWS - pad) / 0.66f;
	const float card_w = zp_maxf(1.0f, zp_minf((w * 0.88f) / (float)ZP_PLANET_COLS - pad, fit_h));
	const float card_h = card_w * 0.66f;
	const float x0 = (w - (card_w + pad) * (float)ZP_PLANET_COLS + pad) * 0.5f;

	for (int32_t i = 0; i < ZP_PLANET_COUNT; ++i)
	{
		const int32_t col = i % ZP_PLANET_COLS, row = i / ZP_PLANET_COLS;
		const float cx = x0 + (float)col * (card_w + pad);
		const float cy = y0 + (float)row * (card_h + pad);
		const bool sel = i == g->grid_sel;
		const bool open = zp_profile_unlocked(&g->profile, i);
		const zp_planet_record* rec = zp_profile_at_c(&g->profile, i);

		hud_panel(r, zp_v2(cx, cy), zp_v2(card_w, card_h), open ? 0.86f : 0.66f);

		/* The card shows the real cavern: same seed, same carving, coarser. A run of one tone along a row is one block, and a block the row
		   below repeats exactly grows down to take it in. */
		{
			const uint8_t* t = g->thumbs[i];
			const float tw = (card_w - 14 * s) / (float)ZP_THUMB_W;
			const float th = (card_h - 34 * s) / (float)ZP_THUMB_H;
			const float tx = cx + 7 * s, ty = cy + 6 * s;
			const float dim = open ? 1.0f : 0.32f;
			zp_thumb_block live[ZP_THUMB_W + 1], next[ZP_THUMB_W + 1];
			size_t live_n = 0, next_n = 0;
			for (int32_t py = 0; py <= ZP_THUMB_H; ++py)
			{
				next_n = 0;
				int32_t start = 0;
				for (int32_t px = 1; py < ZP_THUMB_H && px <= ZP_THUMB_W; ++px)
				{
					const int32_t level = thumb_tone(t[py * ZP_THUMB_W + start]);
					if (px < ZP_THUMB_W && thumb_tone(t[py * ZP_THUMB_W + px]) == level)
					{
						continue;
					}
					zp_thumb_block b = {start, px, level, py};
					for (size_t k = 0; k < live_n; ++k)
					{
						if (live[k].x0 == b.x0 && live[k].x1 == b.x1 && live[k].level == b.level)
						{
							b.y0 = live[k].y0;
						}
					}
					next[next_n++] = b;
					start = px;
				}
				for (size_t k = 0; k < live_n; ++k)
				{
					bool carried = false;
					for (size_t m = 0; m < next_n; ++m)
					{
						carried |= next[m].y0 == live[k].y0 && next[m].x0 == live[k].x0 && next[m].x1 == live[k].x1;
					}
					if (!carried)
					{
						const zp_thumb_block* old = &live[k];
						zp_renderer_rect(r, tx + (float)old->x0 * tw, ty + (float)old->y0 * th,
						                 (float)(old->x1 - old->x0) * tw, (float)(py - old->y0) * th,
						                 thumb_colour(old->level, dim, rec->completed));
					}
				}
				for (size_t k = 0; k < next_n; ++k)
				{
					live[k] = next[k];
				}
				live_n = next_n;
			}
		}
		if (!open)
		{
			text_centred(r, "LOCKED", zp_v2(cx + card_w * 0.5f, cy + card_h * 0.38f), 14 * s, zp_hex(0xCCDDFF, 1.0f),
			             1.3f * s, false);
		}

		/* A locked planet keeps its name: the number is all the card gives away. */
		bool named = false;
		if (open)
		{
			/* A card too narrow for the name shows the number; the detail strip has the name. */
			snprintf(buf, sizeof buf, "%02d %s", i + 1, g->specs[i].name);
			named = zp_glyph_text_width(buf, 12 * s, 0.70f) <= card_w - 8 * s;
		}
		if (!named)
		{
			snprintf(buf, sizeof buf, "%02d", i + 1);
		}
		text_centred(r, buf, zp_v2(cx + card_w * 0.5f, cy + card_h - 26 * s), 12 * s,
		             open ? ink_cyan() : zp_hex(0x4D5D80, 1.0f), 1.0f * s, false);

		if (open && rec->attempted)
		{
			snprintf(buf, sizeof buf, "%d%%", (int)rec->best_score);
			text_centred(r, buf, zp_v2(cx + card_w * 0.5f, cy + card_h - 13 * s), 11 * s, medal_colour(rec->medal),
			             1.0f * s, false);
			/* Relic pips: the reason to fly a cleared planet again. */
			for (int32_t k = 0; k < 3; ++k)
			{
				const float px = cx + card_w - 12 * s - (float)k * 9 * s;
				zp_renderer_rect(r, px - 3 * s, cy + 6 * s, 6 * s, 6 * s,
				                 k < rec->relics ? ink_gold() : zp_hex(0x334455, 1.0f));
			}
		}

		if (sel)
		{
			/* The chosen card's frame cycles through the palette, the way a 16-bit menu marked its cursor. */
			const zp_vec4 cycle = zp_ocs3(zp_hsv(g->time * 0.45f, 0.55f, 1.0f), 1.0f);
			hud_frame(r, zp_v2(cx - 2 * s, cy - 2 * s), zp_v2(card_w + 4 * s, card_h + 4 * s), cycle,
			          zp_maxf(2.0f, 2.5f * s));
			hud_frame(r, zp_v2(cx - 6 * s, cy - 6 * s), zp_v2(card_w + 12 * s, card_h + 12 * s),
			          zp_with_alpha(cycle, 0.45f), zp_maxf(1.0f, 1.0f * s));
		}
		else
		{
			hud_frame(r, zp_v2(cx, cy), zp_v2(card_w, card_h),
			          open ? zp_ocs(0.2f, 0.4f, 0.62f, 0.8f) : zp_ocs(0.14f, 0.18f, 0.26f, 0.8f), 1.0f);
		}
	}

	/* Detail strip for the highlighted planet. */
	const zp_level_spec* sel = &g->specs[g->grid_sel];
	const zp_planet_record* rec = zp_profile_at_c(&g->profile, g->grid_sel);
	const float dy = y0 + (float)ZP_PLANET_ROWS * (card_h + pad) + 10 * s;
	if (zp_profile_unlocked(&g->profile, g->grid_sel))
	{
		snprintf(buf, sizeof buf, "%s   %s   SYSTEM %d", sel->name, sel->archetype_name, sel->row + 1);
		text_centred(r, buf, zp_v2(w * 0.5f, dy), 18 * s, ink_cyan(), 1.6f * s, false);
		if (rec->attempted)
		{
			snprintf(buf, sizeof buf, "BEST %d%% %s   RELICS %d/3   ATTEMPTS %d", (int)rec->best_score,
			         zp_medal_name(rec->medal), (int)rec->relics, (int)rec->attempts);
			text_centred(r, buf, zp_v2(w * 0.5f, dy + 26 * s), 13 * s, medal_colour(rec->medal), 1.1f * s, false);
		}
		else
		{
			text_centred(r, "UNFLOWN", zp_v2(w * 0.5f, dy + 26 * s), 13 * s, ink_warm(), 1.1f * s, false);
		}
		text_centred(r, "ENTER TO LAUNCH      ARROWS TO CHOOSE      ESC TO TITLE", zp_v2(w * 0.5f, dy + 50 * s), 13 * s,
		             ink_green(), 1.1f * s, false);
	}
	else
	{
		text_centred(r, "SYSTEM LOCKED - CLEAR FOUR PLANETS IN THE SYSTEM ABOVE", zp_v2(w * 0.5f, dy + 12 * s), 16 * s,
		             ink_warm(), 1.4f * s, false);
	}
}

static void render_results(zp_game* g)
{
	zp_renderer* r = &g->r;
	const float w = zp_renderer_width(r), h = zp_renderer_height(r);
	const float s = ui_scale(w, h);
	char buf[160];

	zp_renderer_rect(r, 0, 0, w, h, zp_v4(0.01f, 0.02f, 0.05f, 0.78f));

	const float top = h * 0.16f;
	const char* headline = g->run.completed ? "ORBIT ACHIEVED" : g->run.lost ? "SHIP LOST" : "MISSION ABANDONED";
	const zp_vec4 head_col = g->run.completed ? ink_green() : (g->run.lost ? ink_red() : ink_warm());
	text_centred(r, headline, zp_v2(w * 0.5f, top), 42 * s, head_col, 2.6f * s, false);
	text_centred(r, g->run.completed ? g->spec.name : g->fail_reason, zp_v2(w * 0.5f, top + 52 * s), 20 * s, ink_warm(),
	             1.6f * s, false);

	snprintf(buf, sizeof buf, "%d%%", g->run.percent);
	zp_draw_chrome_text_centred(r, buf, zp_v2(w * 0.5f, top + 92 * s), 64 * s, 8.0f * s, 0.78f);
	if (g->run.medal > ZP_MEDAL_NONE)
	{
		text_centred(r, zp_medal_name(g->run.medal), zp_v2(w * 0.5f, top + 172 * s), 22 * s, medal_colour(g->run.medal),
		             1.8f * s, false);
	}

	/* The breakdown, with the weakest line called out. "SCORE 6240" is not a reason to try again; "FUEL LEFT 4 / 20" is. */
	const struct
	{
		const char* label;
		int32_t got, max;
	} lines[4] = {{"OBJECTIVES", g->run.objective_score, 50},
	              {"FUEL LEFT", g->run.fuel_score, 20},
	              {"HULL INTEGRITY", g->run.integrity_score, 20},
	              {"RELICS", g->run.relic_score, 10}};
	int32_t worst = 0;
	for (int32_t i = 1; i < 4; ++i)
	{
		const float a = (float)lines[i].got / (float)lines[i].max;
		const float b = (float)lines[worst].got / (float)lines[worst].max;
		if (a < b)
		{
			worst = i;
		}
	}

	float ly = top + 214 * s;
	for (int32_t i = 0; i < 4; ++i)
	{
		const bool weak = i == worst && g->run.completed;
		snprintf(buf, sizeof buf, "%-16s %2d / %2d", lines[i].label, (int)lines[i].got, (int)lines[i].max);
		text_centred(r, buf, zp_v2(w * 0.5f, ly), 16 * s, weak ? ink_warm() : ink_cyan(), 1.3f * s, false);
		ly += 26 * s;
	}

	snprintf(buf, sizeof buf, "FUEL %.0f%%   HULL %.0f%%   RELICS %d/3", (double)g->run.fuel_left,
	         (double)ceilf(g->run.hull_left), (int)g->run.relics);
	text_centred(r, buf, zp_v2(w * 0.5f, ly + 8 * s), 13 * s, ink_green(), 1.1f * s, false);

	if (g->run.save_failed)
	{
		text_centred(r, "PILOT RECORD NOT SAVED", zp_v2(w * 0.5f, ly + 34 * s), 18 * s, ink_red(), 1.5f * s, false);
	}
	else if (g->run.improved != ZP_IMPROVED_NONE)
	{
		const bool score = (g->run.improved & ZP_IMPROVED_SCORE) != 0;
		const bool relics = (g->run.improved & ZP_IMPROVED_RELICS) != 0;
		const char* line = score && relics ? "NEW PERSONAL BEST AND MOST RELICS"
		                   : score         ? "NEW PERSONAL BEST"
		                                   : "MOST RELICS RECOVERED";
		text_centred(r, line, zp_v2(w * 0.5f, ly + 34 * s), 18 * s, ink_gold(), 1.5f * s, false);
	}

	const float a = 0.6f + 0.4f * sinf(g->time * 4.0f);
	text_centred(r, "R TO FLY IT AGAIN      ENTER FOR THE STAR MAP", zp_v2(w * 0.5f, h - 70 * s), 16 * s,
	             zp_mix(zp_hex(0x337755, 1.0f), zp_hex(0x88FFCC, 1.0f), a), 1.4f * s, false);
}

bool zp_game_draw(zp_game* g, draw_recorder* rec, ld_rect bounds)
{
	const dd_arena_mark mark = dd_arena_save(&g->frame);
	zp_renderer* r = &g->r;
	zp_renderer_begin(r, rec, bounds, &g->frame);

	/* After a refused landing there is no planet, so the title is drawn on the star map's open sky as well. */
	if (g->mode == ZP_MODE_GRID || !g->level_ready)
	{
		/* The star map is drawn on open sky, well above any planet, drifting slowly back and forth across it: the sky is only as wide as the map. */
		const float mid = (g->field.min.x + g->field.max.x) * 0.5f;
		const float reach = zp_maxf(1.0f, (g->field.max.x - g->field.min.x) * 0.4f);
		zp_renderer_set_camera(r, zp_v2(mid + sinf(g->time * kMapDrift / reach) * reach, g->terrain.surface_y + 140.0f),
		                       60.0f);
		zp_draw_sky(r, &g->terrain, g->time);
		if (g->mode == ZP_MODE_TITLE)
		{
			render_title(g);
		}
		else
		{
			render_grid(g);
		}
		zp_renderer_end(r);
		const bool whole = !g->frame.failed;
		dd_arena_restore(&g->frame, mark);
		return whole;
	}

	zp_renderer_set_camera(r, zp_add2(g->cam_pos, g->shake_offset), g->cam_dist);
	zp_lamp_set lights;
	gather_lights(g, &lights);
	zp_terrain_look look;
	memset(&look, 0, sizeof look);
	look.time = g->time;
	look.meltdown = g->meltdown_vis;
	look.edge = zp_mix(ink_edge(), ink_edge_hot(), g->meltdown_vis);
	look.edge_width = kEdgeWidth;
	look.lamps = lights.lamps;
	look.lamp_count = lights.count;

	zp_draw_sky(r, &g->terrain, g->time);
	zp_draw_terrain(r, &g->terrain, &look);
	zp_draw_boundary(r, &g->terrain, &look);
	render_world(g);
	render_darkness(g);
	render_effects(g);
	if (g->flash > 0.0f)
	{
		zp_renderer_rect(r, 0, 0, zp_renderer_width(r), zp_renderer_height(r), zp_ocs3(g->flash_col, g->flash * 0.42f));
	}

	if (g->mode == ZP_MODE_TITLE)
	{
		render_title(g);
	}
	else if (g->mode == ZP_MODE_RESULTS)
	{
		render_results(g);
	}
	else
	{
		render_hud(g);
	}
	zp_renderer_end(r);
	const bool whole = !g->frame.failed;
	dd_arena_restore(&g->frame, mark);
	return whole;
}
