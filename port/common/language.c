/* A second language beside the installed one, after the Driver 2 port: the folder FRE (GER, SPA, ITA)
 * holds only the files that differ, laid out as the others, and FILES.TXT, their names, one a line
 * (port/tools/language_pack.py). It is used when it is the player's language (gPlayerLanguage), and
 * nothing is ever written there. The list spares a failed opening, which the console logs, for each of
 * the other files. */
#include <stdlib.h>
#include <string.h>
#include "language.h"

extern int gPlayerLanguage;			/* pres.c */
extern char *GameLanguageNames[];

/* As in the list: lower case, Windows' separators */
static int same_name(const char *listed, const char *name)
{
	for (; *listed && *name; listed++, name++)
	{
		char c = *name == '/' ? '\\' : *name >= 'A' && *name <= 'Z' ? *name + 'a' - 'A' : *name;

		if (c != *listed)
			return 0;
	}
	return *listed == *name;
}

static char *read_list(OPEN_FILE open, const char *folder)
{
	char path[32], *list = NULL;
	FILE *f;
	long size;

	snprintf(path, sizeof(path), "%s\\FILES.TXT", folder);
	if (!(f = open(path, "rb")))
		return NULL;
	fseek(f, 0, SEEK_END);
	size = ftell(f);
	rewind(f);
	/* each name ends with a 0, the list with an empty name */
	if (size > 0 && (list = calloc(size + 2, 1)))
	{
		size = (long)fread(list, 1, size, f);
		for (long i = 0; i < size; i++)
			if (list[i] == '\n')
				list[i] = 0;
	}
	fclose(f);
	return list;
}

FILE *open_in_language(OPEN_FILE open, const char *name, const char *mode)
{
	static int checked = -1;
	static char *list;

	if (gPlayerLanguage >= 0 && mode[0] == 'r' && !strchr(mode, '+'))
	{
		const char *folder = GameLanguageNames[gPlayerLanguage];

		if (checked != gPlayerLanguage)
		{
			checked = gPlayerLanguage;
			free(list);
			list = read_list(open, folder);
		}
		for (const char *p = list; p && *p; p += strlen(p) + 1)
			if (same_name(p, name))
			{
				char path[300];
				FILE *f;

				snprintf(path, sizeof(path), "%s\\%s", folder, name);
				if ((f = open(path, mode)))
					return f;
				break;
			}
	}
	return open(name, mode);
}
