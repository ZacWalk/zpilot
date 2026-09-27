/* zpilot - compact 2D rigid body engine. Circles and convex polygons collide with each other and with the cavern's signed
   field, held together by joints that can be torn apart. Everything runs on a fixed step in a fixed order, so a given seed plus
   a given input trace always plays out the same way.

   A world's bodies, joints and contacts are lists in the level's arena; they are reached by index, which is what keeps a
   body's number stable when the list grows. */
#ifndef ZP_PHYSICS_H
#define ZP_PHYSICS_H

#include "common.h"
#include "field.h"

enum
{
	ZP_MAX_VERTS = 8
};

typedef enum zp_shape_kind
{
	ZP_SHAPE_CIRCLE = 0,
	ZP_SHAPE_POLY = 1
} zp_shape_kind;

typedef struct zp_shape
{
	int32_t kind;
	float radius; /* circle radius, or the contact skin of a polygon */
	int32_t count;
	zp_vec2 v[ZP_MAX_VERTS];
	zp_vec2 n[ZP_MAX_VERTS]; /* outward normal of edge v[i] -> v[i+1] */
	float bound;             /* radius of the bounding circle, for broad phase */
} zp_shape;

zp_shape zp_make_circle(float r);
zp_shape zp_make_box(float half_w, float half_h);
zp_shape zp_make_poly(const zp_vec2* pts, int32_t count); /* counter clockwise */

enum
{
	ZP_BF_STATIC = 1u << 0,
	ZP_BF_NO_TERRAIN = 1u << 1,
	ZP_BF_NO_GRAVITY = 1u << 2,
	ZP_BF_NO_SLEEP = 1u << 3,
	ZP_BF_FIXED_ROT = 1u << 4
};

typedef struct zp_body
{
	zp_vec2 pos, vel;
	float ang, ang_vel;
	zp_shape shape;

	float mass, inv_mass, inertia, inv_i;
	float restitution, friction;
	float lin_damp, ang_damp;
	float gravity_scale;
	uint32_t flags;

	bool alive;
	bool asleep;
	float sleep_time;

	zp_vec2 force;
	float torque;

	/* Largest contact impulse seen during the last step. The game reads this for hull damage, dust and audio, so impacts
	   never need a special case. */
	float impact;
	zp_vec2 impact_pos, impact_normal;
} zp_body;

/* A body as the game declares it before AddBody: the defaults every field of a new body has. */
zp_body zp_body_make(void);
static inline bool zp_body_static(const zp_body* b)
{
	return (b->flags & ZP_BF_STATIC) != 0;
}
static inline zp_vec2 zp_body_to_world(const zp_body* b, zp_vec2 local)
{
	return zp_add2(b->pos, zp_rotate2(local, b->ang));
}
static inline zp_vec2 zp_body_vel_at(const zp_body* b, zp_vec2 world)
{
	zp_vec2 r = zp_sub2(world, b->pos);
	return zp_add2(b->vel, zp_v2(-b->ang_vel * r.y, b->ang_vel * r.x));
}

typedef enum zp_joint_kind
{
	ZP_JOINT_DISTANCE = 0,
	ZP_JOINT_PIN = 1
} zp_joint_kind;

typedef struct zp_joint
{
	int32_t kind;
	int32_t a, b; /* b < 0 anchors to the world */
	zp_vec2 local_a, local_b;
	float rest;
	bool rope;           /* distance joints that only resist stretching */
	float break_impulse; /* 0 means it never breaks */
	bool alive;
	bool just_broke;
	float load; /* impulse carried last step, for creaking visuals */
	zp_vec2 accum;
	float accum_scalar;
} zp_joint;

typedef struct zp_contact
{
	int32_t a, b; /* b < 0 means terrain */
	zp_vec2 p, n;
	float depth;
	float mass_n, mass_t, bias, rel_n;
	float restitution, friction;
	float imp_n, imp_t;
} zp_contact;

typedef struct zp_world
{
	const zp_field* field;
	zp_vec2 gravity;
	zp_list bodies;      /* zp_body */
	zp_list joints;      /* zp_joint */
	zp_list contacts;    /* zp_contact: rebuilt each step */
	zp_list free_bodies; /* int32_t */
	zp_list free_joints; /* int32_t */
	dd_arena* arena;     /* the level's: where the lists grow */
} zp_world;

void zp_world_reset(zp_world* w, dd_arena* arena, const zp_field* field, zp_vec2 gravity);
static inline int32_t zp_world_body_count(const zp_world* w)
{
	return (int32_t)w->bodies.len;
}
static inline zp_body* zp_world_body(zp_world* w, int32_t i)
{
	return &((zp_body*)w->bodies.p)[(size_t)i];
}
static inline const zp_body* zp_world_body_c(const zp_world* w, int32_t i)
{
	return &((const zp_body*)w->bodies.p)[(size_t)i];
}
static inline bool zp_world_valid(const zp_world* w, int32_t i)
{
	return i >= 0 && (size_t)i < w->bodies.len && zp_world_body_c(w, i)->alive;
}
static inline zp_joint* zp_world_joint(zp_world* w, int32_t j)
{
	return &((zp_joint*)w->joints.p)[(size_t)j];
}
static inline int32_t zp_world_joint_count(const zp_world* w)
{
	return (int32_t)w->joints.len;
}

/* Returns the body's slot: a freed one reused first, else the next; -1 where the world's arena refuses, which sets its failed
   flag. The joints return a joint's slot, or -1 the same way. */
int32_t zp_world_add_body(zp_world* w, zp_body b, float density);
/* Wakes every other body, as any of them may have been resting on this one, or on one that was. */
void zp_world_remove_body(zp_world* w, int32_t i);
/* The distance from p to the body's surface, a polygon's contact skin included: negative inside. The nearest point of the
   surface and the direction out of it are written where asked for. */
float zp_body_gap(const zp_body* b, zp_vec2 p, zp_vec2* point, zp_vec2* normal);
/* Whether a circle meets the body's shape, a polygon's contact skin included. */
bool zp_body_touches_circle(const zp_body* b, zp_vec2 centre, float radius);
int32_t zp_world_add_distance(zp_world* w, int32_t a, int32_t b, zp_vec2 local_a, zp_vec2 local_b, float rest,
                              bool rope, float break_impulse);
int32_t zp_world_add_pin(zp_world* w, int32_t a, zp_vec2 world_point, float break_impulse);
void zp_world_remove_joint(zp_world* w, int32_t j);
void zp_world_wake(zp_world* w, int32_t i);
void zp_world_apply_impulse(zp_world* w, int32_t i, zp_vec2 impulse, zp_vec2 at);
void zp_world_apply_force(zp_world* w, int32_t i, zp_vec2 f);
/* A force for this step at a world point, turning the body as well; wakes it. */
void zp_world_apply_force_at(zp_world* w, int32_t i, zp_vec2 f, zp_vec2 at);
/* Radial shove with a smooth falloff. Blocked by rock, so a charge set off around a corner shakes the walls and nothing else. */
void zp_world_apply_blast(zp_world* w, zp_vec2 centre, float radius, float impulse);
void zp_world_step(zp_world* w, float dt);

#endif
