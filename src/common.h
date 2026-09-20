/* zpilot - shared math, RNG and noise primitives. The arithmetic keeps the order of operations the recorded simulation and
   the terrain were generated with, so they come out bit for bit the same on every build. */
#ifndef ZP_COMMON_H
#define ZP_COMMON_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>

static const float ZP_PI = 3.14159265358979323846f;
static const float ZP_TAU = 6.28318530717958647692f;
static const float ZP_SQRT2 = 1.41421356237309504880f;

typedef struct zp_vec2
{
	float x, y;
} zp_vec2;

typedef struct zp_vec3
{
	float x, y, z;
} zp_vec3;

typedef struct zp_vec4
{
	float x, y, z, w;
} zp_vec4;

static inline float zp_clampf(float v, float a, float b)
{
	return v < a ? a : (v > b ? b : v);
}

static inline float zp_saturatef(float v)
{
	return zp_clampf(v, 0.0f, 1.0f);
}

static inline float zp_lerpf(float a, float b, float t)
{
	return a + (b - a) * t;
}

/* Equal operands give the first, which matters for signed zero. */
static inline float zp_minf(float a, float b)
{
	return b < a ? b : a;
}

static inline float zp_maxf(float a, float b)
{
	return a < b ? b : a;
}

static inline int32_t zp_mini(int32_t a, int32_t b)
{
	return b < a ? b : a;
}

static inline int32_t zp_maxi(int32_t a, int32_t b)
{
	return a < b ? b : a;
}

static inline size_t zp_min_sz(size_t a, size_t b)
{
	return b < a ? b : a;
}

/* Frame-rate independent approach factor for exponential smoothing. */
static inline float zp_damp(float rate, float dt)
{
	return 1.0f - expf(-rate * dt);
}

static inline zp_vec2 zp_v2(float x, float y)
{
	zp_vec2 v = {x, y};
	return v;
}

static inline zp_vec3 zp_v3(float x, float y, float z)
{
	zp_vec3 v = {x, y, z};
	return v;
}

static inline zp_vec4 zp_v4(float x, float y, float z, float w)
{
	zp_vec4 v = {x, y, z, w};
	return v;
}

static inline zp_vec2 zp_add2(zp_vec2 a, zp_vec2 b)
{
	return zp_v2(a.x + b.x, a.y + b.y);
}

static inline zp_vec2 zp_sub2(zp_vec2 a, zp_vec2 b)
{
	return zp_v2(a.x - b.x, a.y - b.y);
}

static inline zp_vec2 zp_mul2(zp_vec2 a, float s)
{
	return zp_v2(a.x * s, a.y * s);
}

static inline zp_vec2 zp_div2(zp_vec2 a, float s)
{
	return zp_v2(a.x / s, a.y / s);
}

static inline zp_vec2 zp_neg2(zp_vec2 a)
{
	return zp_v2(-a.x, -a.y);
}

static inline float zp_dot2(zp_vec2 a, zp_vec2 b)
{
	return a.x * b.x + a.y * b.y;
}

static inline float zp_cross2(zp_vec2 a, zp_vec2 b)
{
	return a.x * b.y - a.y * b.x;
}

static inline float zp_length_sq2(zp_vec2 a)
{
	return a.x * a.x + a.y * a.y;
}

static inline float zp_length2(zp_vec2 a)
{
	return sqrtf(a.x * a.x + a.y * a.y);
}

static inline zp_vec2 zp_normalize2(zp_vec2 a)
{
	const float l = zp_length2(a);
	return l > 1e-8f ? zp_div2(a, l) : zp_v2(0, 0);
}

static inline zp_vec2 zp_perp2(zp_vec2 a)
{
	return zp_v2(-a.y, a.x);
}

static inline zp_vec2 zp_rotate2(zp_vec2 v, float ang)
{
	const float c = cosf(ang), s = sinf(ang);
	return zp_v2(v.x * c - v.y * s, v.x * s + v.y * c);
}

static inline zp_vec2 zp_from_angle(float a)
{
	return zp_v2(cosf(a), sinf(a));
}

static inline zp_vec2 zp_lerp2(zp_vec2 a, zp_vec2 b, float t)
{
	return zp_add2(a, zp_mul2(zp_sub2(b, a), t));
}

static inline zp_vec3 zp_add3(zp_vec3 a, zp_vec3 b)
{
	return zp_v3(a.x + b.x, a.y + b.y, a.z + b.z);
}

static inline zp_vec3 zp_sub3(zp_vec3 a, zp_vec3 b)
{
	return zp_v3(a.x - b.x, a.y - b.y, a.z - b.z);
}

static inline zp_vec3 zp_mul3(zp_vec3 a, float s)
{
	return zp_v3(a.x * s, a.y * s, a.z * s);
}

static inline zp_vec3 zp_div3(zp_vec3 a, float s)
{
	return zp_v3(a.x / s, a.y / s, a.z / s);
}

static inline float zp_dot3(zp_vec3 a, zp_vec3 b)
{
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline zp_vec3 zp_normalize3(zp_vec3 a)
{
	const float l = sqrtf(zp_dot3(a, a));
	return l > 1e-8f ? zp_div3(a, l) : zp_v3(0, 0, 0);
}

static inline zp_vec3 zp_lerp3(zp_vec3 a, zp_vec3 b, float t)
{
	return zp_add3(a, zp_mul3(zp_sub3(b, a), t));
}

static inline zp_vec4 zp_lerp4(zp_vec4 a, zp_vec4 b, float t)
{
	return zp_v4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

static inline zp_vec3 zp_xyz4(zp_vec4 a)
{
	return zp_v3(a.x, a.y, a.z);
}

static inline zp_vec4 zp_from_v3(zp_vec3 a, float w)
{
	return zp_v4(a.x, a.y, a.z, w);
}

/* Quaternions as xyzw, for spinning debris. */
static inline zp_vec4 zp_quat_from_axis_angle(zp_vec3 axis, float ang)
{
	const zp_vec3 a = zp_normalize3(axis);
	const float s = sinf(ang * 0.5f);
	return zp_v4(a.x * s, a.y * s, a.z * s, cosf(ang * 0.5f));
}

static inline zp_vec4 zp_quat_mul(zp_vec4 a, zp_vec4 b)
{
	return zp_v4(a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
	             a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z);
}

/* Deterministic xorshift32, the game's one random source. Seeds of zero are replaced by one. */
typedef struct zp_rng
{
	uint32_t s;
} zp_rng;

static inline zp_rng zp_rng_make(uint32_t seed)
{
	zp_rng r;
	r.s = seed ? seed : 1u;
	return r;
}

static inline uint32_t zp_rng_next(zp_rng* r)
{
	uint32_t s = r->s;
	s ^= s << 13;
	s ^= s >> 17;
	s ^= s << 5;
	r->s = s;
	return s;
}

static inline float zp_rng_f01(zp_rng* r)
{
	return (float)(zp_rng_next(r) >> 8) * (1.0f / 16777216.0f);
}

static inline float zp_rng_range(zp_rng* r, float a, float b)
{
	return a + (b - a) * zp_rng_f01(r);
}

static inline int32_t zp_rng_range_i(zp_rng* r, int32_t a, int32_t b)
{
	return a + (int32_t)(zp_rng_next(r) % (uint32_t)(b - a + 1));
}

static inline float zp_rng_signed1(zp_rng* r)
{
	return zp_rng_f01(r) * 2.0f - 1.0f;
}

static inline zp_vec2 zp_rng_unit_vec(zp_rng* r)
{
	const float a = zp_rng_f01(r) * ZP_TAU;
	return zp_v2(cosf(a), sinf(a));
}

/* The unit vector is drawn before the radius: the order the generated worlds depend on. */
static inline zp_vec2 zp_rng_in_disc(zp_rng* r)
{
	const zp_vec2 dir = zp_rng_unit_vec(r);
	return zp_mul2(dir, sqrtf(zp_rng_f01(r)));
}

/* Integer hash to [0, 1). */
static inline float zp_hash2(int32_t x, int32_t y, uint32_t seed)
{
	uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + seed * 2246822519u;
	h = (h ^ (h >> 13)) * 1274126177u;
	h ^= h >> 16;
	return (float)(h >> 8) * (1.0f / 16777216.0f);
}

static inline float zp_value_noise(float x, float y, uint32_t seed)
{
	const int32_t xi = (int32_t)floorf(x), yi = (int32_t)floorf(y);
	const float fx = x - (float)xi, fy = y - (float)yi;
	const float ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
	const float a = zp_hash2(xi, yi, seed), b = zp_hash2(xi + 1, yi, seed);
	const float c = zp_hash2(xi, yi + 1, seed), d = zp_hash2(xi + 1, yi + 1, seed);
	return zp_lerpf(zp_lerpf(a, b, ux), zp_lerpf(c, d, ux), uy) * 2.0f - 1.0f;
}

static inline float zp_fbm(float x, float y, int32_t octaves, uint32_t seed)
{
	float sum = 0, amp = 1, freq = 1, norm = 0;
	for (int32_t i = 0; i < octaves; ++i)
	{
		sum += zp_value_noise(x * freq, y * freq, seed + (uint32_t)i * 7919u) * amp;
		norm += amp;
		amp *= 0.5f;
		freq *= 2.03f;
	}
	return sum / norm;
}

static inline zp_vec3 zp_hsv(float h, float s, float v)
{
	h = h - floorf(h);
	const float r = fabsf(h * 6.0f - 3.0f) - 1.0f;
	const float g = 2.0f - fabsf(h * 6.0f - 2.0f);
	const float b = 2.0f - fabsf(h * 6.0f - 4.0f);
	return zp_v3(v * zp_lerpf(1.0f, zp_saturatef(r), s), v * zp_lerpf(1.0f, zp_saturatef(g), s),
	             v * zp_lerpf(1.0f, zp_saturatef(b), s));
}

#endif
