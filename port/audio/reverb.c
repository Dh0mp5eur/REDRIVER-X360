/* A reverb for al_mix.c: early reflections, then eight delay lines that feed each other (a feedback
 * delay network with a Householder matrix), each losing its highs a little more at every turn. As
 * OpenAL Soft's EAX reverb it is as loud whatever its decay time, but it isn't that one: no echo,
 * modulation, panning nor density, which the game's environments hardly use.
 *
 * Integers for the sound, + - * / and sqrtf for the settings: the same output on every machine.
 */
#include <math.h>
#include <string.h>

#include "al_mix.h"
#include "reverb.h"

#define Q15			32768
#define COS_5K		0.79335334f		/* cos(2 pi 5000 / 48000): the highs' reference is 5 kHz */
#define LOUDEST		(1 << 22)

/* Samples, with no common divisor: 23 to 76 ms */
static const int s_lengths[REVERB_LINES] = { 1123, 1361, 1637, 1931, 2311, 2707, 3163, 3671 };
static const int s_spread[REVERB_SPREADERS] = { 241, 397 };
/* The reflections after the first, left and right in turn, and their parts in Q15: together as loud as one sample */
static const int s_taps[REVERB_TAPS] = { 0, 173, 409, 587, 947, 1259 };
static const int s_tap_gain[REVERB_TAPS] = { 16384, 14746, -13107, -13107, 9830, 11469 };

/* 10^x for x <= 0. powf isn't the same function everywhere. */
static float power10(float x)
{
	const float e = x * 2.30258509f / 1024.0f;
	float y = 1.0f + e * (1.0f + e * (0.5f + e / 6.0f));

	if (x < -9.0f)
		return 0.0f;
	for (int i = 0; i < 10; i++)
		y *= y;
	return y;
}

/* The one pole low pass, y += (1 - k)(x - y), that leaves this much at 5 kHz: its k in Q15 */
static int low_pass(float gain)
{
	const float g = gain * gain;

	if (gain >= 0.9999f)
		return 0;
	if (g < 0.01f)
		return low_pass(0.1f);
	return (int)((1.0f - g * COS_5K - sqrtf(2.0f * g * (1.0f - COS_5K) - g * g * (1.0f - COS_5K * COS_5K))) / (1.0f - g) * Q15);
}

static int samples(float seconds, int most)
{
	const int n = (int)(seconds * ALMIX_RATE);

	return n < 0 ? 0 : n > most ? most : n;
}

void Reverb_Set(Reverb *r, const ReverbSettings *s)
{
	const float decay = s->decay > 0.1f ? s->decay : 0.1f, highs = s->decay_hf < 0.1f ? 0.1f : s->decay_hf > 1.0f ? 1.0f : s->decay_hf;
	float kept = 0.0f;

	for (int i = 0; i < REVERB_LINES; i++)
	{
		/* 60 dB down after the decay time */
		const float turns = 3.0f * s_lengths[i] / ALMIX_RATE / decay, g = power10(-turns);

		r->feedback[i] = (int)(g * Q15);
		r->damp[i] = low_pass(power10(-turns / highs) / g);
		kept += g * g / REVERB_LINES;
	}
	r->input_keep = low_pass(s->gain_hf);
	r->early = (int)(s->gain * s->early_gain * Q15);
	/* each line's part of the input, for a steady sound to come out as loud as the gain says */
	r->late = (int)(s->gain * s->late_gain * sqrtf((1.0f - kept) / REVERB_LINES) * Q15);
	r->early_wait = samples(s->early_delay, REVERB_WAIT / 4);
	r->late_wait = r->early_wait + samples(s->late_delay, REVERB_WAIT / 4);
}

/* Towards 0, for the tail to end */
static inline int scale(int x, int q15) { return (int)((long long)x * q15 / Q15); }

void Reverb_Run(Reverb *r, const int *input, int *mix, int frames)
{
	int any = 0;

	for (int i = 0; i < frames; i++)
		any |= input[i];
	if (!any && r->quiet > REVERB_WAIT)
		return;

	for (int i = 0; i < frames; i++, r->at++, mix += 2)
	{
		const unsigned at = r->at;
		int x = input[i], early[2] = { 0, 0 }, late[2] = { 0, 0 }, turn[REVERB_LINES], sum = 0;

		x = x > LOUDEST ? LOUDEST : x < -LOUDEST ? -LOUDEST : x;
		r->input_low = x + scale(r->input_low - x, r->input_keep);
		r->wait[at % REVERB_WAIT] = r->input_low;

		for (int t = 0; t < REVERB_TAPS; t++)
			early[t & 1] += scale(r->wait[(at - r->early_wait - s_taps[t]) % REVERB_WAIT], s_tap_gain[t]);

		/* all passes: one click becomes many */
		x = scale(r->wait[(at - r->late_wait) % REVERB_WAIT], r->late);
		for (int d = 0; d < REVERB_SPREADERS; d++)
		{
			const int old = r->spread[d][(at - s_spread[d]) % REVERB_SPREAD], in = x - old * 5 / 8;

			r->spread[d][at % REVERB_SPREAD] = in;
			x = old + in * 5 / 8;
		}

		for (int l = 0; l < REVERB_LINES; l++)
		{
			const int out = r->line[l][(at - s_lengths[l]) % REVERB_LINE];

			r->low[l] = out + scale(r->low[l] - out, r->damp[l]);
			turn[l] = scale(r->low[l], r->feedback[l]);
			sum += turn[l];
			late[l & 1] += l & 2 ? -out : out;
		}
		sum /= REVERB_LINES / 2;
		for (int l = 0; l < REVERB_LINES; l++)
			r->line[l][at % REVERB_LINE] = x + turn[l] - sum;

		early[0] = scale(early[0], r->early) + late[0];
		early[1] = scale(early[1], r->early) + late[1];
		mix[0] += early[0];
		mix[1] += early[1];
		r->quiet = input[i] | early[0] | early[1] | x ? 0 : r->quiet + 1;
	}
}
