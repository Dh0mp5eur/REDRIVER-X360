/* The host's clock, keys, screenshots and crash report (host.h). */
#include <execinfo.h>
#include <signal.h>
#include <unistd.h>
#include <SDL.h>
#include "host.h"
#include "watch.h"

static unsigned s_ms, s_frame;
static Uint8 s_keys[SDL_NUM_SCANCODES];

static struct { void *param; SDL_TimerCallback call; unsigned due, interval; } s_timers[8];

unsigned host_ms(void) { return s_ms; }
unsigned host_frames(void) { return s_frame; }

/* Lets time pass, a millisecond at a time, and runs the timers that come due. */
void host_advance(unsigned ms)
{
	static int busy;

	while (ms--)
	{
		s_ms++;
		if (busy)
			continue;
		busy = 1;
		for (int i = 0; i < 8; i++)
			if (s_timers[i].call && s_ms >= s_timers[i].due)
			{
				Uint32 next = s_timers[i].call(s_timers[i].interval, s_timers[i].param);
				if (next)
					s_timers[i].due += next;
				else
					s_timers[i].call = NULL;
			}
		host_run_threads(0);
		host_sound_advance();
		busy = 0;
	}
}

SDL_TimerID SDL_AddTimer(Uint32 interval, SDL_TimerCallback call, void *param)
{
	for (int i = 0; i < 8; i++)
		if (!s_timers[i].call)
		{
			s_timers[i].call = call;
			s_timers[i].param = param;
			s_timers[i].interval = interval;
			s_timers[i].due = s_ms + interval;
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

static int scancode(const char *name, size_t len)
{
	static const struct { const char *name; int code; } keys[] = {
		{ "return", SDL_SCANCODE_RETURN }, { "escape", SDL_SCANCODE_ESCAPE },
		{ "space", SDL_SCANCODE_SPACE }, { "backspace", SDL_SCANCODE_BACKSPACE },
		{ "tab", SDL_SCANCODE_TAB }, { "up", SDL_SCANCODE_UP }, { "down", SDL_SCANCODE_DOWN },
		{ "left", SDL_SCANCODE_LEFT }, { "right", SDL_SCANCODE_RIGHT },
		{ "lctrl", SDL_SCANCODE_LCTRL }, { "lshift", SDL_SCANCODE_LSHIFT },
		{ "lalt", SDL_SCANCODE_LALT }, { "apostrophe", SDL_SCANCODE_APOSTROPHE },
		{ "slash", SDL_SCANCODE_SLASH },
	};

	if (len == 1 && *name >= 'a' && *name <= 'z')
		return SDL_SCANCODE_A + *name - 'a';
	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
		if (strlen(keys[i].name) == len && !memcmp(keys[i].name, name, len))
			return keys[i].code;
	fprintf(stderr, "host: unknown key %.*s\n", (int)len, name);
	exit(2);
}

/* Calls down for each name of the variable that is held at this frame. */
static void scripted(const char *variable, void (*down)(const char *name, size_t len))
{
	const char *p = getenv(variable);

	while (p && *p)
	{
		char *end;
		unsigned from = strtoul(p, &end, 10), to = from + 3;

		if (*end == '-')
			to = strtoul(end + 1, &end, 10);
		if (*end != ':')
			break;
		p = end + 1;
		size_t len = strcspn(p, " ");
		if (s_frame >= from && s_frame <= to)
			down(p, len);
		p += len + strspn(p + len, " ");
	}
}

static void key_down(const char *name, size_t len) { s_keys[scancode(name, len)] = 1; }

const unsigned char *host_keys(void)
{
	memset(s_keys, 0, sizeof(s_keys));
	scripted("HOST_KEYS", key_down);
	return s_keys;
}

static struct host_pad s_pad;

/* SDL's names; an axis is pushed to its end, or to lx=<value> */
static void pad_down(const char *name, size_t len)
{
	static const char *const buttons[] = { "a", "b", "x", "y", "back", "guide", "start", "ls", "rs", "lb", "rb",
		"up", "down", "left", "right" };
	static const char *const axes[] = { "lx", "ly", "rx", "ry", "lt", "rt" };

	for (int i = 0; i < 15; i++)
		if (strlen(buttons[i]) == len && !memcmp(buttons[i], name, len))
		{
			s_pad.buttons[i] = 1;
			return;
		}
	for (int i = 0; i < 6; i++)
		if (len >= 2 && !memcmp(axes[i], name, 2))
		{
			s_pad.axes[i] = len > 3 && name[2] == '=' ? atoi(name + 3) : 32767;
			return;
		}
	fprintf(stderr, "host: unknown button %.*s\n", (int)len, name);
	exit(2);
}

const struct host_pad *host_pad(void)
{
	if (!getenv("HOST_PAD"))
		return NULL;
	memset(&s_pad, 0, sizeof(s_pad));
	{
		int steer, rt, lt;

		if (host_route(&steer, &rt, &lt))
		{
			s_pad.axes[0] = steer; s_pad.axes[4] = lt; s_pad.axes[5] = rt;
		}
	}
	scripted("HOST_PAD", pad_down);
	return &s_pad;
}

/* The swaps to save are HOST_SHOT's: the next one from this frame on, or 0. */
static unsigned next_shot(unsigned frame)
{
	const char *p = getenv("HOST_SHOT");
	unsigned next = 0;

	while (p && *p)
	{
		char *end;
		unsigned n = strtoul(p, &end, 10);

		if (end == p)
			break;
		if (n >= frame && (!next || n < next))
			next = n;
		p = end;
	}
	return next;
}

int host_shot_wanted(unsigned frame) { return next_shot(frame) == frame; }

/* Drawing in software is slow: with HOST_SHOT, only the frames just before those saved are drawn. */
int host_plain(void)
{
	static int plain = -1;

	if (plain < 0)
		plain = getenv("HOST_PLAIN") != NULL;
	return plain;
}

int host_skips_drawing(void)
{
	static int all = -1;
	unsigned next = next_shot(s_frame + 1);

	if (all < 0)
		all = getenv("HOST_DRAW_ALL") != NULL;
	return !all && (!next || next > s_frame + 12);
}

static FILE *open_shot(unsigned frame, int width, int height)
{
	const char *base = getenv("HOST_SHOT_NAME");
	char name[512];
	FILE *f;

	snprintf(name, sizeof(name), base ? "%s_%05u.ppm" : "%sshot%u.ppm", base ? base : "", frame);
	f = fopen(name, "wb");
	if (f)
		fprintf(f, "P6\n%d %d\n255\n", width, height);
	return f;
}

void host_shot(unsigned frame, const unsigned char *rgb, int width, int height)
{
	FILE *f = open_shot(frame, width, height);

	if (!f)
		return;
	fwrite(rgb, 3, width * height, f);
	fclose(f);
}

static void shot(const unsigned char *lfb, int width, int height, int depth)
{
	FILE *f = open_shot(s_frame, width, height);

	if (!f)
		return;
	for (int i = 0; i < width * height; i++)
	{
		unsigned char rgb[3];

		if (depth == 32)	/* native 0x00RRGGBB words */
		{
			Uint32 v = ((const Uint32 *)lfb)[i];
			rgb[0] = v >> 16, rgb[1] = v >> 8, rgb[2] = v;
		}
		else
		{
			Uint16 v = ((const Uint16 *)lfb)[i];
			rgb[0] = v >> 8 & 0xF8, rgb[1] = v >> 3 & 0xFC, rgb[2] = v << 3;
		}
		fwrite(rgb, 1, 3, f);
	}
	fclose(f);
}

void SetGraphicsLevel(int level, int keepDensity);
extern int gDoFrontend, gGameLoading, gDoLightFlare, gTrafficDensity, max_pedestrians;
extern float far_clip;

extern int gDoDetailedShadows, gDoSmoke, gDoDebris, gDoLensFlare, gDoRearViewMirror, gDoShinyCars, gDoTyreTracks, gRealTimeLights,
	gUltraLamps, gFogAllowed, DrawSubmergedObjects;
extern float mirror_far_clip;

/* HOST_OPTIONS="mirror=0 view=30000": on top of the level */
static void set_options(const char *p)
{
	static const struct { const char *name; int *value; float *distance; } options[] = {
		{ "view", 0, &far_clip }, { "mirrorview", 0, &mirror_far_clip }, { "mirror", &gDoRearViewMirror },
		{ "traffic", &gTrafficDensity }, { "pedestrians", &max_pedestrians }, { "shadows", &gDoDetailedShadows },
		{ "smoke", &gDoSmoke }, { "debris", &gDoDebris }, { "sun", &gDoLensFlare }, { "shiny", &gDoShinyCars },
		{ "tracks", &gDoTyreTracks }, { "lamps", &gRealTimeLights }, { "ultra", &gUltraLamps }, { "fog", &gFogAllowed },
		{ "water", &DrawSubmergedObjects } };
	char name[32];
	int value, used;

	while (p && sscanf(p, " %31[a-z]=%d%n", name, &value, &used) == 2)
	{
		unsigned i = 0;

		while (i < sizeof(options) / sizeof(options[0]) && strcmp(options[i].name, name))
			i++;
		if (i == sizeof(options) / sizeof(options[0]))
		{
			fprintf(stderr, "host: unknown option %s\n", name);
			exit(2);
		}
		if (options[i].distance)
			*options[i].distance = value;
		else
			*options[i].value = value;
		p += used;
	}
}

/* HOST_DETAIL, HOST_DENSITY, HOST_OPTIONS */
static void set_detail(int keep_density)
{
	const char *detail = getenv("HOST_DETAIL"), *density = getenv("HOST_DENSITY");

	if (detail)
	{
		const int flares = gDoLightFlare;	/* the time of day has set it by now */

		SetGraphicsLevel(atoi(detail), keep_density);
		if (s_frame > 3)
			gDoLightFlare = flares;
	}
	if (density)
		sscanf(density, "%d %d", &gTrafficDensity, &max_pedestrians);
	set_options(getenv("HOST_OPTIONS"));
}

/* A game started by /mission sets options of its own just before this call (GameInit): without the
 * level's put back, HOST_DETAIL drew every level to 27000. From the title screen, the saved options
 * have been read again; a replay's own density stays. */
void __real_ResetViewport(int x, int y, char clear);
void __wrap_ResetViewport(int x, int y, char clear)
{
	if (s_frame > 3 && gDoFrontend)
		set_detail(1);
	else if (s_frame > 3 && far_clip == 27000.0f)
		set_detail(0);
	__real_ResetViewport(x, y, clear);
}

/* The game's lists without a check of their size (map.c, polydraw.c), after each view, the mirror's too */
extern int water_count, shadow_count, alpha_count, trans_count, neon_count, NumShinyPolys;
static int s_lists[6];
void __real_DrawCarShine(void);
void __wrap_DrawCarShine(void)
{
	const int now[6] = { water_count, shadow_count, alpha_count, trans_count, neon_count, NumShinyPolys };

	for (int i = 0; i < 6; i++)
		if (now[i] > s_lists[i])
			s_lists[i] = now[i];
	__real_DrawCarShine();
}

/* HOST_WATCH: the options when they change, and every 250 frames what there is to draw */
static void watch(void)
{
	static int on = -1;
	char text[512];

	if (on < 0)
		on = getenv("HOST_WATCH") != NULL;
	if (!on)
		return;
	if (watch_frame())
	{
		watch_settings(text, sizeof(text));
		printf("[options] frame %u: %s\n", s_frame, text);
	}
	if (s_frame % 250 == 0)
	{
		watch_counts(text, sizeof(text));
		printf("[scene] frame %u: %s; at most so far: water %d shadows %d alpha %d see-through %d of 1024, neon %d of 512, "
			"shines %d of 2048\n", s_frame, text, s_lists[0], s_lists[1], s_lists[2], s_lists[3], s_lists[4], s_lists[5]);
	}
}

void host_frame(const void *lfb, int width, int height, int depth)
{
	s_frame++;
	host_advance(20);
	if (s_frame <= 3)	/* before the level is loaded; the options come from OpenDevice's time */
		set_detail(0);
	watch();

	if (lfb && host_shot_wanted(s_frame))
		shot(lfb, width, height, depth);

	const char *max = getenv("HOST_FRAMES"), *roofs = getenv("HOST_ROOFS");
	int last = max && s_frame >= (unsigned)atoi(max);

	if (roofs && s_frame == (unsigned)atoi(roofs))
	{
		host_roofs();
		last = 1;
	}
	if (getenv("HOST_ROADS") && s_frame == (unsigned)atoi(getenv("HOST_ROADS")))
	{
		host_roads();
		last = 1;
	}
	if (last || (getenv("HOST_VERBOSE") && s_frame % 100 == 0))
		host_report(s_frame);
	if (last)
	{
		trace_close();
		host_sound_close();
		_exit(0);
	}
}

static void crash(int sig)
{
	void *stack[32];
	int n = backtrace(stack, 32);

	trace_close();
	host_sound_close();

	fprintf(stderr, "host: signal %d at frame %u\nbacktrace:", sig, s_frame);
	for (int i = 0; i < n; i++)
		fprintf(stderr, " %p", stack[i]);
	fprintf(stderr, "\n");
	_exit(3);
}

__attribute__((constructor)) static void init(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	signal(SIGSEGV, crash);
	signal(SIGBUS, crash);
	signal(SIGILL, crash);
	signal(SIGFPE, crash);
	signal(SIGABRT, crash);
}

/* The game installs handlers that would hide the backtrace (shell.c InterruptBegin). */
void (*__wrap_signal(int sig, void (*handler)(int)))(int) { return SIG_DFL; }
