/* The host's sound output: the mixer (port/audio) follows the virtual clock, in blocks as on the
 * console. HOST_WAV=file writes what it plays, 48 kHz stereo. */
#include <stdio.h>
#include <stdlib.h>
#include "al_mix.h"
#include "host.h"

static FILE *s_wav;
static unsigned long long s_frames;

static void put(unsigned v, int bytes)
{
	while (bytes--)
	{
		fputc(v & 255, s_wav);
		v >>= 8;
	}
}

static void header(unsigned frames)
{
	fputs("RIFF", s_wav), put(36 + 4 * frames, 4), fputs("WAVEfmt ", s_wav), put(16, 4), put(1, 2), put(2, 2);
	put(ALMIX_RATE, 4), put(4 * ALMIX_RATE, 4), put(4, 2), put(16, 2), fputs("data", s_wav), put(4 * frames, 4);
}

void host_sound_advance(void)
{
	static int asked;

	if (!asked)
	{
		const char *name = getenv("HOST_WAV");

		asked = 1;
		if (name && (s_wav = fopen(name, "wb")) != NULL)
			header(0);
	}
	while (s_frames + ALMIX_BLOCK <= host_ms() * (ALMIX_RATE / 1000ull))
	{
		short out[2 * ALMIX_BLOCK];

		AlMix_Render(out, ALMIX_BLOCK);
		s_frames += ALMIX_BLOCK;
		if (s_wav)
			for (int i = 0; i < 2 * ALMIX_BLOCK; i++)
				put((unsigned short)out[i], 2);
	}
}

void host_sound_close(void)
{
	if (!s_wav)
		return;
	rewind(s_wav);
	header((unsigned)s_frames);
	fclose(s_wav);
	s_wav = NULL;
}
