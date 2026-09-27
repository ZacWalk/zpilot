/* zpilot - audio cues and continuous channel state emitted by the simulation and consumed by the synthesiser. */
#ifndef ZP_AUDIO_H
#define ZP_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

typedef enum zp_sfx
{
	ZP_SFX_SHOT,
	ZP_SFX_ENEMY_SHOT,
	ZP_SFX_EXPLODE_SMALL,
	ZP_SFX_EXPLODE_BIG,
	ZP_SFX_PICKUP,
	ZP_SFX_LATCH,
	ZP_SFX_UNLATCH,
	ZP_SFX_HULL_HIT,
	ZP_SFX_SHIELD_HIT,
	ZP_SFX_REACTOR_HIT,
	ZP_SFX_ALARM,
	ZP_SFX_TICK,
	ZP_SFX_UI,
	ZP_SFX_LAUNCH,
	ZP_SFX_COUNT
} zp_sfx;

typedef struct zp_audio_event
{
	zp_sfx id;
	float pitch;
	float gain;
	float delay;
} zp_audio_event;

typedef struct zp_audio_state
{
	float thrust;
	float tractor;
	float tractor_tension;
	float field;             /* how hard the field is pushing: the hum */
	int32_t music_intensity; /* 0 menu, 1 calm, 2 alert, 3 meltdown */
	uint32_t music_seed;
	bool muted;
} zp_audio_state;

#endif
