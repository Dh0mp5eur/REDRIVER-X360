/* The smaller copies (mip levels) of a texture page, made once when a city loads. */
#ifndef MIPS_H
#define MIPS_H

#include "gpu.h"

typedef struct MipRect { int x, y, w, h; } MipRect;	/* a texture in the page, in texels */

/* levels: GPU_LEVEL_TEXELS texels, level after level. wide 0: 1555, wide 1: 0xAARRGGBB. The alpha is
 * the game's: 0 is drawn, 1 is not. */
typedef struct MipLevels
{
	int wide;
	union { unsigned short narrow[GPU_LEVEL_TEXELS]; unsigned words[GPU_LEVEL_TEXELS]; } texels;
} MipLevels;

/* page: 256x256 texels of 1555. The same rects follow each other for a page's palettes: changed tells new ones. */
void mips_set_rects(const MipRect *rects, int count);
const MipLevels *mips_make(const unsigned short *page);

#endif
