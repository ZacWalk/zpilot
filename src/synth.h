/* zpilot - procedural audio. Every sound is synthesised at runtime: no wav files, no samples. Includes a generative sequencer for
   the soundtrack. The synthesiser renders on a thread of its own into a libdesktop audio stream. */
#ifndef ZP_SYNTH_H
#define ZP_SYNTH_H

#include <stdbool.h>
#include <stdint.h>

#include "audio.h"
#include "common.h"
#include "libdesktop/base.h"
#include "libdesktop/platform/audio.h"
#include "libdesktop/sys/atomic.h"
#include "libdesktop/sys/sync.h"
#include "libdesktop/sys/thread.h"

enum
{
	ZP_SYNTH_RATE = 44100,
	ZP_SYNTH_BLOCK_FRAMES = 512,
	ZP_SYNTH_BLOCKS = 4,
	ZP_SYNTH_VOICES = 40,
	ZP_SYNTH_DELAY = 22050,
	ZP_SYNTH_QUEUE = 128,
	/* Delayed cues waiting for their time. A cue is due within a few hundred milliseconds of being played, so this holds the
	   longest burst the game plays with room to spare. */
	ZP_SYNTH_SCHEDULED = 512,
	ZP_SYNTH_MOTIF = 23
};

/* Converts one renderer-independent sample to the stream's signed PCM16 contract. The float mixer clips before rounding, so -1 and
   +1 map symmetrically to the largest representable magnitude it emitted. */
int16_t zp_audio_sample_to_pcm16(float sample);

typedef struct zp_voice
{
	bool active;
	int32_t wave; /* 0 saw, 1 pulse, 2 tri, 3 noise, 4 sine, 5 fm */
	float phase, phase2;
	float f0, f1, f_time;
	float t, dur;
	float attack, decay, sustain, release;
	float gain, pw;
	float cut0, cut1, res;
	float lp1, lp2, bp;
	float vib_rate, vib_depth;
	float fm_ratio, fm_depth;
	float pan, send;
	bool pluck; /* decays on a curve: front-loaded, like a plucked string */
	bool duck;  /* on the music bus, so the kick can push it aside */
	uint32_t rng_state;
} zp_voice;

typedef struct zp_pending
{
	int32_t id;
	float pitch, gain, delay;
} zp_pending;

typedef struct zp_synth
{
	/* Shared with the game's thread: every field below until the thread's own state is written under `lock`. */
	sys_mutex lock;
	bool muted;
	float thrust, tractor, tension, field;
	int32_t intensity;
	uint32_t music_seed;
	zp_pending queue[ZP_SYNTH_QUEUE];
	size_t queue_len;

	/* The thread's own. */
	pf_audio_stream stream;
	bool stream_open;
	sys_thread thread;
	bool thread_running;
	uint32_t stop;         /* set to end the thread; read and written through sys_atomic */
	uint32_t audio_failed; /* set once the stream has failed; read through sys_atomic */
	zp_voice voices[ZP_SYNTH_VOICES];
	float blocks[ZP_SYNTH_BLOCKS][ZP_SYNTH_BLOCK_FRAMES * 2];
	uint8_t pcm[ZP_SYNTH_BLOCK_FRAMES * 2 * 2]; /* little-endian 16-bit samples, the stream's format */
	int32_t block_index;
	bool pending_block;

	float thrust_phase, thrust_lp, thrust_level, rumble_phase;
	float tractor_phase, tractor_level, tractor_vib;
	float field_phase, field_level;
	uint32_t noise_state;

	float delay_l[ZP_SYNTH_DELAY], delay_r[ZP_SYNTH_DELAY];
	int32_t delay_pos;
	float duck, duck_gain;

	/* Delayed cues, waiting for their time in the stream. */
	zp_pending scheduled[ZP_SYNTH_SCHEDULED];
	size_t scheduled_len;

	double step_accum;
	int32_t step;
	uint32_t last_seed;
	int32_t motif_a[ZP_SYNTH_MOTIF];
	int32_t motif_b[ZP_SYNTH_MOTIF];
	int32_t song_transpose;
	zp_rng music_rng;
} zp_synth;

/* Opens the stream and starts the thread; false when there is no audio, and the game goes on silently. */
bool zp_synth_init(zp_synth* s, const dd_allocator* alloc);
void zp_synth_shutdown(zp_synth* s);
bool zp_synth_audio_failed(zp_synth* s);

void zp_synth_play(zp_synth* s, zp_sfx id, float pitch, float gain, float delay);
void zp_synth_set_thrust(zp_synth* s, float amount);
void zp_synth_set_tractor(zp_synth* s, float amount, float tension);
void zp_synth_set_field(zp_synth* s, float amount);
/* intensity: 0 menu, 1 calm, 2 alert, 3 meltdown. */
void zp_synth_set_music(zp_synth* s, int32_t intensity, uint32_t seed);
void zp_synth_set_muted(zp_synth* s, bool muted);
bool zp_synth_muted(zp_synth* s);

#endif
