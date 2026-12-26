/* The mixer alone (port/audio/al_mix.c): pitch, sides, distance, Doppler, loops, queues. Run by
 * almix.sh for x86 and PowerPC, whose outputs must be the same. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <AL/al.h>
#include <AL/alext.h>
#include "al_mix.h"

void trace_call(int kind, const char *name, int ints, const int *iv, int floats, const float *fv) {}
void trace_data(int kind, const char *name, const void *data, int size, int count) {}

enum { FRAMES = 48000 };
static short s_out[2 * FRAMES];
static int s_failures;
static unsigned long long s_hash = 1469598103934665603ull;

static void render(void)
{
	for (int i = 0; i + 256 <= FRAMES; i += 256)
		AlMix_Render(s_out + 2 * i, 256);
	for (int i = 0; i < 2 * 47872; i++)
		s_hash = (s_hash ^ (unsigned short)s_out[i]) * 1099511628211ull;
}

/* over the half second in the middle */
static double level(int side)
{
	double sum = 0;

	for (int i = 12000; i < 36000; i++)
		sum += (double)s_out[2 * i + side] * s_out[2 * i + side];
	return sqrt(sum / 24000);
}

static double pitch(int side)
{
	int rises = 0;

	for (int i = 12000; i < 36000; i++)
		rises += s_out[2 * i + side] >= 0 && s_out[2 * i + side - 2] < 0;
	return rises * 2.0;
}

static void check(const char *what, double got, double wanted, double slack)
{
	const int ok = fabs(got - wanted) <= slack;

	s_failures += !ok;
	printf("%-28s %9.1f, wanted %9.1f  %s\n", what, got, wanted, ok ? "" : "FAIL");
}

int main(void)
{
	static short wave[22050];	/* a second of a 500 Hz square-free sine at 22050 Hz */
	ALuint buffer, parts[4], source, stream;
	ALint state, processed;

	for (int i = 0; i < 22050; i++)
		wave[i] = (short)(10000 * sin(2 * 3.14159265358979 * 500 * i / 22050));
	alGenBuffers(1, &buffer);
	alBufferData(buffer, AL_FORMAT_MONO16, wave, sizeof(wave), 22050);
	alDistanceModel(AL_INVERSE_DISTANCE_CLAMPED);
	alSpeedOfSound(343.3f);
	alGenSources(1, &source);
	alSourcei(source, AL_BUFFER, buffer);
	alSourcei(source, AL_LOOPING, AL_TRUE);
	alSourcef(source, AL_REFERENCE_DISTANCE, 10);
	alSourcef(source, AL_MAX_DISTANCE, 1000);

	const double middle = 10000 / sqrt(2) * sqrt(0.5);

	alSourcePlay(source);
	render();
	check("left, in the middle", level(0), middle, 40);
	check("right, in the middle", level(1), middle, 40);
	check("Hz", pitch(0), 500, 4);

	alSourcef(source, AL_PITCH, 2);
	alSourcef(source, AL_GAIN, 0.5f);
	render();
	check("Hz at pitch 2", pitch(0), 1000, 4);
	check("half gain", level(0), middle / 2, 30);
	alSourcef(source, AL_PITCH, 1);
	alSourcef(source, AL_GAIN, 1);

	/* the listener looks along -z: +x is its right */
	alSource3f(source, AL_POSITION, 10, 0, 0);
	render();
	check("right of the listener, L", level(0), 0, 2);
	check("right of the listener, R", level(1), 10000 / sqrt(2), 40);

	alSource3f(source, AL_POSITION, 0, 0, -40);
	render();
	check("four times as far", level(0), middle / 4, 20);

	/* coming at 34.33 m/s, a tenth of the speed of sound */
	alSource3f(source, AL_VELOCITY, 0, 0, 34.33f);
	render();
	check("Hz coming (Doppler)", pitch(0), 500 / 0.9, 5);
	alSource3f(source, AL_VELOCITY, 0, 0, -34.33f);
	render();
	check("Hz going (Doppler)", pitch(0), 500 / 1.1, 5);

	alSourceStop(source);
	render();
	check("stopped", level(0), 0, 0);
	alSourcei(source, AL_LOOPING, AL_FALSE);
	alSource3f(source, AL_POSITION, 0, 0, 0);
	alSource3f(source, AL_VELOCITY, 0, 0, 0);
	alSourcePlay(source);
	render();
	render();
	alGetSourcei(source, AL_SOURCE_STATE, &state);
	check("state after the end", state, AL_STOPPED, 0);

	/* too loud: turned down, not clipped */
	{
		ALuint loud[6];
		int flat = 0;

		alGenSources(6, loud);
		for (int i = 0; i < 6; i++)
		{
			alSourcei(loud[i], AL_BUFFER, buffer);
			alSourcei(loud[i], AL_LOOPING, AL_TRUE);
			alSourcePlay(loud[i]);
		}
		render();
		for (int i = 24000; i < 72000; i++)
			flat += abs(s_out[i]) >= 32767;
		check("samples at full scale, %", 100.0 * flat / 48000, 0, 3);
		alDeleteSources(6, loud);
		render();
	}

	/* streaming as the music does: 4 buffers of a quarter second, stereo */
	{
		static short stereo[4][22050];

		alGenBuffers(4, parts);
		alGenSources(1, &stream);
		alSourcei(stream, AL_SOURCE_RELATIVE, AL_TRUE);
		for (int p = 0; p < 4; p++)
		{
			for (int i = 0; i < 11025; i++)
				stereo[p][2 * i] = wave[(p * 11025 + i) % 22050];
			alBufferData(parts[p], AL_FORMAT_STEREO16, stereo[p], sizeof(stereo[p]), 44100);
		}
		alSourceQueueBuffers(stream, 4, parts);
		alSourcePlay(stream);
		render();
		check("queue, left", level(0), 10000 / sqrt(2), 40);
		check("queue, right (silent)", level(1), 0, 0);
		alGetSourcei(stream, AL_BUFFERS_PROCESSED, &processed);
		check("queue, buffers done", processed, 3, 0);
		alSourceUnqueueBuffers(stream, 3, parts);
		alSourceQueueBuffers(stream, 3, parts);
		alGetSourcei(stream, AL_BUFFERS_QUEUED, &processed);
		check("queue, buffers again", processed, 4, 0);
		render();
		alGetSourcei(stream, AL_SOURCE_STATE, &state);
		check("queue, played to its end", state, AL_STOPPED, 0);
	}

	printf("sound %016llx\n", s_hash);
	return s_failures != 0;
}
