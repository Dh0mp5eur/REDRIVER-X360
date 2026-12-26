/* Forced into every file of the game (-include): the Microsoft names it uses, for gcc. */
#ifndef PORT_COMPAT_H
#define PORT_COMPAT_H

#include <assert.h>
#include <ctype.h>
#include <fenv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define __cdecl
#define __stdcall
#define __declspec(x)

#define _strcmpi strcasecmp
#define _stricmp strcasecmp
#define _strnicmp strncasecmp

static inline char *_strupr(char *s)
{
	for (char *p = s; *p; p++)
		*p = toupper((unsigned char)*p);
	return s;
}

static inline int _mkdir(const char *path) { return mkdir(path, 0777); }

/* windows.h macros (C files only: C++ has its own) */
#ifndef __cplusplus
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif

/* Only the rounding mode: the scanf calls of camera.c and compiler.c switch to "nearest". */
#define _MCW_RC 3
#define _RC_NEAR 0
static inline int _controlfp_s(unsigned *current, unsigned mode, unsigned mask)
{
	static const int modes[] = { FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO };
	unsigned now = 0;

	while (now < 3 && modes[now] != fegetround())
		now++;
	if (mask & _MCW_RC)
		fesetround(modes[now = mode & _MCW_RC]);
	if (current)
		*current = now;
	return 0;
}

#endif
