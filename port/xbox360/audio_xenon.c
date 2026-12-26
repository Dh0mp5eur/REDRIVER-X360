/* Sound on the console: the mixer (port/audio) feeds the 48 kHz output in a thread of its own, after
 * the Driver 2 port's system_xenon.cpp; and SDL's threads, mutexes and conditions for the game's
 * music thread (eax/alstream.cpp), on pthreads. */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <xsdk/audio.h>
#include <xsdk/log.h>
#include <xsdk/thread.h>

#include <SDL.h>
#include "al_mix.h"

/* Hardware threads: the game's own is 0, the motors' 2. The mixer has the second core's other half
 * to itself, the music's reader, asleep most of the time, shares the motors'. */
enum { SOUND_THREAD = 3, MUSIC_THREAD = 2 };

static unsigned microseconds(void)
{
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return (unsigned)(now.tv_sec * 1000000u + now.tv_nsec / 1000u);
}

/* Mixes ahead of the console, which takes 256 samples at a time. */
static uint32_t sound_thread(void *context)
{
	enum { REPORT = 60 * XSDK_AUDIO_RATE_HZ / XSDK_AUDIO_FRAME_SAMPLES };	/* a minute */
	static short mix[2 * ALMIX_BLOCK];
	unsigned longest = 0, total = 0, frames = 0, silent = 0;

	for (;;)
	{
		float *frame;
		const NTSTATUS status = xsdk_audio_next_frame(1000, &frame);
		unsigned start, taken;
		float *left, *right;

		if (status == STATUS_IO_TIMEOUT)
			continue;
		if (status != STATUS_SUCCESS)
			return 0;
		start = microseconds();
		AlMix_Render(mix, XSDK_AUDIO_FRAME_SAMPLES);
		left = frame + XSDK_AUDIO_FRONT_LEFT * XSDK_AUDIO_FRAME_SAMPLES;
		right = frame + XSDK_AUDIO_FRONT_RIGHT * XSDK_AUDIO_FRAME_SAMPLES;
		memset(frame, 0, XSDK_AUDIO_FRAME_FLOATS * sizeof(float));
		for (int i = 0; i < XSDK_AUDIO_FRAME_SAMPLES; i++)
		{
			left[i] = mix[2 * i] / 32768.0f;
			right[i] = mix[2 * i + 1] / 32768.0f;
		}
		taken = microseconds() - start;
		xsdk_audio_queue_frame();

		total += taken;
		if (taken > longest)
			longest = taken;
		if (++frames < REPORT)
			continue;
		XsdkAudioStats stats;

		xsdk_audio_stats(&stats);
		xsdk_log_write("[sound] a minute: %u gaps, mixing %u us of 5333, at most %u", (unsigned)(stats.silent - silent),
			total / frames, longest);
		silent = stats.silent;
		frames = total = longest = 0;
	}
}

void start_sound(void)
{
	HANDLE thread;
	NTSTATUS status = xsdk_audio_open(0);

	if (NT_SUCCESS(status))
		status = xsdk_thread_create_on(&thread, 64 * 1024, sound_thread, 0, SOUND_THREAD);
	if (!NT_SUCCESS(status))
		xsdk_log_write("[sound] none: 0x%08X", (unsigned)status);
}

void stop_sound(void)
{
	xsdk_audio_close();
}

/* ------------------------------------------------------ SDL's threads */

struct SDL_Thread
{
	pthread_t thread;
	SDL_ThreadFunction fn;
	void *data;
};

static void *thread_start(void *context)
{
	struct SDL_Thread *t = context;

	xsdk_thread_move(MUSIC_THREAD);
	t->fn(t->data);
	return NULL;
}

SDL_Thread *SDL_CreateThread(SDL_ThreadFunction fn, const char *name, void *data)
{
	struct SDL_Thread *t = malloc(sizeof(*t));

	if (!t)
		return NULL;
	t->fn = fn;
	t->data = data;
	if (pthread_create(&t->thread, NULL, thread_start, t))
	{
		xsdk_log_write("[sound] no thread for %s", name);
		free(t);
		return NULL;
	}
	return t;
}

void SDL_WaitThread(SDL_Thread *t, int *status)
{
	if (!t)
		return;
	pthread_join(t->thread, NULL);
	free(t);
}

int SDL_SetThreadPriority(SDL_ThreadPriority priority) { return 0; }

/* SDL's mutexes may be locked again by their owner */
SDL_mutex *SDL_CreateMutex(void)
{
	pthread_mutex_t *m = malloc(sizeof(*m));
	pthread_mutexattr_t attributes;

	if (!m)
		return NULL;
	pthread_mutexattr_init(&attributes);
	pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_init(m, &attributes);
	pthread_mutexattr_destroy(&attributes);
	return (SDL_mutex *)m;
}

void SDL_DestroyMutex(SDL_mutex *m)
{
	if (!m)
		return;
	pthread_mutex_destroy((pthread_mutex_t *)m);
	free(m);
}

int SDL_LockMutex(SDL_mutex *m) { return pthread_mutex_lock((pthread_mutex_t *)m) ? -1 : 0; }
int SDL_UnlockMutex(SDL_mutex *m) { return pthread_mutex_unlock((pthread_mutex_t *)m) ? -1 : 0; }

SDL_cond *SDL_CreateCond(void)
{
	pthread_cond_t *c = malloc(sizeof(*c));

	if (c)
		pthread_cond_init(c, NULL);
	return (SDL_cond *)c;
}

void SDL_DestroyCond(SDL_cond *c)
{
	if (!c)
		return;
	pthread_cond_destroy((pthread_cond_t *)c);
	free(c);
}

int SDL_CondBroadcast(SDL_cond *c) { return pthread_cond_broadcast((pthread_cond_t *)c) ? -1 : 0; }
int SDL_CondWait(SDL_cond *c, SDL_mutex *m) { return pthread_cond_wait((pthread_cond_t *)c, (pthread_mutex_t *)m) ? -1 : 0; }
