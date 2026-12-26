/* SDL_LoadWAV, for the answerphone's messages (FMV/mpeg.c): PCM of 8 or 16 bits. SDL_RWFromFile
 * gives the C library's FILE. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>

SDL_RWops *SDL_RWFromFile(const char *file, const char *mode) { return (SDL_RWops *)fopen(file, mode); }

static unsigned le(const unsigned char *p, int bytes)
{
	unsigned v = 0;

	while (bytes--)
		v = v << 8 | p[bytes];
	return v;
}

/* The samples of 16 bits are given in the machine's order, under the name AUDIO_S16LSB: the game
 * hands them to OpenAL as they are. */
SDL_AudioSpec *SDL_LoadWAV_RW(SDL_RWops *src, int freesrc, SDL_AudioSpec *spec, Uint8 **buffer, Uint32 *length)
{
	FILE *f = (FILE *)src;
	unsigned char head[12], chunk[8], format[16];
	int described = 0, found = 0;

	if (!f)
		return NULL;
	memset(spec, 0, sizeof(*spec));
	*buffer = NULL;
	if (fread(head, 12, 1, f) == 1 && !memcmp(head, "RIFF", 4) && !memcmp(head + 8, "WAVE", 4))
		while (!found && fread(chunk, 8, 1, f) == 1)
		{
			unsigned size = le(chunk + 4, 4), pad = size & 1;

			if (!memcmp(chunk, "fmt ", 4) && size >= 16 && fread(format, 16, 1, f) == 1)
			{
				const unsigned bits = le(format + 14, 2);

				spec->freq = le(format + 4, 4);
				spec->channels = (Uint8)le(format + 2, 2);
				spec->format = bits == 8 ? AUDIO_U8 : AUDIO_S16LSB;
				described = le(format, 2) == 1 && (bits == 8 || bits == 16) && spec->channels && spec->freq > 0;
				size -= 16;
			}
			else if (!memcmp(chunk, "data", 4) && described && size < 64 << 20)
			{
				*buffer = malloc(size ? size : 1);
				if (!*buffer)
					break;
				*length = (Uint32)fread(*buffer, 1, size, f);
				if (spec->format == AUDIO_S16LSB)
					for (Uint32 i = 0; i + 1 < *length; i += 2)
					{
						const Sint16 sample = (Sint16)le(*buffer + i, 2);

						memcpy(*buffer + i, &sample, 2);
					}
				found = 1;
				break;
			}
			if (fseek(f, size + pad, SEEK_CUR))
				break;
		}
	if (freesrc)
		fclose(f);
	return found ? spec : NULL;
}

void SDL_FreeWAV(Uint8 *buffer) { free(buffer); }
