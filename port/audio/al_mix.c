/* The part of OpenAL the game uses, mixed in software at 48 kHz: the sound effects, engines, voices
 * and sirens of eax/alsound.c (position, pitch, distance, Doppler), the streamed music of
 * eax/alstream.cpp, the XM player of eax/psxmusic.c and the videos' sound of FMV/mpeg.c.
 *
 * One device, one context, no HRTF, stereo only, linear resampling. Of EFX the reverb (reverb.c) for
 * eax/alsound.c; the extension isn't announced, so the XM player stays dry. A sound goes to the reverb
 * as loud as it is heard, where OpenAL Soft's fades a little less with the distance.
 *
 * The samples are mixed with integers, the gains and pitches computed with + - * / and sqrtf only,
 * rounding to nearest: every machine gives the same output from the same calls.
 */
#include <fenv.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>

#include <AL/efx.h>

#include "al_mix.h"
#include "reverb.h"
#include "host.h"	/* trace_call, trace_data: the host builds' record of what the game asks */

#define MAX_BUFFERS		512
#define MAX_SOURCES		96
#define MAX_QUEUE		32			/* FMV/mpeg.c queues 24 */
#define MAX_STEP		16			/* frames of the sample for one of the output */
#define MAX_SLOTS		2
#define MAX_FILTERS		4
#define GAIN_ONE		16384		/* Q14 */

typedef struct Buffer
{
	int used;
	short *data;			/* frames * channels, native */
	int frames, channels, rate;
	int loop_start, loop_end;
} Buffer;

typedef struct Source
{
	int used;
	ALint state;
	/* One buffer (AL_BUFFER) or a queue of them */
	ALuint queue[MAX_QUEUE];
	int queued, index, streaming;
	uint64_t position;		/* frame of queue[index], 32.32 */
	int offset;				/* AL_SAMPLE_OFFSET of the next play */
	int looping, relative;
	float gain, pitch, max_gain, reference, max_distance, rolloff, doppler;
	float place[3], velocity[3];
	/* The gains of the end of the last block, to reach the new ones without a click */
	int left, right, started;
	/* The reverb slot it goes to (its name, 0: none) and how much; the one it still goes to */
	ALuint slot, slot_now;
	float send;
	int wet;
} Source;

typedef struct Slot
{
	int used, changed;
	ReverbSettings settings;
	/* the mixer's */
	int running, input[ALMIX_BLOCK];
	Reverb reverb;
} Slot;

static Buffer s_buffers[MAX_BUFFERS];
static Source s_sources[MAX_SOURCES];
static Slot s_slots[MAX_SLOTS];
static ReverbSettings s_effect;		/* one is all the game makes */
static struct { int used; float gain; } s_filters[MAX_FILTERS];
static struct
{
	float gain, place[3], velocity[3], at[3], up[3];
} s_listener = { 1.0f, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, -1 }, { 0, 1, 0 } };
static float s_speed_of_sound = 343.3f, s_doppler = 1.0f;
static ALenum s_distance_model = AL_INVERSE_DISTANCE_CLAMPED;
static ALenum s_error = AL_NO_ERROR;
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;

#define LOCK()		pthread_mutex_lock(&s_lock)
#define UNLOCK()	pthread_mutex_unlock(&s_lock)

/* Names are the index + 1, 0 is none. */
static Buffer *buffer(ALuint name)
{
	return name > 0 && name <= MAX_BUFFERS && s_buffers[name - 1].used ? &s_buffers[name - 1] : NULL;
}

static Source *source(ALuint name)
{
	return name > 0 && name <= MAX_SOURCES && s_sources[name - 1].used ? &s_sources[name - 1] : NULL;
}

/* ----------------------------------------------------------------- mixing */

static float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/* The gains of the two speakers and of the reverb, and the pitch, from where the source and the listener are. */
static void place_source(const Source *s, const Buffer *b, int *left, int *right, int *wet, float *pitch)
{
	float gain = s->gain, l = 1.0f, r = 1.0f;

	*pitch = s->pitch;

	if (b->channels == 1)
	{
		float to[3], side = 0.0f, distance;

		for (int i = 0; i < 3; i++)
			to[i] = s->relative ? s->place[i] : s->place[i] - s_listener.place[i];
		distance = sqrtf(dot(to, to));

		if (s_distance_model == AL_INVERSE_DISTANCE_CLAMPED && s->rolloff > 0.0f && s->reference > 0.0f)
		{
			float d = distance < s->reference ? s->reference : distance;

			if (d > s->max_distance)
				d = s->max_distance > s->reference ? s->max_distance : s->reference;
			gain *= s->reference / (s->reference + s->rolloff * (d - s->reference));
		}

		if (distance > 0.0001f)
		{
			if (s->relative)
				side = to[0] / distance;
			else
			{
				const float *a = s_listener.at, *u = s_listener.up;
				const float across[3] = { a[1] * u[2] - a[2] * u[1], a[2] * u[0] - a[0] * u[2], a[0] * u[1] - a[1] * u[0] };
				const float length = sqrtf(dot(across, across));

				if (length > 0.0001f)
					side = dot(to, across) / (distance * length);
			}

			/* OpenAL 1.1's formula, the source-to-listener direction being -to */
			const float factor = s_doppler * s->doppler;

			if (factor > 0.0f && !s->relative)
			{
				float listener = -dot(to, s_listener.velocity) / distance, mine = -dot(to, s->velocity) / distance;
				const float limit = s_speed_of_sound / factor * 0.9f;

				if (listener > limit) listener = limit;
				if (mine > limit) mine = limit;
				*pitch *= (s_speed_of_sound - factor * listener) / (s_speed_of_sound - factor * mine);
			}
		}

		if (side > 1.0f) side = 1.0f;
		if (side < -1.0f) side = -1.0f;
		/* constant power: -3 dB on each side in the middle, as OpenAL */
		l = sqrtf((1.0f - side) * 0.5f);
		r = sqrtf((1.0f + side) * 0.5f);
	}

	if (gain > s->max_gain) gain = s->max_gain;
	if (gain < 0.0f) gain = 0.0f;
	gain *= s_listener.gain;
	if (gain > 2.0f) gain = 2.0f;

	*left = (int)(gain * l * GAIN_ONE + 0.5f);
	*right = (int)(gain * r * GAIN_ONE + 0.5f);
	*wet = (int)(gain * s->send * GAIN_ONE + 0.5f);
}

/* The buffer after this one, NULL: the sound ends with it. */
static const Buffer *next_buffer(const Source *s)
{
	if (s->index + 1 < s->queued)
		return buffer(s->queue[s->index + 1]);
	return s->looping && s->queued ? buffer(s->queue[0]) : NULL;
}

static void mix_source(Source *s, int *mix, int frames)
{
	const Buffer *b = buffer(s->queue[s->index]);
	int left, right, wet, from_left, from_right, from_wet, *reverb = NULL;
	float pitch, step_frames;

	if (!b || !b->frames)
	{
		s->state = AL_STOPPED;
		return;
	}

	place_source(s, b, &left, &right, &wet, &pitch);
	step_frames = pitch * (float)b->rate / ALMIX_RATE;
	if (!(step_frames > 0.0f))
		return;
	if (step_frames > MAX_STEP)
		step_frames = MAX_STEP;

	const uint64_t step = (uint64_t)(step_frames * 65536.0f) << 16;

	from_left = s->started ? s->left : left;
	from_right = s->started ? s->right : right;
	s->left = left;
	s->right = right;
	from_wet = s->started ? s->wet : 0;
	s->started = 1;
	/* To another slot: out of the old one in this block, into the new one in the next */
	if (from_wet == 0)
		s->slot_now = s->slot;
	if (s->slot_now != s->slot || !s->slot)
		wet = 0;
	s->wet = wet;
	if ((wet || from_wet) && s->slot_now)
		reverb = s_slots[s->slot_now - 1].input;

	/* the gains in Q30 along the block */
	int gl = from_left << 16, gr = from_right << 16;
	int gw = from_wet << 16;
	const int dl = ((left - from_left) << 16) / frames, dr = ((right - from_right) << 16) / frames, dw = ((wet - from_wet) << 16) / frames;

	for (int i = 0; i < frames; i++, gl += dl, gr += dr, gw += dw)
	{
		int at = (int)(s->position >> 32);
		const int loops = s->looping && !s->streaming && b->loop_end > b->loop_start;
		const int end = loops ? b->loop_end : b->frames;

		while (at >= end)
		{
			if (loops)
				at = b->loop_start + (at - b->loop_end) % (b->loop_end - b->loop_start);
			else
			{
				const Buffer *next = next_buffer(s);

				if (!next || !next->frames)
				{
					s->state = AL_STOPPED;
					s->position = 0;
					s->index = s->streaming ? s->queued : 0;
					return;
				}
				at -= b->frames;
				s->index = s->index + 1 < s->queued ? s->index + 1 : 0;
				b = next;
			}
			s->position = (uint64_t)at << 32 | (uint32_t)s->position;
			if (!loops)
				break;
		}
		if (at >= b->frames)
			at = b->frames - 1;

		/* the frame the sound goes to, for the straight line between the two */
		const Buffer *after = b;
		int then = at + 1;

		if (then >= end)
		{
			if (loops)
				then = b->loop_start;
			else if ((after = next_buffer(s)) != NULL && after->frames && after->channels == b->channels)
				then = 0;
			else
				after = b, then = at;
		}

		const int part = (int)((uint32_t)s->position >> 17);
		const short *now = b->data + at * b->channels, *later = after->data + then * after->channels;
		const int one = now[0] + ((later[0] - now[0]) * part >> 15);
		const int two = b->channels == 2 ? now[1] + ((later[1] - now[1]) * part >> 15) : one;

		mix[2 * i] += one * (gl >> 16) >> 14;
		mix[2 * i + 1] += two * (gr >> 16) >> 14;
		if (reverb)
			reverb[i] += one * (gw >> 16) >> 14;
		s->position += step;
	}
}

/* The mix into 16 bits, turned down where it would clip and slowly back up, as OpenAL Soft's output
 * limiter does for the game on PC: engines and music together go well past full scale. */
static void limit(const int *mix, short *out, int frames)
{
	static int gain = 65536;	/* Q16, one thread's (AlMix_Render) */
	int peak = 0, wanted;

	for (int i = 0; i < 2 * frames; i++)
	{
		const int x = mix[i] < 0 ? -mix[i] : mix[i];

		if (x > peak)
			peak = x;
	}
	wanted = peak > 32767 ? (int)((32767ll << 16) / peak) : 65536;
	/* down at once; back up over about half a second */
	if (wanted >= gain)
	{
		const int up = gain + ((65536 - gain + 63) >> 6);

		wanted = up < wanted ? up : wanted;
	}

	const int from = wanted < gain ? wanted : gain;

	for (int i = 0; i < 2 * frames; i++)
		out[i] = (short)((long long)mix[i] * (from + (wanted - from) * (i / 2) / frames) >> 16);
	gain = wanted;
}

void AlMix_Render(short *out, int frames)
{
	const int rounding = fegetround();

	fesetround(FE_TONEAREST);
	while (frames > 0)
	{
		const int now = frames < ALMIX_BLOCK ? frames : ALMIX_BLOCK;
		int mix[2 * ALMIX_BLOCK];

		memset(mix, 0, 2 * now * sizeof(int));
		LOCK();
		for (int i = 0; i < MAX_SLOTS; i++)
			memset(s_slots[i].input, 0, sizeof(s_slots[i].input));
		for (int i = 0; i < MAX_SOURCES; i++)
			if (s_sources[i].used && s_sources[i].state == AL_PLAYING)
				mix_source(&s_sources[i], mix, now);
		for (int i = 0; i < MAX_SLOTS; i++)
		{
			Slot *slot = &s_slots[i];

			if (slot->used && slot->changed)
				Reverb_Set(&slot->reverb, &slot->settings);
			else if (!slot->used && slot->running)
				memset(&slot->reverb, 0, sizeof(slot->reverb));
			slot->running = slot->used;
			slot->changed = 0;
		}
		UNLOCK();
		for (int i = 0; i < MAX_SLOTS; i++)
			if (s_slots[i].running)
				Reverb_Run(&s_slots[i].reverb, s_slots[i].input, mix, now);
		limit(mix, out, now);
		out += 2 * now;
		frames -= now;
	}
	fesetround(rounding);
}

/* ---------------------------------------------------------------- buffers */

void alGenBuffers(ALsizei n, ALuint *names)
{
	LOCK();
	for (int i = 0; n > 0; n--, names++)
	{
		while (i < MAX_BUFFERS && s_buffers[i].used)
			i++;
		if (i == MAX_BUFFERS)
		{
			*names = 0;
			s_error = AL_OUT_OF_MEMORY;
			continue;
		}
		memset(&s_buffers[i], 0, sizeof(Buffer));
		s_buffers[i].used = 1;
		*names = i + 1;
	}
	UNLOCK();
}

void alDeleteBuffers(ALsizei n, const ALuint *names)
{
	for (; n > 0; n--, names++)
	{
		short *old = NULL;

		LOCK();
		Buffer *b = buffer(*names);

		if (b)
		{
			old = b->data;
			b->data = NULL;
			b->frames = 0;
			b->used = 0;
		}
		UNLOCK();
		free(old);
	}
}

void alBufferData(ALuint name, ALenum format, const ALvoid *data, ALsizei size, ALsizei freq)
{
	const int v[] = { format, size, freq };
	int channels = 1, bytes = 1;

	trace_call('s', "alBufferData", 3, v, 0, NULL);
	if (format == AL_FORMAT_STEREO_FLOAT32)
		trace_data('s', "samples", data, 4, size / 4);
	else if (format == AL_FORMAT_MONO16 || format == AL_FORMAT_STEREO16)
		trace_data('s', "samples", data, 2, size / 2);
	else
		trace_data('s', "samples", data, 1, size);

	switch (format)
	{
		case AL_FORMAT_MONO8: break;
		case AL_FORMAT_STEREO8: channels = 2; break;
		case AL_FORMAT_MONO16: bytes = 2; break;
		case AL_FORMAT_STEREO16: channels = 2; bytes = 2; break;
		case AL_FORMAT_STEREO_FLOAT32: channels = 2; bytes = 4; break;
		default: s_error = AL_INVALID_ENUM; return;
	}

	const int frames = size > 0 ? size / (channels * bytes) : 0, samples = frames * channels;
	short *pcm = malloc(samples ? samples * sizeof(short) : 1), *old = NULL;

	if (!pcm)
	{
		s_error = AL_OUT_OF_MEMORY;
		return;
	}
	if (bytes == 1)
		for (int i = 0; i < samples; i++)
			pcm[i] = (((const unsigned char *)data)[i] - 128) * 256;
	else if (bytes == 2)
		memcpy(pcm, data, samples * sizeof(short));
	else
		for (int i = 0; i < samples; i++)
		{
			const float x = ((const float *)data)[i] * 32767.0f;

			pcm[i] = x > 32767.0f ? 32767 : x < -32768.0f ? -32768 : (short)x;
		}

	LOCK();
	Buffer *b = buffer(name);

	if (b)
	{
		old = b->data;
		b->data = pcm;
		b->frames = frames;
		b->channels = channels;
		b->rate = freq > 0 ? freq : ALMIX_RATE;
		b->loop_start = b->loop_end = 0;
		pcm = NULL;
	}
	else
		s_error = AL_INVALID_NAME;
	UNLOCK();
	free(old);
	free(pcm);
}

void alBufferiv(ALuint name, ALenum param, const ALint *values)
{
	LOCK();
	Buffer *b = buffer(name);

	if (b && param == AL_LOOP_POINTS_SOFT && values[0] >= 0 && values[1] <= b->frames && values[0] < values[1])
	{
		b->loop_start = values[0];
		b->loop_end = values[1];
	}
	UNLOCK();
}

/* ---------------------------------------------------------------- sources */

static void reset_source(Source *s)
{
	memset(s, 0, sizeof(*s));
	s->used = 1;
	s->state = AL_INITIAL;
	s->gain = s->pitch = s->max_gain = s->reference = s->rolloff = s->doppler = 1.0f;
	s->max_distance = 1e30f;
}

void alGenSources(ALsizei n, ALuint *names)
{
	LOCK();
	for (int i = 0; n > 0; n--, names++)
	{
		while (i < MAX_SOURCES && s_sources[i].used)
			i++;
		if (i == MAX_SOURCES)
		{
			*names = 0;
			s_error = AL_OUT_OF_MEMORY;
			continue;
		}
		reset_source(&s_sources[i]);
		*names = i + 1;
	}
	UNLOCK();
}

void alDeleteSources(ALsizei n, const ALuint *names)
{
	LOCK();
	for (; n > 0; n--, names++)
	{
		Source *s = source(*names);

		if (s)
			s->used = 0;
	}
	UNLOCK();
}

void alSourcef(ALuint name, ALenum p, ALfloat v)
{
	const int i[] = { name, p };

	trace_call('s', "alSourcef", 2, i, 1, &v);
	LOCK();
	Source *s = source(name);

	if (s)
		switch (p)
		{
			case AL_GAIN: s->gain = v; break;
			case AL_PITCH: s->pitch = v; break;
			case AL_MAX_GAIN: s->max_gain = v; break;
			case AL_REFERENCE_DISTANCE: s->reference = v; break;
			case AL_MAX_DISTANCE: s->max_distance = v; break;
			case AL_ROLLOFF_FACTOR: s->rolloff = v; break;
			case AL_DOPPLER_FACTOR: s->doppler = v; break;
		}
	UNLOCK();
}

void alSource3f(ALuint name, ALenum p, ALfloat x, ALfloat y, ALfloat z)
{
	const int i[] = { name, p };
	const float v[] = { x, y, z };

	trace_call('s', "alSource3f", 2, i, 3, v);
	LOCK();
	Source *s = source(name);

	if (s && p == AL_POSITION)
		memcpy(s->place, v, sizeof(v));
	else if (s && p == AL_VELOCITY)
		memcpy(s->velocity, v, sizeof(v));
	UNLOCK();
}

void alSourcei(ALuint name, ALenum p, ALint v)
{
	LOCK();
	Source *s = source(name);

	if (s)
		switch (p)
		{
			case AL_LOOPING: s->looping = v != 0; break;
			case AL_SOURCE_RELATIVE: s->relative = v != 0; break;
			case AL_SAMPLE_OFFSET: s->offset = v > 0 ? v : 0; break;
			case AL_BUFFER:
				s->queue[0] = v;
				s->queued = buffer(v) ? 1 : 0;
				s->index = 0;
				s->streaming = 0;
				s->position = 0;
				break;
		}
	UNLOCK();
}

void alSource3i(ALuint name, ALenum p, ALint slot, ALint send, ALint filter)
{
	LOCK();
	Source *s = source(name);

	if (s && p == AL_AUXILIARY_SEND_FILTER && send == 0)
	{
		s->slot = slot > 0 && slot <= MAX_SLOTS && s_slots[slot - 1].used ? slot : 0;
		s->send = filter > 0 && filter <= MAX_FILTERS && s_filters[filter - 1].used ? s_filters[filter - 1].gain : 1.0f;
	}
	UNLOCK();
}

void alGetSourcei(ALuint name, ALenum p, ALint *v)
{
	LOCK();
	Source *s = source(name);

	*v = 0;
	if (s)
		switch (p)
		{
			case AL_SOURCE_STATE: *v = s->state; break;
			case AL_SOURCE_RELATIVE: *v = s->relative; break;
			case AL_LOOPING: *v = s->looping; break;
			case AL_BUFFERS_QUEUED: *v = s->queued; break;
			case AL_BUFFERS_PROCESSED:
				*v = !s->streaming || s->state == AL_INITIAL ? 0 : s->state == AL_STOPPED ? s->queued : s->index;
				break;
		}
	UNLOCK();
}

static void set_state(ALuint name, ALint state)
{
	LOCK();
	Source *s = source(name);

	if (s)
		switch (state)
		{
			case AL_PLAYING:
				if (s->state != AL_PAUSED)
				{
					s->index = 0;
					s->position = (uint64_t)s->offset << 32;
					s->offset = 0;
					s->started = 0;
				}
				s->state = s->queued ? AL_PLAYING : AL_STOPPED;
				break;
			case AL_PAUSED:
				if (s->state == AL_PLAYING)
					s->state = AL_PAUSED;
				break;
			case AL_STOPPED:
				if (s->state != AL_INITIAL)
					s->state = AL_STOPPED;
				break;
			default:
				s->state = AL_INITIAL;
				s->index = 0;
				s->position = 0;
				break;
		}
	UNLOCK();
}

void alSourcePlay(ALuint s)
{
	const int i = s;

	trace_call('s', "alSourcePlay", 1, &i, 0, NULL);
	set_state(s, AL_PLAYING);
}

void alSourcePause(ALuint s) { set_state(s, AL_PAUSED); }
void alSourceStop(ALuint s) { set_state(s, AL_STOPPED); }
void alSourceRewind(ALuint s) { set_state(s, AL_INITIAL); }

void alSourceQueueBuffers(ALuint name, ALsizei n, const ALuint *buffers)
{
	LOCK();
	Source *s = source(name);

	if (s)
	{
		if (!s->streaming)
		{
			s->streaming = 1;
			s->queued = s->index = 0;
		}
		for (; n > 0 && s->queued < MAX_QUEUE; n--)
			s->queue[s->queued++] = *buffers++;
		if (n > 0)
			s_error = AL_OUT_OF_MEMORY;
	}
	UNLOCK();
}

void alSourceUnqueueBuffers(ALuint name, ALsizei n, ALuint *buffers)
{
	LOCK();
	Source *s = source(name);
	const int done = s && s->streaming ? s->state == AL_STOPPED ? s->queued : s->state == AL_INITIAL ? 0 : s->index : 0;

	if (n > 0 && n <= done)
	{
		memcpy(buffers, s->queue, n * sizeof(*buffers));
		memmove(s->queue, s->queue + n, (s->queued - n) * sizeof(s->queue[0]));
		s->queued -= n;
		s->index = s->index > n ? s->index - n : 0;
	}
	else
	{
		if (n > 0)
			memset(buffers, 0, n * sizeof(*buffers));
		s_error = AL_INVALID_VALUE;
	}
	UNLOCK();
}

/* --------------------------------------------------------------- listener */

void alListenerf(ALenum p, ALfloat v)
{
	LOCK();
	if (p == AL_GAIN)
		s_listener.gain = v;
	UNLOCK();
}

void alListener3f(ALenum p, ALfloat x, ALfloat y, ALfloat z)
{
	const float v[] = { x, y, z };

	LOCK();
	if (p == AL_POSITION)
		memcpy(s_listener.place, v, sizeof(v));
	else if (p == AL_VELOCITY)
		memcpy(s_listener.velocity, v, sizeof(v));
	UNLOCK();
}

void alListenerfv(ALenum p, const ALfloat *v)
{
	LOCK();
	if (p == AL_ORIENTATION)
	{
		memcpy(s_listener.at, v, 3 * sizeof(float));
		memcpy(s_listener.up, v + 3, 3 * sizeof(float));
	}
	UNLOCK();
}

void alDistanceModel(ALenum model) { LOCK(); s_distance_model = model; UNLOCK(); }
void alDopplerFactor(ALfloat v) { LOCK(); s_doppler = v; UNLOCK(); }
void alSpeedOfSound(ALfloat v) { LOCK(); if (v > 0.0f) s_speed_of_sound = v; UNLOCK(); }

ALenum alGetError(void)
{
	const ALenum error = s_error;

	s_error = AL_NO_ERROR;
	return error;
}

/* ----------------------------------------------------------------- device */

static int s_dummy;

/* A new game in the same program: nothing of the old sounds stays. */
ALCdevice *alcOpenDevice(const ALCchar *name) { return (ALCdevice *)&s_dummy; }
ALCboolean alcCloseDevice(ALCdevice *d) { return ALC_TRUE; }
ALCcontext *alcCreateContext(ALCdevice *d, const ALCint *attr) { return (ALCcontext *)&s_dummy; }
ALCboolean alcMakeContextCurrent(ALCcontext *c) { return ALC_TRUE; }
ALCboolean alcSetThreadContext(ALCcontext *c) { return ALC_TRUE; }
void alcDestroyContext(ALCcontext *c) {}
ALCcontext *alcGetCurrentContext(void) { return (ALCcontext *)&s_dummy; }
ALCdevice *alcGetContextsDevice(ALCcontext *c) { return (ALCdevice *)&s_dummy; }
void *alcGetProcAddress(ALCdevice *d, const ALCchar *name) { return NULL; }
void *alGetProcAddress(const ALchar *name) { return NULL; }
ALCboolean alcIsExtensionPresent(ALCdevice *d, const ALCchar *name) { return ALC_FALSE; }
const ALCchar *alcGetString(ALCdevice *d, ALCenum param) { return ""; }

/* ----------------------------------------------------- the reverb of EFX */

void alGenEffects(ALsizei n, ALuint *e) { while (n-- > 0) *e++ = 1; }
void alDeleteEffects(ALsizei n, const ALuint *e) {}
void alEffecti(ALuint e, ALenum p, ALint v) {}
void alEffectfv(ALuint e, ALenum p, const ALfloat *v) {}

void alEffectf(ALuint e, ALenum p, ALfloat v)
{
	switch (p)
	{
		case AL_EAXREVERB_GAIN: s_effect.gain = v; break;
		case AL_EAXREVERB_GAINHF: s_effect.gain_hf = v; break;
		case AL_EAXREVERB_DECAY_TIME: s_effect.decay = v; break;
		case AL_EAXREVERB_DECAY_HFRATIO: s_effect.decay_hf = v; break;
		case AL_EAXREVERB_REFLECTIONS_GAIN: s_effect.early_gain = v; break;
		case AL_EAXREVERB_REFLECTIONS_DELAY: s_effect.early_delay = v; break;
		case AL_EAXREVERB_LATE_REVERB_GAIN: s_effect.late_gain = v; break;
		case AL_EAXREVERB_LATE_REVERB_DELAY: s_effect.late_delay = v; break;
	}
}

void alGenFilters(ALsizei n, ALuint *names)
{
	for (int i = 0; n > 0; n--, names++)
	{
		while (i < MAX_FILTERS && s_filters[i].used)
			i++;
		*names = i < MAX_FILTERS ? i + 1 : 0;
		if (i == MAX_FILTERS)
			continue;
		s_filters[i].used = 1;
		s_filters[i].gain = 1.0f;
	}
}

void alDeleteFilters(ALsizei n, const ALuint *names)
{
	for (; n > 0; n--, names++)
		if (*names > 0 && *names <= MAX_FILTERS)
			s_filters[*names - 1].used = 0;
}

void alFilteri(ALuint f, ALenum p, ALint v) {}

void alFilterf(ALuint f, ALenum p, ALfloat v)
{
	if (f > 0 && f <= MAX_FILTERS && p == AL_LOWPASS_GAIN)
		s_filters[f - 1].gain = v;
}

void alGenAuxiliaryEffectSlots(ALsizei n, ALuint *names)
{
	LOCK();
	for (int i = 0; n > 0; n--, names++)
	{
		while (i < MAX_SLOTS && s_slots[i].used)
			i++;
		*names = i < MAX_SLOTS ? i + 1 : 0;
		if (i == MAX_SLOTS)
		{
			s_error = AL_OUT_OF_MEMORY;
			continue;
		}
		memset(&s_slots[i].settings, 0, sizeof(s_slots[i].settings));
		s_slots[i].used = s_slots[i].changed = 1;
	}
	UNLOCK();
}

void alDeleteAuxiliaryEffectSlots(ALsizei n, const ALuint *names)
{
	LOCK();
	for (; n > 0; n--, names++)
	{
		if (*names < 1 || *names > MAX_SLOTS)
			continue;
		s_slots[*names - 1].used = 0;
		for (int i = 0; i < MAX_SOURCES; i++)
			if (s_sources[i].slot == *names)
				s_sources[i].slot = 0;
	}
	UNLOCK();
}

void alAuxiliaryEffectSloti(ALuint name, ALenum p, ALint v)
{
	LOCK();
	if (name > 0 && name <= MAX_SLOTS && p == AL_EFFECTSLOT_EFFECT)
	{
		s_slots[name - 1].settings = s_effect;
		s_slots[name - 1].changed = 1;
	}
	UNLOCK();
}

void alAuxiliaryEffectSlotf(ALuint s, ALenum p, ALfloat v) {}
