/* The game's file names are Windows ones ("DATA\\Frontend.tsd", any case). Here the separators are
 * turned and each part is looked up without regard to case. Linked in with -Wl,--wrap. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "language.h"
#include "text.h"

FILE *__real_fopen(const char *name, const char *mode);
int __real_remove(const char *name);
int __real_rename(const char *from, const char *to);
int __real_mkdir(const char *name, mode_t mode);

/* A part that does not exist is left as written (new files). */
static const char *resolve(const char *name, char *out, size_t size)
{
	size_t len = 0;

	snprintf(out, size, "%s", name);
	for (char *p = out; *p; p++)
		if (*p == '\\')
			*p = '/';

	while (out[len])
	{
		size_t start = len + (out[len] == '/');
		size_t end = start + strcspn(out + start, "/");
		char last = out[end];
		struct stat st;

		out[end] = 0;
		if (end > start && stat(out, &st) != 0)
		{
			char dir[1024];

			snprintf(dir, sizeof(dir), "%.*s", (int)start, out);
			DIR *d = opendir(start ? dir : ".");
			if (d)
			{
				struct dirent *e;

				while ((e = readdir(d)) != NULL)
					if (!strcasecmp(e->d_name, out + start))
					{
						memcpy(out + start, e->d_name, end - start);
						break;
					}
				closedir(d);
			}
		}
		out[end] = last;
		len = end;
	}
	return out;
}

static FILE *open_resolved(const char *name, const char *mode)
{
	char path[1024];

	return __real_fopen(resolve(name, path, sizeof(path)), mode);
}

FILE *__wrap_fopen(const char *name, const char *mode)
{
	FILE *f = open_in_language(open_resolved, name, mode);

	if (!f && *mode == 'r' && getenv("HOST_VERBOSE"))
		printf("host: missing %s\n", name);
	return f && IS_TEXT_MODE(mode) ? open_as_text(f) : f;
}

int __wrap_remove(const char *name)
{
	char path[1024];

	return __real_remove(resolve(name, path, sizeof(path)));
}

int __wrap_rename(const char *from, const char *to)
{
	char a[1024], b[1024];

	return __real_rename(resolve(from, a, sizeof(a)), resolve(to, b, sizeof(b)));
}

int __wrap_mkdir(const char *name, mode_t mode)
{
	char path[1024];

	return __real_mkdir(resolve(name, path, sizeof(path)), mode);
}

/* What the PowerPC compiler calls instead (64 bit file offsets by default). */
FILE *__wrap_fopen64(const char *name, const char *mode)
{
	return __wrap_fopen(name, mode);
}
