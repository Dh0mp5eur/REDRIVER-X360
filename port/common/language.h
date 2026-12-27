#ifndef LANGUAGE_H
#define LANGUAGE_H

#include <stdio.h>

typedef FILE *(*OPEN_FILE)(const char *name, const char *mode);
FILE *open_in_language(OPEN_FILE open, const char *name, const char *mode);

#endif
