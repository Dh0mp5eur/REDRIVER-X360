/* SDL replaced: a window that is always there and focused, no devices, no threads. */
#include <SDL.h>
#include "host.h"

static int s_dummy;
#define DUMMY ((void *)&s_dummy)

void UsePadOnly(void);	/* input.c */
void SDL_SetMainReady(void)
{
	if (host_pad())
		UsePadOnly();
}
int SDL_Init(Uint32 flags) { return 0; }
int SDL_InitSubSystem(Uint32 flags) { return 0; }
void SDL_QuitSubSystem(Uint32 flags) {}
void SDL_Quit(void) {}
const char *SDL_GetError(void) { return ""; }
SDL_bool SDL_SetHint(const char *name, const char *value) { return SDL_TRUE; }

Uint32 SDL_GetTicks(void) { host_advance(1); return host_ms(); }
Uint64 SDL_GetPerformanceCounter(void) { host_advance(1); return (Uint64)host_ms() * 1000; }
Uint64 SDL_GetPerformanceFrequency(void) { return 1000000; }
void SDL_Delay(Uint32 ms) { host_advance(ms); }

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
int SDL_GameControllerAddMappingsFromRW(SDL_RWops *rw, int freerw) { return 0; }
SDL_RWops *SDL_RWFromFile(const char *file, const char *mode) { return NULL; }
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
	return 0;
}
SDL_Haptic *SDL_HapticOpenFromJoystick(SDL_Joystick *j) { return NULL; }
void SDL_HapticClose(SDL_Haptic *h) {}
unsigned int SDL_HapticQuery(SDL_Haptic *h) { return 0; }
int SDL_HapticNewEffect(SDL_Haptic *h, SDL_HapticEffect *e) { return -1; }
int SDL_HapticRunEffect(SDL_Haptic *h, int effect, Uint32 n) { return -1; }
int SDL_HapticUpdateEffect(SDL_Haptic *h, int effect, SDL_HapticEffect *data) { return -1; }

int SDL_SetThreadPriority(SDL_ThreadPriority priority) { return 0; }
/* The music thread is not run: there is nothing to play it on. */
SDL_Thread *SDL_CreateThread(SDL_ThreadFunction fn, const char *name, void *data) { return DUMMY; }
void SDL_WaitThread(SDL_Thread *t, int *status) {}
SDL_mutex *SDL_CreateMutex(void) { return DUMMY; }
void SDL_DestroyMutex(SDL_mutex *m) {}
int SDL_LockMutex(SDL_mutex *m) { return 0; }
int SDL_UnlockMutex(SDL_mutex *m) { return 0; }
SDL_cond *SDL_CreateCond(void) { return DUMMY; }
void SDL_DestroyCond(SDL_cond *c) {}
int SDL_CondBroadcast(SDL_cond *c) { return 0; }
int SDL_CondWait(SDL_cond *c, SDL_mutex *m) { return 0; }
int SDL_AtomicSet(SDL_atomic_t *a, int v) { int old = a->value; a->value = v; return old; }
int SDL_AtomicGet(SDL_atomic_t *a) { return a->value; }

SDL_AudioSpec *SDL_LoadWAV_RW(SDL_RWops *src, int freesrc, SDL_AudioSpec *spec, Uint8 **buf, Uint32 *len) { return NULL; }
void SDL_FreeWAV(Uint8 *buf) {}
int SDL_strcasecmp(const char *a, const char *b) { return strcasecmp(a, b); }
size_t SDL_strlcpy(char *dst, const char *src, size_t size) { return (size_t)snprintf(dst, size, "%s", src); }
void SDL_GL_GetDrawableSize(SDL_Window *w, int *width, int *height) { host_size(width, height); }
