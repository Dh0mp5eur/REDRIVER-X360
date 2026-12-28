/* The SDL calls the game makes, on xSDK: time, controllers, one window of 1280x720; and the log and
 * crash report. The sound and the threads are in audio_xenon.c. The Xbox 360's counterpart of port/host/stubs/sdl.c, after the Driver 2 port's
 * system_xenon.cpp. */
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <xsdk/kernel.h>
#include <xsdk/log.h>
#include <xsdk/system.h>
#include <xsdk/thread.h>

#include <SDL.h>
#include "gpu.h"
#include "watch.h"

extern int gPlayerLanguage;		/* pres.c */

/* The game's, whose headers don't go with the kernel's */
extern int GameLevel, GameMode, FrameCount, gDebugLog, gDetailLevel, game_frame, GamePaused, gNight, gGameLoading, gDoMotelRoom;
extern char ReplayMode;
void UsePadOnly(void);
void start_sound(void);			/* audio_xenon.c */
void stop_sound(void);
int __real_WaitForSync(int delta);

static int s_dummy;
#define DUMMY ((void *)&s_dummy)

/* --------------------------------------------------------------------- log */

/* The game writes debug.log, opened again for each line */
void __wrap_LogQuick(char *text)
{
	if (text && *text)
		xsdk_log_write("[game] %s", text);
}

int SDL_ShowSimpleMessageBox(Uint32 flags, const char *title, const char *text, SDL_Window *w)
{
	xsdk_log_write("[message] %s: %s", title, text);
	return 0;
}

/* The farthest the left stick of any controller went sideways since the last report, 32767 at most */
static int s_stick_max;

/* host.h's, for the silent OpenAL */
void trace_call(int kind, const char *name, int ints, const int *iv, int floats, const float *fv) {}
void trace_data(int kind, const char *name, const void *data, int size, int count) {}

/* ------------------------------------------------------------------ faults */

/* Without a handler the log just stops at a crash. From ctr360's native_xsdk_fault.c (GPL-3.0), which
 * has the details; port/xbox360/where.sh names the addresses it logs. */
static volatile uint32_t s_in_fault;
static uint32_t read32(uint32_t address) { return *(volatile const uint32_t *)(uintptr_t)address; }

static int32_t fault_handler(uint32_t first, uint32_t b, uint32_t c, uint32_t d)
{
	const uint32_t record = read32(first), context = read32(first + 4), code = read32(record), params = read32(record + 16);
	const uint32_t iar = read32(context + 8), lr = read32(context + 12);
	const bool cpu = code == 0xC0000005u || code == 0xC000001Du || code == 0xC0000096u || code == 0x80000002u ||
		code == 0x80000001u || code == 0xC00000FDu || (code >= 0xC000008Cu && code <= 0xC0000095u);
	uint32_t frame;

	/* The kernel's and XAM's own are theirs. */
	if (!cpu || (iar >= 0x80000000u && iar < 0x82000000u))
		return 0;
	if (__atomic_exchange_n(&s_in_fault, 1u, __ATOMIC_ACQUIRE))
		return 0;

	xsdk_log_write("[fault] code %08X at %08X, lr %08X, %s %08X, hardware thread %u", (unsigned)code, (unsigned)iar, (unsigned)lr,
		params > 1 && read32(record + 20) ? "writing" : "reading", (unsigned)(params > 1 ? read32(record + 24) : 0),
		(unsigned)xsdk_thread_hardware_thread());
	for (int r = 0; r < 32; r += 8)
	{
		unsigned g[8];

		for (int i = 0; i < 8; i++)
			g[i] = read32(context + 0x18 + 8 * (r + i) + 4);
		xsdk_log_write("[fault] r%-2d %08X %08X %08X %08X %08X %08X %08X %08X", r, g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[7]);
	}
	frame = read32(context + 0x18 + 8 + 4);
	for (int i = 0; i < 16 && frame >= 0x00070000u && frame < 0x7FFF0000u && !(frame & 3); i++)
	{
		const uint32_t next = read32(frame);

		if (next <= frame || next - frame > 0x100000u || next >= 0x7FFF0000u)
			break;
		xsdk_log_write("[fault] called from %08X", (unsigned)read32(next + 4));
		frame = next;
	}
	xsdk_log_close();
	XamLoaderTerminateTitle();
	return 0;
}

static void install_fault_handler(void)
{
	HANDLE kernel = 0;
	void *set = 0;
	const uint32_t handler = (uint32_t)(uintptr_t)fault_handler;

	if (XexGetModuleHandle("xboxkrnl.exe", &kernel) != 0 || XexGetProcedureAddress(kernel, 0x36D, &set) < 0 || !set)
	{
		xsdk_log_write("[fault] no handler: a crash will leave no trace");
		return;
	}
	((uint32_t (*)(uint32_t, uint32_t))set)(handler, handler);
}

/* -------------------------------------------------------------------- time */

static Uint64 nanoseconds(void)
{
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 1000000000ull + now.tv_nsec;
}

static Uint64 s_started;

static Uint32 milliseconds(void) { return (Uint32)((nanoseconds() - s_started) / 1000000); }

/* The game's timers count seconds and look at the music: they run in its own thread, when it asks for
 * the time or for events, so that they never cut in. */
static struct { void *param; SDL_TimerCallback call; Uint32 due, interval; } s_timers[8];

static void run_timers(Uint32 now)
{
	static bool busy;

	if (busy)
		return;
	busy = true;
	for (int i = 0; i < 8; i++)
		if (s_timers[i].call && (Sint32)(now - s_timers[i].due) >= 0)
		{
			const Uint32 next = s_timers[i].call(s_timers[i].interval, s_timers[i].param);

			if (next)
				s_timers[i].due = now - s_timers[i].due > 1000 ? now + next : s_timers[i].due + next;
			else
				s_timers[i].call = NULL;
		}
	busy = false;
}

SDL_TimerID SDL_AddTimer(Uint32 interval, SDL_TimerCallback call, void *param)
{
	for (int i = 0; i < 8; i++)
		if (!s_timers[i].call)
		{
			s_timers[i].param = param;
			s_timers[i].interval = interval;
			s_timers[i].due = milliseconds() + interval;
			s_timers[i].call = call;
			return i + 1;
		}
	return 0;
}

SDL_bool SDL_RemoveTimer(SDL_TimerID id)
{
	if (id < 1 || id > 8)
		return SDL_FALSE;
	s_timers[id - 1].call = NULL;
	return SDL_TRUE;
}

Uint32 SDL_GetTicks(void)
{
	const Uint32 now = milliseconds();

	run_timers(now);
	return now;
}

Uint64 SDL_GetPerformanceCounter(void) { return nanoseconds(); }
Uint64 SDL_GetPerformanceFrequency(void) { return 1000000000ull; }
void SDL_Delay(Uint32 ms) { xsdk_thread_sleep(ms); }

/* Where the time of a frame goes: these calls of the game, the mirror's view counted in the others too */
enum { T_TRAFFIC, T_PHYSICS, T_MAP, T_CARS, T_PEDESTRIANS, T_MIRROR, TIMES };
static Uint64 s_times[TIMES];
#define TIMED(which, name, parameters, arguments) \
	void __real_##name parameters; \
	void __wrap_##name parameters \
	{ \
		const Uint64 from = nanoseconds(); \
		__real_##name arguments; \
		s_times[which] += nanoseconds() - from; \
	}
TIMED(T_TRAFFIC, ControlAI, (void), ())
TIMED(T_PHYSICS, GlobalTimeStep, (void), ())
TIMED(T_MAP, DrawMap, (int update), (update))
TIMED(T_CARS, DrawCivilianCars, (void), ())
TIMED(T_PEDESTRIANS, DisplayPedestrians, (void), ())
TIMED(T_MIRROR, DrawRearViewMirror, (void), ())

/* From here to the swap, the frame is drawn */
static Uint64 s_draw_from, s_draw;
void __real_StartOfFrame(void);
void __wrap_StartOfFrame(void)
{
	s_draw_from = nanoseconds();
	__real_StartOfFrame();
}
void __real_EndOfFrame(void);
void __wrap_EndOfFrame(void)
{
	__real_EndOfFrame();
	if (s_draw_from)
		s_draw += nanoseconds() - s_draw_from;
	s_draw_from = 0;
}

static struct { Uint64 since, last, longest, idle; unsigned frames, ticks, paused, over[3]; } s_report;

/* Work: what the processor does in a frame, the wait for the next 20 ms left out. Over 20 ms, a frame is lost. */
static void report(Uint64 now)
{
	char text[512];
	const unsigned f = s_report.frames;

	if (!f)
		return;
	xsdk_log_write("[game] level %d, mode %d, detail %d, FrameCount %d: %u frames, %u ticks in %u ms, longest frame %u us, %u us idle per frame",
		GameLevel, GameMode, gDetailLevel, FrameCount, f, s_report.ticks, (unsigned)((now - s_report.since) / 1000000),
		(unsigned)(s_report.longest / 1000), (unsigned)(s_report.idle / f / 1000));
#define PER_FRAME(ns) (unsigned)((ns) / f / 1000)
	xsdk_log_write("[time] us per frame: drawing %u, of which map %u, cars %u, pedestrians %u, mirror %u (all of its view); "
		"traffic %u, physics %u; frames of more than 16, 18, 20 ms of work: %u, %u, %u; paused: %u",
		PER_FRAME(s_draw), PER_FRAME(s_times[T_MAP]), PER_FRAME(s_times[T_CARS]), PER_FRAME(s_times[T_PEDESTRIANS]),
		PER_FRAME(s_times[T_MIRROR]), PER_FRAME(s_times[T_TRAFFIC]), PER_FRAME(s_times[T_PHYSICS]),
		s_report.over[0], s_report.over[1], s_report.over[2], s_report.paused);
	watch_counts(text, sizeof(text));
	xsdk_log_write("[scene] mean (most) per frame: %s", text);
	watch_settings(text, sizeof(text));
	xsdk_log_write("[options] %s", text);
	xsdk_log_write("[pad] left stick, sideways: %d at most", s_stick_max);
	s_stick_max = 0;
	memset(&s_report, 0, sizeof(s_report));
	memset(s_times, 0, sizeof(s_times));
	s_draw = 0;
}

/* The game waits here for its next 20 ms. It asks again and again for the time, on a hardware thread
 * nothing else needs. Every 5 seconds, and when a game starts or its options change: 250 ticks are full
 * speed, and fewer frames than ticks were drawn if the console was late. */
int __wrap_WaitForSync(int delta)
{
	static int games;
	const Uint64 from = nanoseconds();
	const int passed = __real_WaitForSync(delta);
	const Uint64 now = nanoseconds(), work = s_report.last ? from - s_report.last : 0;
	char text[512];

	if (gGameLoading && !gDoMotelRoom && game_frame == 0)	/* GameInit's, the level is loaded */
	{
		report(now);
		watch_frame();
		watch_counts(text, sizeof(text));	/* forgets them */
		watch_settings(text, sizeof(text));
		xsdk_log_write("[start] ======== game %d: %s, mission %d, %s%s ========", ++games, watch_city(), GameMode,
			gNight ? "night" : "day", ReplayMode == 2 ? ", replay" : "");
		xsdk_log_write("[start] %s", text);
		s_report.since = now;
		return passed;
	}
	if (work > s_report.longest)
		s_report.longest = work;
	for (int i = 0; i < 3; i++)
		s_report.over[i] += work > (16 + 2 * i) * 1000000ull;
	s_report.last = now;
	s_report.idle += now - from;
	s_report.frames++;
	s_report.ticks += passed;
	s_report.paused += GamePaused != 0;
	if (!s_report.since)
		s_report.since = now;
	if (watch_frame())
	{
		watch_settings(text, sizeof(text));
		xsdk_log_write("[change] the options are now: %s", text);
	}
	if (now - s_report.since >= 5000000000ull)
	{
		report(now);
		s_report.since = s_report.last = now;
	}
	return passed;
}

/* ------------------------------------------------------------- controllers */

typedef struct Pad
{
	INPUT_GAMEPAD now;
	int id;						/* SDL's instance: another one each time it is connected; -1 none */
	/* The game asks for a time, the motors' thread stops them when it is over, even while the game loads. */
	volatile unsigned motors;	/* the big one's speed << 16 | the small one's */
	volatile Uint32 until;
	unsigned motors_set;		/* that thread's */
} Pad;

enum { PADS = 4 };
static Pad s_pads[PADS] = { { .id = -1 }, { .id = -1 }, { .id = -1 }, { .id = -1 } };
static bool s_pads_started, s_focus_told;

/* Up to one of each kind waits for each controller */
static struct { Uint32 type; int which; } s_events[PADS * 4];
static int s_event_count;

static void push_event(Uint32 type, int which)
{
	if (s_event_count == PADS * 4)
	{
		memmove(s_events, s_events + 1, sizeof(s_events) - sizeof(s_events[0]));
		s_event_count--;
	}
	s_events[s_event_count].type = type;
	s_events[s_event_count++].which = which;
}

/* SDL's device number: those connected, in the console's order */
static int device_user(int index)
{
	for (int i = 0; i < PADS; i++)
		if (s_pads[i].id >= 0 && index-- == 0)
			return i;
	return -1;
}

static void read_pads(void)
{
	static Uint32 next_search;
	static int searched, ids;
	const Uint32 now = milliseconds();
	int search = -1;

	/* asking for one that isn't there is slow: one place at a time, all of them in half a second */
	if (s_pads_started && (Sint32)(now - next_search) >= 0)
	{
		search = searched++ % PADS;
		next_search = now + 125;
	}
	for (int i = 0; i < PADS; i++)
	{
		Pad *p = &s_pads[i];
		INPUT_STATE state;
		bool there;

		if (s_pads_started && p->id < 0 && i != search)
			continue;
		memset(&state, 0, sizeof(state));
		there = XamInputGetState(i, 0, &state) == ERROR_SUCCESS;
		p->now = state.gamepad;
		if (abs(p->now.thumb_lx) > s_stick_max)
			s_stick_max = abs(p->now.thumb_lx) > 32767 ? 32767 : abs(p->now.thumb_lx);
		if (there == (p->id >= 0))
			continue;
		if (there)
		{
			int index = 0;

			p->id = ids++;
			for (int j = 0; j < i; j++)
				index += s_pads[j].id >= 0;
			push_event(SDL_CONTROLLERDEVICEADDED, index);
		}
		else
		{
			memset(&p->now, 0, sizeof(p->now));
			push_event(SDL_CONTROLLERDEVICEREMOVED, p->id);
			p->id = -1;
			p->motors = 0;
		}
		xsdk_log_write("[pad] controller %d: %s", i + 1, there ? "connected" : "gone");
	}
	s_pads_started = true;
}

static volatile bool s_stop_motors;

static uint32_t motor_thread(void *context)
{
	unsigned told = 0;

	while (!s_stop_motors)
	{
		for (int i = 0; i < PADS; i++)
		{
			Pad *p = &s_pads[i];
			const unsigned wanted = (Sint32)(milliseconds() - p->until) < 0 ? p->motors : 0;
			const INPUT_VIBRATION speed = { (uint16_t)(wanted >> 16), (uint16_t)wanted };
			uint32_t result;

			if (wanted == p->motors_set)
				continue;
			result = XamInputSetState(i, 0, &speed);
			if (told < 3)
			{
				told++;
				xsdk_log_write("[pad] controller %d: motors %04X %04X, result %u", i + 1, (unsigned)speed.left_motor_speed,
					(unsigned)speed.right_motor_speed, (unsigned)result);
			}
			p->motors_set = wanted;
		}
		xsdk_thread_sleep(10);
	}
	return 0;
}

int SDL_NumJoysticks(void)
{
	int count = 0;

	read_pads();
	for (int i = 0; i < PADS; i++)
		count += s_pads[i].id >= 0;
	return count;
}

SDL_bool SDL_IsGameController(int i) { return device_user(i) >= 0; }
const char *SDL_JoystickNameForIndex(int i) { return "Xbox 360 Controller"; }
SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int i) { const int user = device_user(i); return user < 0 ? -1 : s_pads[user].id; }
SDL_GameController *SDL_GameControllerOpen(int i) { const int user = device_user(i); return user < 0 ? NULL : (SDL_GameController *)&s_pads[user]; }
void SDL_GameControllerClose(SDL_GameController *c) {}
const char *SDL_GameControllerName(SDL_GameController *c) { return "Xbox 360 Controller"; }
SDL_bool SDL_GameControllerGetAttached(SDL_GameController *c) { return c && ((Pad *)c)->id >= 0; }
SDL_Joystick *SDL_GameControllerGetJoystick(SDL_GameController *c) { return (SDL_Joystick *)c; }
SDL_JoystickID SDL_JoystickInstanceID(SDL_Joystick *j) { return j ? ((Pad *)j)->id : -1; }

/* Up is negative for SDL */
Sint16 SDL_GameControllerGetAxis(SDL_GameController *c, SDL_GameControllerAxis a)
{
	const INPUT_GAMEPAD *p = &((Pad *)c)->now;

	switch (a)
	{
		case SDL_CONTROLLER_AXIS_LEFTX: return p->thumb_lx;
		case SDL_CONTROLLER_AXIS_LEFTY: return -1 - p->thumb_ly;
		case SDL_CONTROLLER_AXIS_RIGHTX: return p->thumb_rx;
		case SDL_CONTROLLER_AXIS_RIGHTY: return -1 - p->thumb_ry;
		case SDL_CONTROLLER_AXIS_TRIGGERLEFT: return p->left_trigger * 128;
		case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: return p->right_trigger * 128;
		default: return 0;
	}
}

Uint8 SDL_GameControllerGetButton(SDL_GameController *c, SDL_GameControllerButton b)
{
	static const uint16_t masks[] = { INPUT_GAMEPAD_A, INPUT_GAMEPAD_B, INPUT_GAMEPAD_X, INPUT_GAMEPAD_Y, INPUT_GAMEPAD_BACK, 0,
		INPUT_GAMEPAD_START, INPUT_GAMEPAD_LEFT_THUMB, INPUT_GAMEPAD_RIGHT_THUMB, INPUT_GAMEPAD_LEFT_SHOULDER,
		INPUT_GAMEPAD_RIGHT_SHOULDER, INPUT_GAMEPAD_DPAD_UP, INPUT_GAMEPAD_DPAD_DOWN, INPUT_GAMEPAD_DPAD_LEFT, INPUT_GAMEPAD_DPAD_RIGHT };

	return (unsigned)b < sizeof(masks) / sizeof(masks[0]) && (((Pad *)c)->now.buttons & masks[b]) != 0;
}

SDL_bool SDL_GameControllerHasRumble(SDL_GameController *c) { return SDL_TRUE; }

int SDL_GameControllerRumble(SDL_GameController *c, Uint16 low, Uint16 high, Uint32 ms)
{
	Pad *p = (Pad *)c;

	p->motors = (unsigned)low << 16 | high;
	p->until = milliseconds() + ms;
	return 0;
}

int SDL_GameControllerAddMappingsFromRW(SDL_RWops *rw, int freerw)
{
	if (rw && freerw)
		fclose((FILE *)rw);	/* common/wav.c */
	return 0;
}
int SDL_JoystickIsHaptic(SDL_Joystick *j) { return 0; }
SDL_Haptic *SDL_HapticOpenFromJoystick(SDL_Joystick *j) { return NULL; }
void SDL_HapticClose(SDL_Haptic *h) {}
unsigned int SDL_HapticQuery(SDL_Haptic *h) { return 0; }
int SDL_HapticNewEffect(SDL_Haptic *h, SDL_HapticEffect *e) { return -1; }
int SDL_HapticRunEffect(SDL_Haptic *h, int effect, Uint32 n) { return -1; }
int SDL_HapticUpdateEffect(SDL_Haptic *h, int effect, SDL_HapticEffect *data) { return -1; }

const Uint8 *SDL_GetKeyboardState(int *count)
{
	static const Uint8 none[SDL_NUM_SCANCODES];

	return none;
}

void SDL_PumpEvents(void)
{
	run_timers(milliseconds());
	read_pads();
}

int SDL_PollEvent(SDL_Event *event)
{
	memset(event, 0, sizeof(*event));
	if (!s_focus_told)
	{
		s_focus_told = true;
		event->type = SDL_WINDOWEVENT;
		event->window.event = SDL_WINDOWEVENT_FOCUS_GAINED;
		return 1;
	}
	run_timers(milliseconds());
	if (!s_event_count)
		return 0;
	event->type = s_events[0].type;
	event->cdevice.which = s_events[0].which;
	memmove(s_events, s_events + 1, --s_event_count * sizeof(s_events[0]));
	return 1;
}

/* ------------------------------------------------------------------- start */

static void stop(void)
{
	const INPUT_VIBRATION still = { 0, 0 };

	s_stop_motors = true;
	xsdk_thread_sleep(25);			/* it may be setting them */
	for (int i = 0; i < PADS; i++)
		if (s_pads[i].id >= 0)
			XamInputSetState(i, 0, &still);
	stop_sound();
}

/* The console's language, as GameLanguageNames; -1 for one the game was never sold in. */
static int game_language(void)
{
	switch (xsdk_system_language())
	{
	case XSDK_LANGUAGE_ENGLISH: return 0;
	case XSDK_LANGUAGE_FRENCH: return 1;
	case XSDK_LANGUAGE_GERMAN: return 2;
	case XSDK_LANGUAGE_SPANISH: return 3;
	case XSDK_LANGUAGE_ITALIAN: return 4;
	default: return -1;
	}
}

/* The first thing main does */
void SDL_SetMainReady(void)
{
	static char line[1024];
	HANDLE thread;

	s_started = nanoseconds();
	setvbuf(stdout, line, _IOLBF, sizeof(line));
	xsdk_log_write("redriver-360, built " __DATE__ " " __TIME__ ", console language %u", (unsigned)xsdk_system_language());
	gPlayerLanguage = game_language();
	install_fault_handler();
	mkdir("SAVES", 0777);			/* the game writes scores and replays there without making it */
	gDebugLog = 0;					/* what doesn't go through __wrap_LogQuick */
	UsePadOnly();
	if (!NT_SUCCESS(xsdk_thread_create_on(&thread, 64 * 1024, motor_thread, 0, 2)))
		xsdk_log_write("[pad] no thread for the motors");
	start_sound();
	atexit(stop);
}

int SDL_Init(Uint32 flags) { return 0; }
int SDL_InitSubSystem(Uint32 flags) { return 0; }
void SDL_QuitSubSystem(Uint32 flags) {}
void SDL_Quit(void) {}
const char *SDL_GetError(void) { return ""; }
SDL_bool SDL_SetHint(const char *name, const char *value) { return SDL_TRUE; }
size_t SDL_strlcpy(char *to, const char *from, size_t size) { return strlcpy(to, from, size); }
int SDL_strcasecmp(const char *a, const char *b) { return strcasecmp(a, b); }

/* ------------------------------------------------------------------ window */

SDL_Window *SDL_CreateWindow(const char *title, int x, int y, int w, int h, Uint32 flags) { return DUMMY; }
void SDL_SetWindowMinimumSize(SDL_Window *w, int width, int height) {}
int SDL_SetWindowFullscreen(SDL_Window *w, Uint32 flags) { return 0; }
Uint32 SDL_GetWindowFlags(SDL_Window *w) { return SDL_WINDOW_INPUT_FOCUS; }
void SDL_GetWindowSize(SDL_Window *w, int *width, int *height) { *width = GPU_SCREEN_W; *height = GPU_SCREEN_H; }
void SDL_GL_GetDrawableSize(SDL_Window *w, int *width, int *height) { *width = GPU_SCREEN_W; *height = GPU_SCREEN_H; }
void SDL_GL_SwapWindow(SDL_Window *w) {}	/* gpu_present has shown the picture */
void SDL_RaiseWindow(SDL_Window *w) {}
int SDL_ShowCursor(int toggle) { return 0; }
void SDL_AddEventWatch(SDL_EventFilter filter, void *data) {}

/* -------------------------------------------------------- atomics, videos */

int SDL_AtomicSet(SDL_atomic_t *a, int v) { return __atomic_exchange_n(&a->value, v, __ATOMIC_SEQ_CST); }
int SDL_AtomicGet(SDL_atomic_t *a) { return __atomic_load_n(&a->value, __ATOMIC_SEQ_CST); }
