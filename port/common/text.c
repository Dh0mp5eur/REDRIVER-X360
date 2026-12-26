/* Windows text files, for the systems whose C library makes no difference between "r" and "rb":
 * the game's scripts have CR LF line ends and its parsers expect LF only, as Windows gives them. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "text.h"

/* Closes f, opened in binary, and returns its text in memory: without the CRs before LFs, up to
 * a Ctrl-Z. The file itself when there is not enough memory. */
FILE *open_as_text(FILE *f)
{
	FILE *mem = NULL;
	char *data;
	long size, i, n = 0;

	fseek(f, 0, SEEK_END);
	size = ftell(f);
	rewind(f);
	if (size <= 0 || !(data = malloc(size)))
		return f;
	size = (long)fread(data, 1, size, f);
	for (i = 0; i < size && data[i] != 0x1A; i++)
		if (data[i] != '\r' || i + 1 == size || data[i + 1] != '\n')
			data[n++] = data[i];
	if (n && (mem = fmemopen(NULL, n + 1, "w+")))
	{
		fwrite(data, 1, n, mem);
		rewind(mem);
	}
	free(data);
	if (!mem)
	{
		rewind(f);
		return f;
	}
	fclose(f);
	return mem;
}
