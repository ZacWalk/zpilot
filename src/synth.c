/* zpilot - the synthesiser: voices, the generative sequencer and the mixer. The rendering arithmetic is the game's own; the
   thread and the stream are libdesktop's. */
#include "synth.h"

#include <string.h>

/* How far the kick pushes the pitched parts down, and how fast it lets go: enough to hear the low end pulse, not enough to hear
   a compressor pump. */
static const float kDuckDepth = 0.30f;
static const float kDuckRelease = 0.11f; /* seconds */

/* The thread is woken to stop, so a wait for room ends with the loop. */
static const uint32_t kWaitForRoomMs = 100;

int16_t zp_audio_sample_to_pcm16(float sample)
{
	const float finite = isfinite(sample) ? sample : 0.0f;
	return (int16_t)lrintf(zp_clampf(finite, -1.0f, 1.0f) * 32767.0f);
}

static float noise_from(uint32_t* s)
{
	*s ^= *s << 13;
	*s ^= *s >> 17;
	*s ^= *s << 5;
	return ((float)(*s >> 8) * (1.0f / 8388608.0f)) - 1.0f;
}

static float midi_to_hz(float n)
{
	return 440.0f * powf(2.0f, (n - 69.0f) / 12.0f);
}

/* Band limited step residual. A naive saw or pulse folds its upper harmonics back down as inharmonic fizz once a note climbs
   past a few hundred hertz. */
static float poly_blep(float t, float dt)
{
	if (t < dt)
	{
		t /= dt;
		return t + t - t * t - 1.0f;
	}
	if (t > 1.0f - dt)
	{
		t = (t - 1.0f) / dt;
		return t * t + t + t + 1.0f;
	}
	return 0.0f;
}

/* The defaults a voice starts from: the member initialisers of the game's voice, not zero. */
static void voice_reset(zp_voice* v)
{
	memset(v, 0, sizeof *v);
	v->f0 = 440.0f;
	v->f1 = 440.0f;
	v->f_time = 0.1f;
	v->dur = 0.3f;
	v->attack = 0.004f;
	v->decay = 0.2f;
	v->release = 0.08f;
	v->gain = 0.25f;
	v->pw = 0.5f;
	v->cut0 = 1.0f;
	v->cut1 = 0.25f;
	v->res = 0.15f;
	v->fm_ratio = 2.0f;
	v->pan = 0.5f;
	v->send = 0.25f;
	v->rng_state = 1;
}

/* The first inactive voice; failing that, the oldest one, which is cut off. */
static zp_voice* alloc_voice(zp_synth* s)
{
	zp_voice* oldest = NULL;
	for (int32_t i = 0; i < ZP_SYNTH_VOICES; ++i)
	{
		zp_voice* v = &s->voices[i];
		if (!v->active)
		{
			voice_reset(v);
			v->rng_state = (uint32_t)i * 2654435761u + 17u;
			return v;
		}
		if (!oldest || v->t > oldest->t)
		{
			oldest = v;
		}
	}
	const uint32_t keep = oldest->rng_state;
	voice_reset(oldest);
	oldest->rng_state = keep ? keep : 7u;
	return oldest;
}

static void trigger(zp_synth* s, zp_sfx id, float pitch, float gain)
{
	zp_voice* v = alloc_voice(s);
	v->active = true;

	switch (id)
	{
		/* clang-format off */
	case ZP_SFX_SHOT:
		v->wave = 5;
		v->f0 = 1500 * pitch; v->f1 = 260 * pitch; v->f_time = 0.08f;
		v->fm_ratio = 1.51f; v->fm_depth = 2.2f;
		v->attack = 0.001f; v->decay = 0.10f; v->dur = 0.10f; v->release = 0.05f;
		v->cut0 = 1.0f; v->cut1 = 0.45f; v->gain = 0.20f * gain; v->send = 0.30f;
		break;
	case ZP_SFX_ENEMY_SHOT:
		v->wave = 1; v->pw = 0.28f;
		v->f0 = 760 * pitch; v->f1 = 150 * pitch; v->f_time = 0.10f;
		v->attack = 0.002f; v->decay = 0.13f; v->dur = 0.13f; v->release = 0.06f;
		v->cut0 = 0.85f; v->cut1 = 0.30f; v->gain = 0.15f * gain; v->send = 0.35f;
		break;
	case ZP_SFX_EXPLODE_SMALL:
		v->wave = 3;
		v->attack = 0.001f; v->decay = 0.38f; v->dur = 0.38f; v->release = 0.20f;
		v->cut0 = 0.85f; v->cut1 = 0.06f; v->res = 0.35f;
		v->gain = 0.32f * gain; v->send = 0.45f;
		break;
	case ZP_SFX_EXPLODE_BIG:
	{
		v->wave = 3;
		v->attack = 0.001f; v->decay = 1.25f; v->dur = 1.25f; v->release = 0.6f;
		v->cut0 = 0.75f; v->cut1 = 0.015f; v->res = 0.42f;
		v->gain = 0.45f * gain; v->send = 0.6f;
		zp_voice* b = alloc_voice(s);
		b->active = true;
		b->wave = 4;
		b->f0 = 110 * pitch; b->f1 = 26 * pitch; b->f_time = 0.9f;
		b->attack = 0.002f; b->decay = 1.1f; b->dur = 1.1f; b->release = 0.4f;
		b->cut0 = 0.6f; b->cut1 = 0.2f; b->gain = 0.5f * gain; b->send = 0.3f;
		break;
	}
	case ZP_SFX_PICKUP:
		v->wave = 4;
		v->f0 = 620 * pitch; v->f1 = 1560 * pitch; v->f_time = 0.13f;
		v->attack = 0.004f; v->decay = 0.22f; v->dur = 0.22f; v->release = 0.15f;
		v->cut0 = 1.0f; v->cut1 = 0.8f; v->gain = 0.18f * gain; v->send = 0.5f;
		break;
	case ZP_SFX_LATCH:
		v->wave = 1; v->pw = 0.4f;
		v->f0 = 140 * pitch; v->f1 = 420 * pitch; v->f_time = 0.12f;
		v->attack = 0.003f; v->decay = 0.18f; v->dur = 0.18f; v->release = 0.1f;
		v->cut0 = 0.7f; v->cut1 = 0.5f; v->gain = 0.20f * gain; v->send = 0.4f;
		break;
	case ZP_SFX_UNLATCH:
		v->wave = 1; v->pw = 0.4f;
		v->f0 = 420 * pitch; v->f1 = 130 * pitch; v->f_time = 0.12f;
		v->attack = 0.003f; v->decay = 0.16f; v->dur = 0.16f; v->release = 0.1f;
		v->cut0 = 0.7f; v->cut1 = 0.4f; v->gain = 0.18f * gain; v->send = 0.4f;
		break;
	case ZP_SFX_HULL_HIT:
		v->wave = 3;
		v->attack = 0.001f; v->decay = 0.22f; v->dur = 0.22f; v->release = 0.15f;
		v->cut0 = 0.55f; v->cut1 = 0.08f; v->res = 0.45f;
		v->gain = 0.36f * gain; v->send = 0.4f;
		break;
	case ZP_SFX_SHIELD_HIT:
		v->wave = 4;
		v->f0 = 1500 * pitch; v->f1 = 520 * pitch; v->f_time = 0.22f;
		v->vib_rate = 24.0f; v->vib_depth = 0.05f;
		v->attack = 0.002f; v->decay = 0.30f; v->dur = 0.30f; v->release = 0.2f;
		v->cut0 = 1.0f; v->cut1 = 0.6f; v->gain = 0.22f * gain; v->send = 0.6f;
		break;
	case ZP_SFX_REACTOR_HIT:
		v->wave = 5;
		v->f0 = 340 * pitch; v->f1 = 70 * pitch; v->f_time = 0.3f;
		v->fm_ratio = 2.51f; v->fm_depth = 4.5f;
		v->attack = 0.002f; v->decay = 0.42f; v->dur = 0.42f; v->release = 0.25f;
		v->cut0 = 0.8f; v->cut1 = 0.15f; v->gain = 0.34f * gain; v->send = 0.5f;
		break;
	case ZP_SFX_ALARM:
		v->wave = 1; v->pw = 0.5f;
		v->f0 = 980 * pitch; v->f1 = 660 * pitch; v->f_time = 0.3f;
		v->attack = 0.01f; v->decay = 0.05f; v->sustain = 0.7f; v->dur = 0.34f;
		v->release = 0.12f;
		v->cut0 = 0.8f; v->cut1 = 0.5f; v->gain = 0.20f * gain; v->send = 0.5f;
		break;
	case ZP_SFX_TICK:
		v->wave = 1; v->pw = 0.2f;
		v->f0 = 1750 * pitch; v->f1 = 1500 * pitch; v->f_time = 0.05f;
		v->attack = 0.001f; v->decay = 0.06f; v->dur = 0.06f; v->release = 0.04f;
		v->cut0 = 1.0f; v->cut1 = 0.9f; v->gain = 0.14f * gain; v->send = 0.3f;
		break;
	case ZP_SFX_UI:
		v->wave = 2;
		v->f0 = 520 * pitch; v->f1 = 990 * pitch; v->f_time = 0.05f;
		v->attack = 0.002f; v->decay = 0.10f; v->dur = 0.10f; v->release = 0.06f;
		v->cut0 = 1.0f; v->cut1 = 0.8f; v->gain = 0.16f * gain; v->send = 0.4f;
		break;
	case ZP_SFX_LAUNCH:
		v->wave = 0;
		v->f0 = 90 * pitch; v->f1 = 1200 * pitch; v->f_time = 1.1f;
		v->attack = 0.05f; v->decay = 0.2f; v->sustain = 0.6f; v->dur = 1.1f;
		v->release = 0.4f;
		v->cut0 = 0.4f; v->cut1 = 1.0f; v->gain = 0.24f * gain; v->send = 0.6f;
		break;
	case ZP_SFX_COUNT:
		v->active = false;
		break;
		/* clang-format on */
	}
}

static void render_voice(zp_voice* v, float* out_l, float* out_r, float* out_send)
{
	const float sr = (float)ZP_SYNTH_RATE;

	float e;
	const float ad = v->attack + v->decay;
	if (v->t < v->attack)
	{
		e = v->attack > 0 ? v->t / v->attack : 1.0f;
	}
	else if (v->t < ad)
	{
		float k = 1.0f - (v->t - v->attack) / zp_maxf(v->decay, 1e-5f);
		if (v->pluck)
		{
			k *= k;
		}
		e = v->sustain + (1.0f - v->sustain) * k;
	}
	else if (v->t < v->dur)
	{
		e = v->sustain;
	}
	else
	{
		e = v->sustain * zp_saturatef(1.0f - (v->t - v->dur) / zp_maxf(v->release, 1e-5f));
	}
	/* With no sustain the voice is silent from here on. Holding it through an inaudible release only forces the allocator to cut
	   off one still sounding. */
	if (v->t > zp_maxf(v->dur, ad) + v->release || (v->sustain <= 0.0f && v->t >= ad))
	{
		v->active = false;
		return;
	}

	const float u = zp_saturatef(v->f_time > 0 ? v->t / v->f_time : 1.0f);
	float freq = v->f0 * powf(zp_maxf(v->f1, 1.0f) / zp_maxf(v->f0, 1.0f), u);
	if (v->vib_depth > 0)
	{
		freq *= 1.0f + sinf(ZP_TAU * v->vib_rate * v->t) * v->vib_depth;
	}

	const float dt = zp_clampf(freq / sr, 1e-6f, 0.5f);
	v->phase += freq / sr;
	if (v->phase >= 1.0f)
	{
		v->phase -= floorf(v->phase);
	}
	v->phase2 += freq * v->fm_ratio / sr;
	if (v->phase2 >= 1.0f)
	{
		v->phase2 -= floorf(v->phase2);
	}

	float o = 0;
	switch (v->wave)
	{
	case 0: o = v->phase * 2.0f - 1.0f - poly_blep(v->phase, dt); break;
	case 1:
	{
		float fall = v->phase - v->pw;
		if (fall < 0.0f)
		{
			fall += 1.0f;
		}
		o = (v->phase < v->pw ? 1.0f : -1.0f) + poly_blep(v->phase, dt) - poly_blep(fall, dt);
		break;
	}
	case 2: o = 4.0f * fabsf(v->phase - 0.5f) - 1.0f; break;
	case 3: o = noise_from(&v->rng_state); break;
	case 4: o = sinf(ZP_TAU * v->phase); break;
	default: o = sinf(ZP_TAU * v->phase + v->fm_depth * sinf(ZP_TAU * v->phase2)); break;
	}

	const float total = zp_maxf(v->dur, ad) + v->release;
	const float cut_n = zp_lerpf(v->cut0, v->cut1, zp_saturatef(v->t / zp_maxf(total, 1e-4f)));
	const float fc = 60.0f * powf(300.0f, zp_saturatef(cut_n));
	float a = 1.0f - expf(-ZP_TAU * fc / sr);
	a = zp_clampf(a, 0.0005f, 0.98f);

	const float x = o - zp_clampf(v->res, 0.0f, 0.48f) * 1.6f * v->lp2;
	v->lp1 += a * (x - v->lp1);
	v->lp2 += a * (v->lp1 - v->lp2);

	const float sample = v->lp2 * e * v->gain;
	*out_l += sample * (1.0f - v->pan);
	*out_r += sample * v->pan;
	*out_send += sample * v->send;

	v->t += 1.0f / sr;
}

/* ---- Music ----------------------------------------------------------------------------------------------------------- */

/* Chords are a bass root plus a four note voicing. `deg` is the root's place in the key, in scale steps from the tonic, so a
   motif can be moved onto the chord without ever leaving the key. */
typedef struct zp_chord
{
	int8_t root;
	int8_t deg;
	int8_t iv[4];
} zp_chord;

static const zp_chord kChords[8] = {
	{45, 0, {0, 3, 7, 12}},  /* 0  i        A minor */
	{41, -2, {0, 4, 7, 11}}, /* 1  VI maj7  F */
	{48, 2, {0, 4, 7, 10}},  /* 2  III7     C */
	{43, -1, {0, 4, 7, 12}}, /* 3  VII      G */
	{50, 3, {0, 3, 7, 10}},  /* 4  iv7      D minor */
	{40, -3, {0, 5, 7, 12}}, /* 5  Vsus     E sus4 */
	{47, 1, {0, 3, 6, 10}},  /* 6  ii-      B half diminished */
	{45, 0, {0, 3, 7, 14}},  /* 7  i add9 */
};

static const int32_t kTonic = 45; /* A, the key every chord root above sits in */
static const int32_t kScale[7] = {0, 2, 3, 5, 7, 8, 10};
static const int32_t kRest = -99;

/* One tracker row per bar. Sixteen bars of order list, and the textures change underneath the harmony, so the ear hears a tune
   rather than a two bar loop. */
typedef struct zp_song_row
{
	uint8_t chord, bass, arp, drum, lead;
} zp_song_row;

static const zp_song_row kSong[16] = {
	{0, 0, 1, 0, 0},                                                    /* A - intro, bass and pad only */
	{0, 0, 1, 1, 0}, {1, 1, 1, 1, 1}, {3, 1, 2, 1, 1}, {4, 0, 1, 2, 0}, /* B - lift */
	{2, 2, 2, 1, 2}, {1, 1, 2, 2, 1}, {5, 2, 3, 3, 1}, {0, 1, 2, 1, 2}, /* C - drive */
	{6, 1, 2, 1, 0}, {3, 2, 2, 2, 1}, {2, 2, 3, 2, 3}, {4, 1, 2, 1, 1}, /* D - turnaround */
	{1, 2, 2, 2, 2}, {5, 2, 3, 2, 3}, {7, 3, 1, 3, 0},
};

static const uint8_t kBassPat[4][16] = {
	{1, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 1, 0},
	{1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 0, 1, 0, 0, 1},
	{1, 0, 1, 0, 1, 0, 0, 1, 1, 0, 1, 0, 1, 0, 1, 1},
	{1, 1, 0, 1, 1, 0, 1, 1, 1, 1, 0, 1, 1, 0, 1, 1},
};
static const uint8_t kKickPat[4][16] = {
	{1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0},
	{1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0},
	{1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 0, 0, 1, 0},
	{1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 1, 1, 1},
};
static const uint8_t kSnarePat[4][16] = {
	{0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0},
	{0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1},
	{0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0},
	{0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 1},
};
static const uint8_t kHatPat[4][16] = {
	{0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0},
	{0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 1, 1, 0},
	{0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 1},
	{1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1},
};

static int32_t scale_semitones(int32_t step)
{
	const int32_t octave = step >= 0 ? step / 7 : -((6 - step) / 7);
	return octave * 12 + kScale[step - octave * 7];
}

static bool chord_tone(const zp_chord* ch, int32_t root, int32_t note)
{
	for (int32_t i = 0; i < 4; ++i)
	{
		const int32_t iv = ch->iv[i];
		if ((((note - root - iv) % 12) + 12) % 12 == 0)
		{
			return true;
		}
	}
	return false;
}

/* A voice for a pitched part. Every pitched part rides the music bus, so the kick can push it aside. */
static zp_voice* note(zp_synth* s, int32_t wave, float midi, float gain, float dur, float pw, float pan, float cut0,
                      float cut1, float send)
{
	zp_voice* v = alloc_voice(s);
	v->active = true;
	v->wave = wave;
	v->f0 = v->f1 = midi_to_hz(midi);
	v->f_time = 0.01f;
	v->pw = pw;
	v->attack = 0.004f;
	v->decay = dur;
	v->dur = dur;
	v->release = dur * 0.5f;
	v->gain = gain;
	v->cut0 = cut0;
	v->cut1 = cut1;
	v->res = 0.25f;
	v->pan = pan;
	v->send = send;
	v->duck = true;
	return v;
}

static void perc(zp_synth* s, float decay, float cut0, float cut1, float res, float gain, float pan, float send)
{
	zp_voice* v = alloc_voice(s);
	v->active = true;
	v->wave = 3;
	v->attack = 0.0006f;
	v->decay = decay;
	v->dur = decay;
	v->release = decay * 0.5f;
	v->cut0 = cut0;
	v->cut1 = cut1;
	v->res = res;
	v->gain = gain;
	v->pan = pan;
	v->send = send;
}

/* Two motifs per planet: walks that mostly move by step with the odd leap, which is what makes a line sound sung rather than
   rolled. Entries are scale steps, or kRest. */
static void walk_motif(int32_t* motif, zp_rng* r, float rests, int32_t lo, int32_t hi)
{
	int32_t at = 0;
	motif[0] = 0;
	for (int32_t i = 1; i < ZP_SYNTH_MOTIF; ++i)
	{
		if (zp_rng_f01(r) < rests)
		{
			motif[i] = kRest;
			continue;
		}
		const float u = zp_rng_f01(r);
		const int32_t move = u < 0.14f ? 0 : u < 0.64f ? 1 : u < 0.88f ? 2 : zp_rng_range_i(r, 3, 4);
		/* Leaning back toward the tonic keeps the line in one register. */
		const bool down = zp_rng_f01(r) < 0.5f + 0.07f * (float)at;
		at = zp_maxi(lo, zp_mini(hi, at + (down ? -move : move)));
		motif[i] = at;
	}
}

static void seed_motifs(zp_synth* s, uint32_t seed)
{
	zp_rng r = zp_rng_make(seed * 2654435761u + 7u);
	walk_motif(s->motif_a, &r, 0.30f, -3, 7);
	walk_motif(s->motif_b, &r, 0.42f, -5, 4);
	s->song_transpose = (int32_t)(seed % 5u) - 2;
}

/* The motif is in scale steps, so moving it onto the chord is a shift in the key and the line never leaves it. Strong beats land
   on a chord tone, and a note a semitone above one - the clash the ear hears as a wrong note - resolves down onto it. */
static int32_t melody(const zp_chord* ch, int32_t root, int32_t tonic, int32_t step, bool strong)
{
	static const int32_t kOffsets[7] = {0, -1, 1, -2, 2, -3, 3};
	const int32_t m = tonic + 24 + scale_semitones(step + ch->deg);
	if (strong)
	{
		for (int32_t i = 0; i < 7; ++i)
		{
			if (chord_tone(ch, root, m + kOffsets[i]))
			{
				return m + kOffsets[i];
			}
		}
	}
	return !chord_tone(ch, root, m) && chord_tone(ch, root, m - 1) ? m - 1 : m;
}

static void step_sequencer(zp_synth* s)
{
	sys_mutex_lock_shared(&s->lock);
	const int32_t intensity = s->intensity;
	const uint32_t seed = s->music_seed;
	sys_mutex_unlock_shared(&s->lock);

	if (seed != s->last_seed)
	{
		s->last_seed = seed;
		/* Regenerated only when the planet changes, so the tune stays the tune while the arrangement moves around it. */
		seed_motifs(s, seed);
	}

	const int32_t bar = (s->step / 16) & 15;
	const int32_t sx = s->step % 16;
	zp_song_row row = kSong[bar];

	/* Intensity re-scores the row rather than switching to a different tune, so the transition into an alert never sounds like a
	   needle lift. */
	if (intensity <= 1)
	{
		if (row.drum > 1)
		{
			row.drum = 1;
		}
		if (row.arp > 1)
		{
			row.arp = 1;
		}
		if (row.lead > 1)
		{
			row.lead = 1;
		}
	}
	else if (intensity >= 3)
	{
		row.drum = 3;
		if (row.arp < 2)
		{
			row.arp = 2;
		}
	}

	const zp_chord* ch = &kChords[row.chord];
	const int32_t shift = s->song_transpose + (intensity >= 3 ? 6 : 0); /* meltdown: tritone, all wrong */
	const int32_t root = ch->root + shift;
	const int32_t tonic = kTonic + shift;

	if (intensity <= 0)
	{
		/* Menu: the same harmony, breathing. */
		if (sx == 0)
		{
			for (int32_t i = 0; i < 4; ++i)
			{
				note(s, 0, (float)(root + ch->iv[i] + 12), 0.040f, 2.2f, 0.5f, 0.25f + (float)i * 0.17f, 0.30f, 0.14f,
				     0.75f);
			}
		}
		if (sx == 9)
		{
			note(s, 2, (float)(root + ch->iv[(bar + 2) & 3] + 36), 0.030f, 0.9f, 0.25f, (bar & 1) ? 0.75f : 0.25f, 0.9f,
			     0.35f, 0.85f);
		}
		++s->step;
		return;
	}

	/* Bass: root on the downbeats, fifth and octave off them, so the line walks. The fifth is the chord's own: a perfect one fights
	   the half diminished. */
	if (kBassPat[row.bass][sx])
	{
		const int32_t off = (sx == 0 || sx == 8) ? 0 : (sx >= 12 ? ch->iv[2] : ((sx & 3) == 2 ? 12 : 0));
		const float accent = (sx % 4) == 0 ? 1.0f : 0.86f;
		zp_voice* v = note(s, 0, (float)(root + off - 12), 0.20f * accent, (sx % 4) == 0 ? 0.20f : 0.13f, 0.5f, 0.5f,
		                   0.44f, 0.12f, 0.12f);
		v->pluck = true;
	}

	/* Arpeggio: eighths, sixteenths or a broken figure with octave jumps. */
	if (row.arp)
	{
		const bool hit = row.arp == 1 ? (sx % 2) == 0 : (row.arp == 2 ? true : (sx % 4) != 3);
		if (hit)
		{
			const int32_t seq = s->step / (row.arp == 1 ? 2 : 1);
			const int32_t idx = (bar & 2) ? 3 - (seq & 3) : (seq & 3); /* the figure inverts every 2 bars */
			const int32_t oct = (row.arp == 3 && (seq & 4)) ? 12 : 0;
			const float accent = (sx % 4) == 0 ? 1.18f : 0.92f;
			zp_voice* v = note(s, 1, (float)(root + ch->iv[idx] + 24 + oct),
			                   (intensity >= 2 ? 0.070f : 0.052f) * accent, 0.12f, 0.30f, (sx & 1) ? 0.74f : 0.26f,
			                   0.95f, 0.55f, 0.55f);
			v->pluck = true;
		}
	}

	/* Lead: the planet's motif, carried through the key onto whatever chord is underneath. The busiest rows double it an octave up
	   over a chord tone. */
	if (row.lead && (sx % 2) == 0)
	{
		const int32_t* motif = row.lead == 2 ? s->motif_b : s->motif_a;
		const int32_t step = motif[(s->step / 2) % ZP_SYNTH_MOTIF];
		if (step != kRest)
		{
			const bool strong = (sx % 4) == 0;
			const int32_t m = melody(ch, root, tonic, step + (row.lead == 3 ? 7 : 0), strong);
			const float accent = (sx % 8) == 0 ? 1.12f : (strong ? 1.0f : 0.9f);
			note(s, 1, (float)m, 0.070f * accent, 0.28f, 0.18f, 0.5f, 1.0f, 0.45f, 0.78f);
			if (row.lead == 3)
			{
				int32_t h = m - 3;
				while (!chord_tone(ch, root, h))
				{
					--h;
				}
				note(s, 2, (float)h, 0.038f, 0.24f, 0.5f, 0.34f, 0.9f, 0.40f, 0.80f);
			}
			if (zp_rng_f01(&s->music_rng) < 0.10f)
			{
				note(s, 1, (float)(m + 12), 0.028f, 0.06f, 0.20f, 0.66f, 1.0f, 0.70f, 0.60f);
			}
		}
	}
	else if (!row.lead && sx == 0)
	{
		/* No melody this bar: hold a pad so the gap is a rest, not a hole. */
		for (int32_t i = 1; i < 4; ++i)
		{
			note(s, 2, (float)(root + ch->iv[i] + 12), 0.030f, 1.5f, 0.5f, 0.30f + (float)i * 0.18f, 0.35f, 0.18f,
			     0.70f);
		}
	}

	if (kKickPat[row.drum][sx])
	{
		zp_voice* v = alloc_voice(s);
		v->active = true;
		v->wave = 4;
		v->f0 = 150;
		v->f1 = 42;
		v->f_time = 0.06f;
		v->attack = 0.001f;
		v->decay = 0.22f;
		v->dur = 0.22f;
		v->release = 0.05f;
		v->cut0 = 0.6f;
		v->cut1 = 0.3f;
		v->gain = 0.34f;
		v->send = 0.05f;
		s->duck = 1.0f;
	}
	if (kSnarePat[row.drum][sx])
	{
		perc(s, 0.16f, 0.72f, 0.35f, 0.30f, 0.17f, 0.5f, 0.45f);
	}
	if (kHatPat[row.drum][sx])
	{
		perc(s, 0.035f, 1.0f, 0.95f, 0.0f, (sx & 1) ? 0.035f : 0.052f, (sx & 1) ? 0.40f : 0.62f, 0.30f);
	}

	/* Crash on each four bar section boundary. */
	if (sx == 0 && (bar & 3) == 0)
	{
		perc(s, 0.9f, 0.98f, 0.55f, 0.05f, 0.10f, 0.5f, 0.7f);
	}

	/* Meltdown: a drone under everything. */
	if (intensity >= 3 && (sx % 8) == 0)
	{
		note(s, 0, (float)(root - 12), 0.085f, 0.9f, 0.5f, 0.5f, 0.30f, 0.10f, 0.60f);
	}

	++s->step;
}

/* ---- Rendering ------------------------------------------------------------------------------------------------------- */

static void render_block(zp_synth* s, float* out, int32_t frames)
{
	const float sr = (float)ZP_SYNTH_RATE;
	const float block_seconds = (float)frames / sr;

	sys_mutex_lock_exclusive(&s->lock);
	for (size_t i = 0; i < s->queue_len; ++i)
	{
		const zp_pending p = s->queue[i];
		if (p.delay <= 0.0f)
		{
			trigger(s, (zp_sfx)p.id, p.pitch, p.gain);
		}
		else if (s->scheduled_len < ZP_SYNTH_SCHEDULED)
		{
			s->scheduled[s->scheduled_len++] = p;
		}
	}
	s->queue_len = 0;
	const int32_t intensity = s->intensity;
	const float mute_gain = s->muted ? 0.0f : 1.0f;
	const float thrust_target = s->thrust;
	const float tractor_target = s->tractor;
	const float tension_amt = s->tension;
	const float field_target = s->field;
	sys_mutex_unlock_exclusive(&s->lock);

	for (size_t i = 0; i < s->scheduled_len;)
	{
		s->scheduled[i].delay -= block_seconds;
		if (s->scheduled[i].delay <= 0.0f)
		{
			trigger(s, (zp_sfx)s->scheduled[i].id, s->scheduled[i].pitch, s->scheduled[i].gain);
			s->scheduled[i] = s->scheduled[s->scheduled_len - 1];
			--s->scheduled_len;
		}
		else
		{
			++i;
		}
	}

	const float bpm = 92.0f + (float)intensity * 4.0f + (intensity >= 3 ? 26.0f : 0.0f);
	const double samples_per_step = (double)sr * 60.0 / (double)bpm / 4.0;
	const float duck_fall = expf(-1.0f / (kDuckRelease * sr));

	for (int32_t i = 0; i < frames; ++i)
	{
		s->step_accum += 1.0;
		if (s->step_accum >= samples_per_step)
		{
			s->step_accum -= samples_per_step;
			step_sequencer(s);
		}

		float l = 0, r = 0, send = 0, ml = 0, mr = 0, msend = 0;
		for (int32_t vi = 0; vi < ZP_SYNTH_VOICES; ++vi)
		{
			zp_voice* v = &s->voices[vi];
			if (!v->active)
			{
				continue;
			}
			if (v->duck)
			{
				render_voice(v, &ml, &mr, &msend);
			}
			else
			{
				render_voice(v, &l, &r, &send);
			}
		}
		/* The kick ducks the pitched parts for a beat, so the low end reads as a pulse instead of a smear. Smoothed, or the drop
		   itself would click. */
		s->duck *= duck_fall;
		s->duck_gain += (1.0f - kDuckDepth * s->duck - s->duck_gain) * 0.02f;
		l += ml * s->duck_gain;
		r += mr * s->duck_gain;
		send += msend * s->duck_gain;

		/* Continuous engine roar: filtered noise and a sub rumble. */
		s->thrust_level += (thrust_target - s->thrust_level) * 0.0016f;
		if (s->thrust_level > 0.0005f)
		{
			const float n = noise_from(&s->noise_state);
			const float fc = 260.0f + 3200.0f * s->thrust_level;
			const float a = zp_clampf(1.0f - expf(-ZP_TAU * fc / sr), 0.001f, 0.9f);
			s->thrust_lp += a * (n - s->thrust_lp);
			s->rumble_phase += (46.0f + 34.0f * s->thrust_level) / sr;
			if (s->rumble_phase >= 1.0f)
			{
				s->rumble_phase -= 1.0f;
			}
			s->thrust_phase += (150.0f + 90.0f * s->thrust_level) / sr;
			if (s->thrust_phase >= 1.0f)
			{
				s->thrust_phase -= 1.0f;
			}
			const float body = s->thrust_lp * 0.85f + sinf(ZP_TAU * s->rumble_phase) * 0.55f +
			                   (s->thrust_phase * 2.0f - 1.0f) * 0.12f;
			const float sv = body * s->thrust_level * 0.115f;
			l += sv;
			r += sv;
			send += sv * 0.25f;
		}

		/* Tractor beam hum, pitched by tether tension. */
		s->tractor_level += (tractor_target - s->tractor_level) * 0.0018f;
		if (s->tractor_level > 0.0005f)
		{
			const float f = 132.0f + tension_amt * 300.0f;
			s->tractor_phase += f / sr;
			if (s->tractor_phase >= 1.0f)
			{
				s->tractor_phase -= 1.0f;
			}
			s->tractor_vib += 5.5f / sr;
			if (s->tractor_vib >= 1.0f)
			{
				s->tractor_vib -= 1.0f;
			}
			const float sv = (sinf(ZP_TAU * s->tractor_phase) * 0.7f +
			                  sinf(ZP_TAU * s->tractor_phase * 3.01f) * 0.25f) *
			                 (0.8f + 0.2f * sinf(ZP_TAU * s->tractor_vib)) * s->tractor_level * 0.14f;
			l += sv;
			r += sv;
			send += sv * 0.5f;
		}

		/* The field pushing off a wall: a low, strained hum that climbs as it works harder. Quick to swell, as the push is brief. */
		s->field_level += (field_target - s->field_level) * 0.004f;
		if (s->field_level > 0.0005f)
		{
			s->field_phase += (74.0f + 88.0f * s->field_level) / sr;
			if (s->field_phase >= 1.0f)
			{
				s->field_phase -= 1.0f;
			}
			const float sv = (sinf(ZP_TAU * s->field_phase) * 0.6f + sinf(ZP_TAU * s->field_phase * 2.0f) * 0.3f +
			                  sinf(ZP_TAU * s->field_phase * 5.0f) * 0.14f * s->field_level) *
			                 s->field_level * 0.20f;
			l += sv;
			r += sv;
			send += sv * 0.3f;
		}

		/* Stereo ping-pong delay for a sense of cavern space. */
		int32_t tap_l = s->delay_pos - 13230;
		int32_t tap_r = s->delay_pos - 19845;
		if (tap_l < 0)
		{
			tap_l += ZP_SYNTH_DELAY;
		}
		if (tap_r < 0)
		{
			tap_r += ZP_SYNTH_DELAY;
		}
		const float dl = s->delay_l[tap_l];
		const float dr = s->delay_r[tap_r];
		s->delay_l[s->delay_pos] = send * 0.5f + dr * 0.42f;
		s->delay_r[s->delay_pos] = send * 0.5f + dl * 0.42f;
		s->delay_pos = (s->delay_pos + 1) % ZP_SYNTH_DELAY;

		l = (l + dl * 0.55f) * 0.9f;
		r = (r + dr * 0.55f) * 0.9f;

		l = tanhf(l * 1.25f) * 0.82f * mute_gain;
		r = tanhf(r * 1.25f) * 0.82f * mute_gain;

		out[i * 2 + 0] = l;
		out[i * 2 + 1] = r;
	}
}

/* ---- The thread ------------------------------------------------------------------------------------------------------ */

static void thread_main(void* ctx)
{
	zp_synth* s = (zp_synth*)ctx;
	while (sys_atomic_load_u32(&s->stop) == 0)
	{
		if (!s->pending_block)
		{
			if (!pf_audio_stream_can_write(&s->stream))
			{
				(void)pf_audio_stream_wait(&s->stream, kWaitForRoomMs);
				continue;
			}
			float* blk = s->blocks[s->block_index];
			render_block(s, blk, ZP_SYNTH_BLOCK_FRAMES);
			for (size_t i = 0; i < ZP_SYNTH_BLOCK_FRAMES * 2; ++i)
			{
				const uint16_t v = (uint16_t)zp_audio_sample_to_pcm16(blk[i]);
				s->pcm[i * 2] = (uint8_t)(v & 0xFF);
				s->pcm[i * 2 + 1] = (uint8_t)(v >> 8);
			}
			s->pending_block = true;
		}

		if (pf_audio_stream_write(&s->stream, dd_view_u8_make(s->pcm, sizeof s->pcm)))
		{
			s->block_index = (s->block_index + 1) % ZP_SYNTH_BLOCKS;
			s->pending_block = false;
			continue;
		}

		/* A full queue is a normal producer race: the rendered block is kept, so the synthesis clock advances only when the stream
		   accepts it. A refusal while the queue reports room is a broken endpoint; playback stops and the game goes on silently. */
		if (!pf_audio_stream_can_write(&s->stream))
		{
			(void)pf_audio_stream_wait(&s->stream, kWaitForRoomMs);
			continue;
		}
		pf_audio_stream_stop(&s->stream);
		sys_atomic_store_u32(&s->audio_failed, 1);
		break;
	}
}

bool zp_synth_init(zp_synth* s, const dd_allocator* alloc)
{
	s->muted = false;
	s->intensity = 1;
	s->music_seed = 1;
	s->thrust = 0;
	s->tractor = 0;
	s->tension = 0;
	s->field = 0;
	s->queue_len = 0;
	s->scheduled_len = 0;
	s->last_seed = 0;
	s->song_transpose = 0;
	s->music_rng = zp_rng_make(1);
	s->noise_state = 22222;
	s->duck = 0;
	s->duck_gain = 1;
	s->step_accum = 0;
	s->step = 0;
	s->pending_block = false;
	s->block_index = 0;
	sys_atomic_store_u32(&s->stop, 0);
	sys_atomic_store_u32(&s->audio_failed, 0);

	if (pf_audio_stream_open(ZP_SYNTH_RATE, 2, ZP_SYNTH_BLOCKS, alloc, &s->stream) != DD_OK)
	{
		return false;
	}
	s->stream_open = true;
	pf_audio_stream_set_volume(&s->stream, 1.0f);

	dd_error error;
	memset(&error, 0, sizeof error);
	if (sys_thread_start(&s->thread, thread_main, s, &error) != DD_OK)
	{
		pf_audio_stream_close(&s->stream);
		s->stream_open = false;
		return false;
	}
	s->thread_running = true;
	return true;
}

void zp_synth_shutdown(zp_synth* s)
{
	if (s->thread_running)
	{
		sys_atomic_store_u32(&s->stop, 1);
		pf_audio_stream_wake(&s->stream);
		sys_thread_join(&s->thread);
		s->thread_running = false;
	}
	if (s->stream_open)
	{
		pf_audio_stream_stop(&s->stream);
		pf_audio_stream_close(&s->stream);
		s->stream_open = false;
	}
}

bool zp_synth_audio_failed(zp_synth* s)
{
	return sys_atomic_load_u32(&s->audio_failed) != 0;
}

void zp_synth_play(zp_synth* s, zp_sfx id, float pitch, float gain, float delay)
{
	sys_mutex_lock_exclusive(&s->lock);
	if (s->queue_len < ZP_SYNTH_QUEUE)
	{
		zp_pending p;
		p.id = (int32_t)id;
		p.pitch = pitch;
		p.gain = gain;
		p.delay = delay;
		s->queue[s->queue_len++] = p;
	}
	sys_mutex_unlock_exclusive(&s->lock);
}

void zp_synth_set_thrust(zp_synth* s, float amount)
{
	sys_mutex_lock_exclusive(&s->lock);
	s->thrust = zp_saturatef(amount);
	sys_mutex_unlock_exclusive(&s->lock);
}

void zp_synth_set_tractor(zp_synth* s, float amount, float tension)
{
	sys_mutex_lock_exclusive(&s->lock);
	s->tractor = zp_saturatef(amount);
	s->tension = zp_saturatef(tension);
	sys_mutex_unlock_exclusive(&s->lock);
}

void zp_synth_set_field(zp_synth* s, float amount)
{
	sys_mutex_lock_exclusive(&s->lock);
	s->field = zp_saturatef(amount);
	sys_mutex_unlock_exclusive(&s->lock);
}

void zp_synth_set_music(zp_synth* s, int32_t intensity, uint32_t seed)
{
	sys_mutex_lock_exclusive(&s->lock);
	s->intensity = intensity;
	s->music_seed = seed ? seed : 1u;
	sys_mutex_unlock_exclusive(&s->lock);
}

void zp_synth_set_muted(zp_synth* s, bool muted)
{
	sys_mutex_lock_exclusive(&s->lock);
	s->muted = muted;
	sys_mutex_unlock_exclusive(&s->lock);
}

bool zp_synth_muted(zp_synth* s)
{
	sys_mutex_lock_shared(&s->lock);
	const bool m = s->muted;
	sys_mutex_unlock_shared(&s->lock);
	return m;
}
