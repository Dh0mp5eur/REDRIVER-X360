/* SDL replaced: a window that is always there and focused, no devices, no threads. */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "host.h"

static int s_dummy;
#define DUMMY ((void *)&s_dummy)

void UsePadOnly(void);	/* input.c */
extern int gPlayerLanguage;	/* pres.c */
void SDL_SetMainReady(void)
{
	const char *language = getenv("HOST_LANGUAGE");

	if (language)
		gPlayerLanguage = atoi(language);
	if (host_pad())
		UsePadOnly();
}
int SDL_Init(Uint32 flags) { return 0; }
int SDL_InitSubSystem(Uint32 flags) { return 0; }
void SDL_QuitSubSystem(Uint32 flags) {}
void SDL_Quit(void) {}
const char *SDL_GetError(void) { return ""; }
SDL_bool SDL_SetHint(const char *name, const char *value) { return SDL_TRUE; }

/* Asking for the time lets a millisecond pass, except in the other threads. */
Uint32 SDL_GetTicks(void) { if (!host_in_thread()) host_advance(1); return host_ms(); }
Uint64 SDL_GetPerformanceCounter(void) { if (!host_in_thread()) host_advance(1); return (Uint64)host_ms() * 1000; }
Uint64 SDL_GetPerformanceFrequency(void) { return 1000000; }
static void delay_thread(Uint32 ms);
void SDL_Delay(Uint32 ms) { if (host_in_thread()) delay_thread(ms); else host_advance(ms); }

SDL_Window *SDL_CreateWindow(const char *title, int x, int y, int w, int h, Uint32 flags) { return DUMMY; }
void SDL_SetWindowMinimumSize(SDL_Window *w, int width, int height) {}
int SDL_SetWindowFullscreen(SDL_Window *w, Uint32 flags) { return 0; }
Uint32 SDL_GetWindowFlags(SDL_Window *w) { return SDL_WINDOW_INPUT_FOCUS; }
/* HOST_SIZE=1280x720: the window, whose size the game draws at */
void host_size(int *width, int *height)
{
	const char *size = getenv("HOST_SIZE");

	*width = 640, *height = 480;
	if (size)
		sscanf(size, "%dx%d", width, height);
}
void SDL_GetWindowSize(SDL_Window *w, int *width, int *height) { host_size(width, height); }
void SDL_RaiseWindow(SDL_Window *w) {}
int SDL_ShowCursor(int toggle) { return 0; }
void SDL_AddEventWatch(SDL_EventFilter filter, void *data) {}
int SDL_ShowSimpleMessageBox(Uint32 flags, const char *title, const char *text, SDL_Window *w)
{
	fprintf(stderr, "host: message box [%s] %s\n", title, text);
	return 0;
}

int SDL_PollEvent(SDL_Event *event)
{
	static int focused;

	if (focused)
		return 0;
	focused = 1;
	memset(event, 0, sizeof(*event));
	event->type = SDL_WINDOWEVENT;
	event->window.event = SDL_WINDOWEVENT_FOCUS_GAINED;
	return 1;
}

void SDL_PumpEvents(void) { host_advance(1); }
const Uint8 *SDL_GetKeyboardState(int *count) { return host_keys(); }

/* HOST_PAD: one controller, there from the start */
static int s_rumbles;
int SDL_NumJoysticks(void) { return host_pad() != NULL; }
SDL_bool SDL_IsGameController(int i) { return host_pad() != NULL; }
const char *SDL_JoystickNameForIndex(int i) { return ""; }
SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int i) { return -1; }
SDL_JoystickID SDL_JoystickInstanceID(SDL_Joystick *j) { return -1; }
int SDL_JoystickIsHaptic(SDL_Joystick *j) { return 0; }
int SDL_GameControllerAddMappingsFromRW(SDL_RWops *rw, int freerw)
{
	if (rw && freerw)
		fclose((FILE *)rw);	/* common/wav.c */
	return 0;
}
SDL_GameController *SDL_GameControllerOpen(int i) { return host_pad() ? DUMMY : NULL; }
void SDL_GameControllerClose(SDL_GameController *c) {}
const char *SDL_GameControllerName(SDL_GameController *c) { return ""; }
SDL_bool SDL_GameControllerGetAttached(SDL_GameController *c) { return host_pad() != NULL; }
SDL_Joystick *SDL_GameControllerGetJoystick(SDL_GameController *c) { return NULL; }
Sint16 SDL_GameControllerGetAxis(SDL_GameController *c, SDL_GameControllerAxis a) { return host_pad()->axes[a]; }
Uint8 SDL_GameControllerGetButton(SDL_GameController *c, SDL_GameControllerButton b) { return host_pad()->buttons[b]; }
SDL_bool SDL_GameControllerHasRumble(SDL_GameController *c) { return SDL_TRUE; }
int SDL_GameControllerRumble(SDL_GameController *c, Uint16 low, Uint16 high, Uint32 ms)
{
	if (s_rumbles++ < 5 && getenv("HOST_VERBOSE"))
		printf("host: rumble %u %u, %u ms, frame %u\n", low, high, (unsigned)ms, host_frames());
	if (getenv("HOST_RUMBLE"))
	{
		static FILE *file;

		if (!file)
			file = fopen(getenv("HOST_RUMBLE"), "w");
		if (file)
		{
			fprintf(file, "%u %u %u\n", host_frames(), low, high);
			fflush(file);	/* the game leaves without closing it */
		}
	}
	return 0;
}
SDL_Haptic *SDL_HapticOpenFromJoystick(SDL_Joystick *j) { return NULL; }
void SDL_HapticClose(SDL_Haptic *h) {}
unsigned int SDL_HapticQuery(SDL_Haptic *h) { return 0; }
int SDL_HapticNewEffect(SDL_Haptic *h, SDL_HapticEffect *e) { return -1; }
int SDL_HapticRunEffect(SDL_Haptic *h, int effect, Uint32 n) { return -1; }
int SDL_HapticUpdateEffect(SDL_Haptic *h, int effect, SDL_HapticEffect *data) { return -1; }

int SDL_SetThreadPriority(SDL_ThreadPriority priority) { return 0; }

/* The game's threads (the music's) take turns with the game's own, so that a run is the same each
 * time: one runs when the virtual clock reaches the end of its SDL_Delay, or when the game waits for
 * it on a condition. Never two at once, so the mutexes have nothing to do. */
struct SDL_Thread
{
	pthread_t thread;
	SDL_ThreadFunction fn;
	void *data;
	unsigned wake;
	int turn, done;
};
enum { THREADS = 4 };
static struct SDL_Thread s_threads[THREADS];
static __thread struct SDL_Thread *s_self;
static pthread_mutex_t s_turn_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_turned = PTHREAD_COND_INITIALIZER;

/* Hands the turn to the thread (1) or back to the game (0), and waits for it to come back. */
static void pass_turn(struct SDL_Thread *t, int to)
{
	pthread_mutex_lock(&s_turn_lock);
	t->turn = to;
	pthread_cond_broadcast(&s_turned);
	while (t->turn == to && !(to && t->done))
		pthread_cond_wait(&s_turned, &s_turn_lock);
	pthread_mutex_unlock(&s_turn_lock);
}

static void delay_thread(Uint32 ms)
{
	s_self->wake = host_ms() + (ms ? ms : 1);
	pthread_mutex_lock(&s_turn_lock);
	s_self->turn = 0;
	pthread_cond_broadcast(&s_turned);
	while (!s_self->turn)
		pthread_cond_wait(&s_turned, &s_turn_lock);
	pthread_mutex_unlock(&s_turn_lock);
}

static void *thread_start(void *context)
{
	struct SDL_Thread *t = context;

	s_self = t;
	pthread_mutex_lock(&s_turn_lock);
	while (!t->turn)
		pthread_cond_wait(&s_turned, &s_turn_lock);
	pthread_mutex_unlock(&s_turn_lock);
	t->fn(t->data);
	pthread_mutex_lock(&s_turn_lock);
	t->done = 1;
	t->turn = 0;
	pthread_cond_broadcast(&s_turned);
	pthread_mutex_unlock(&s_turn_lock);
	return NULL;
}

int host_in_thread(void) { return s_self != NULL; }

/* all: even those still waiting */
void host_run_threads(int all)
{
	if (s_self)
		return;
	for (int i = 0; i < THREADS; i++)
		if (s_threads[i].fn && !s_threads[i].done && (all || host_ms() >= s_threads[i].wake))
			pass_turn(&s_threads[i], 1);
}

SDL_Thread *SDL_CreateThread(SDL_ThreadFunction fn, const char *name, void *data)
{
	for (int i = 0; i < THREADS; i++)
		if (!s_threads[i].fn)
		{
			struct SDL_Thread *t = &s_threads[i];

			memset(t, 0, sizeof(*t));
			t->fn = fn;
			t->data = data;
			if (pthread_create(&t->thread, NULL, thread_start, t))
			{
				t->fn = NULL;
				return NULL;
			}
			return t;
		}
	return NULL;
}

void SDL_WaitThread(SDL_Thread *t, int *status)
{
	if (!t)
		return;
	while (!t->done)
	{
		/* it may wait for time that no longer passes */
		host_advance(1);
		if (!t->done)
			pass_turn(t, 1);
	}
	pthread_join(t->thread, NULL);
	t->fn = NULL;
}

SDL_mutex *SDL_CreateMutex(void) { return DUMMY; }
void SDL_DestroyMutex(SDL_mutex *m) {}
int SDL_LockMutex(SDL_mutex *m) { return 0; }
int SDL_UnlockMutex(SDL_mutex *m) { return 0; }
SDL_cond *SDL_CreateCond(void) { return DUMMY; }
void SDL_DestroyCond(SDL_cond *c) {}
int SDL_CondBroadcast(SDL_cond *c) { return 0; }
int SDL_CondWait(SDL_cond *c, SDL_mutex *m) { host_run_threads(1); return 0; }
int SDL_AtomicSet(SDL_atomic_t *a, int v) { int old = a->value; a->value = v; return old; }
int SDL_AtomicGet(SDL_atomic_t *a) { return a->value; }

int SDL_strcasecmp(const char *a, const char *b) { return strcasecmp(a, b); }
size_t SDL_strlcpy(char *dst, const char *src, size_t size) { return (size_t)snprintf(dst, size, "%s", src); }
void SDL_GL_GetDrawableSize(SDL_Window *w, int *width, int *height) { host_size(width, height); }
