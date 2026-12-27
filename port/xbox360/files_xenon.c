/* The game's files on the console. xSDK takes Windows' separators and any case by itself (its
 * src/path.c); what remains is Windows' text mode. Linked in with -Wl,--wrap=fopen. */
#include <stdio.h>
#include <string.h>
#include "language.h"
#include "text.h"

FILE *__real_fopen(const char *name, const char *mode);

FILE *__wrap_fopen(const char *name, const char *mode)
{
	FILE *f = open_in_language(__real_fopen, name, mode);

	if (!f)
		return NULL;
	/* the levels are read in small pieces, and the C library would ask the drive for 1 KB each time */
	setvbuf(f, NULL, _IOFBF, 32 * 1024);
	return IS_TEXT_MODE(mode) ? open_as_text(f) : f;
}
