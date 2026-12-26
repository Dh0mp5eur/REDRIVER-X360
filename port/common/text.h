#ifndef TEXT_H
#define TEXT_H

#include <stdio.h>

FILE *open_as_text(FILE *f);

/* A reading mode without "b" (nor "+") */
#define IS_TEXT_MODE(mode)	((mode)[0] == 'r' && !strpbrk(mode, "b+"))

#endif
