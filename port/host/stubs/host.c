/* The host's clock, keys, screenshots and crash report (host.h). */
#include <execinfo.h>
#include <signal.h>
#include <unistd.h>
#include <SDL.h>
#include "host.h"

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

const unsigned char *host_keys(void)
{
	const char *p = getenv("HOST_KEYS");

	memset(s_keys, 0, sizeof(s_keys));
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
			s_keys[scancode(p, len)] = 1;
		p += len + strspn(p + len, " ");
	}
	return s_keys;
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

void host_frame(const void *lfb, int width, int height, int depth)
{
	/* before the level is loaded; the options come from OpenDevice's time */
	const char *detail = getenv("HOST_DETAIL");

	s_frame++;
	host_advance(20);
	if (detail && s_frame <= 3)
		SetGraphicsLevel(atoi(detail), 0);

	if (lfb && host_shot_wanted(s_frame))
		shot(lfb, width, height, depth);

	const char *max = getenv("HOST_FRAMES");
	int last = max && s_frame >= (unsigned)atoi(max);
	if (last || (getenv("HOST_VERBOSE") && s_frame % 100 == 0))
		host_report(s_frame);
	if (last)
	{
		trace_close();
		_exit(0);
	}
}

static void crash(int sig)
{
	void *stack[32];
	int n = backtrace(stack, 32);

	trace_close();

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
