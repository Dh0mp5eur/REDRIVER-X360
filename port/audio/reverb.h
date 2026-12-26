/* The reverb of al_mix.c, for an EFX reverb slot. */
#ifndef REVERB_H
#define REVERB_H

#include <stdint.h>

/* What the game sets of AL_EFFECT_EAXREVERB and the ear tells apart, in OpenAL's units */
typedef struct ReverbSettings
{
	float gain, gain_hf, decay, decay_hf, early_gain, early_delay, late_gain, late_delay;
} ReverbSettings;

enum { REVERB_LINES = 8, REVERB_LINE = 4096, REVERB_WAIT = 16384, REVERB_TAPS = 6, REVERB_SPREADERS = 2, REVERB_SPREAD = 512 };

typedef struct Reverb
{
	/* Q15 */
	int input_keep, early, late;
	int feedback[REVERB_LINES], damp[REVERB_LINES];
	int early_wait, late_wait;
	int quiet;							/* samples since the last one that wasn't 0; past the lines' length it sleeps */

	unsigned at;
	int input_low, low[REVERB_LINES];
	int wait[REVERB_WAIT];
	int spread[REVERB_SPREADERS][REVERB_SPREAD];
	int line[REVERB_LINES][REVERB_LINE];
} Reverb;

/* Rounding to nearest. What still rings goes on ringing. */
void Reverb_Set(Reverb *r, const ReverbSettings *settings);
/* Adds what the mono input makes to the stereo mix. */
void Reverb_Run(Reverb *r, const int *input, int *mix, int frames);

#endif
