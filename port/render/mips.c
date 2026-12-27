/* The mip levels of a texture page. A page holds up to 200 textures side by side: a texel of a smaller
 * level is made from the texels of one of them only, or far leaves would take the colour of their
 * neighbours in the page.
 *
 * Pages with cut out textures (palm trees, hedges, wheels) become 32 bit: the share of a texel that is
 * there needs more than the one bit of 1555. The alpha test then cuts at half, which eats thin leaves
 * and trunks level after level: each texture's alpha is scaled so that as much of it is drawn as in the
 * full size one. Integers only: the same bytes on every machine. */
#include <string.h>
#include "mips.h"

enum { SIZE = GPU_TEXTURE_SIZE, MAX_RECTS = 1024, CUT = 126 };	/* CUT: the alpha test draws from this on (0x82) */

typedef struct { unsigned char r, g, b, there; } Texel;	/* there: 255 is drawn, 0 is not */

static unsigned short s_owner[GPU_LEVEL_TEXELS];		/* the texture each texel belongs to, 0 none */
static int s_count;
static Texel s_texels[GPU_LEVEL_TEXELS];
static MipLevels s_levels;

void mips_set_rects(const MipRect *rects, int count)
{
	unsigned short *from = s_owner, *to;

	memset(s_owner, 0, SIZE * SIZE * sizeof(s_owner[0]));
	s_count = count < MAX_RECTS - 1 ? count : MAX_RECTS - 1;
	for (int i = 0; i < s_count; i++)
		for (int y = rects[i].y; y < rects[i].y + rects[i].h && y < SIZE; y++)
			for (int x = rects[i].x; x < rects[i].x + rects[i].w && x < SIZE; x++)
				s_owner[y * SIZE + x] = i + 1;
	/* a smaller level's texel goes to the texture most of its four belong to */
	for (int size = SIZE; size > SIZE >> (GPU_LEVELS - 1); size >>= 1, from = to)
	{
		to = from + size * size;
		for (int y = 0; y < size; y += 2)
			for (int x = 0; x < size; x += 2)
			{
				const unsigned short o[4] = { from[y * size + x], from[y * size + x + 1], from[(y + 1) * size + x], from[(y + 1) * size + x + 1] };
				int best = 0, most = 0;

				for (int i = 0; i < 4 && most < 3; i++)
				{
					const int same = (o[i] == o[0]) + (o[i] == o[1]) + (o[i] == o[2]) + (o[i] == o[3]);

					if (same > most)
					{
						most = same; best = i;
					}
				}
				to[y / 2 * (size / 2) + x / 2] = o[best];
			}
	}
}

/* A level from the one before. cut: some texels are not there, and don't give their colour. */
static void halve(const Texel *from, const unsigned short *owner, int size, Texel *to, const unsigned short *to_owner, int cut)
{
	for (int y = 0; y < size; y += 2)
		for (int x = 0; x < size; x += 2, to++, to_owner++)
		{
			const int at[4] = { y * size + x, y * size + x + 1, (y + 1) * size + x, (y + 1) * size + x + 1 };
			unsigned r = 0, g = 0, b = 0, there = 0, count = 0;

			for (int i = 0; i < 4; i++)
			{
				const Texel *t = &from[at[i]];

				if (owner[at[i]] != *to_owner)
					continue;
				count++;
				if (cut)
				{
					r += t->r * t->there; g += t->g * t->there; b += t->b * t->there; there += t->there;
				}
				else
				{
					r += t->r; g += t->g; b += t->b;
				}
			}
			const unsigned by = cut ? there : count;	/* count is never 0 */

			to->r = by ? (r + by / 2) / by : 0; to->g = by ? (g + by / 2) / by : 0; to->b = by ? (b + by / 2) / by : 0;
			to->there = cut ? (there + count / 2) / count : 255;
		}
}

/* As much of each texture drawn at this level as at full size */
static void keep_cover(const Texel *full, Texel *t, const unsigned short *owner, int size)
{
	static unsigned drawn[MAX_RECTS], all[MAX_RECTS], here[MAX_RECTS], histogram[MAX_RECTS][256];
	static unsigned char cut_at[MAX_RECTS];

	memset(drawn, 0, sizeof(drawn)); memset(all, 0, sizeof(all)); memset(here, 0, sizeof(here));
	memset(histogram, 0, (s_count + 1) * sizeof(histogram[0]));
	for (int i = 0; i < SIZE * SIZE; i++)
	{
		all[s_owner[i]]++; drawn[s_owner[i]] += full[i].there >= CUT;
	}
	for (int i = 0; i < size * size; i++)
	{
		here[owner[i]]++; histogram[owner[i]][t[i].there]++;
	}
	for (int i = 0; i <= s_count; i++)
	{
		unsigned wanted, sum = 0;
		int cut = 255;

		cut_at[i] = CUT;
		if (!here[i] || !all[i])
			continue;
		wanted = (unsigned)(((unsigned long long)drawn[i] * here[i] + all[i] / 2) / all[i]);
		while (cut > 0 && (sum += histogram[i][cut]) < wanted)
			cut--;
		cut_at[i] = cut < 8 ? 8 : cut;
	}
	for (int i = 0; i < size * size; i++)
	{
		const unsigned there = t[i].there * CUT / cut_at[owner[i]];

		t[i].there = there > 255 ? 255 : there;
	}
}

const MipLevels *mips_make(const unsigned short *page)
{
	Texel *level[GPU_LEVELS];
	const unsigned short *owner[GPU_LEVELS];
	int cut = 0;

	for (int i = 0; i < SIZE * SIZE; i++)
	{
		const unsigned c = page[i], r = c >> 10 & 31, g = c >> 5 & 31, b = c & 31;

		s_texels[i].r = r << 3 | r >> 2; s_texels[i].g = g << 3 | g >> 2; s_texels[i].b = b << 3 | b >> 2;
		s_texels[i].there = c >> 15 ? 0 : 255;
		cut |= c >> 15;
	}
	level[0] = s_texels; owner[0] = s_owner;
	for (int l = 1, size = SIZE; l < GPU_LEVELS; l++, size >>= 1)
	{
		level[l] = level[l - 1] + size * size; owner[l] = owner[l - 1] + size * size;
		halve(level[l - 1], owner[l - 1], size, level[l], owner[l], cut);
	}
	s_levels.wide = cut;
	if (!cut)
	{
		memcpy(s_levels.texels.narrow, page, SIZE * SIZE * 2);
		for (int i = SIZE * SIZE; i < GPU_LEVEL_TEXELS; i++)
			s_levels.texels.narrow[i] = (s_texels[i].r * 31 + 127) / 255 << 10 | (s_texels[i].g * 31 + 127) / 255 << 5 | (s_texels[i].b * 31 + 127) / 255;
		return &s_levels;
	}
	/* What isn't there takes the colour around it, or the filter would draw dark edges. */
	for (int l = GPU_LEVELS - 2; l >= 0; l--)
	{
		const int size = SIZE >> l;

		for (int i = 0; i < size * size; i++)
		{
			const int above = i / size / 2 * (size / 2) + i % size / 2;

			if (!level[l][i].there && owner[l][i] == owner[l + 1][above])
			{
				const Texel *t = &level[l + 1][above];

				level[l][i].r = t->r; level[l][i].g = t->g; level[l][i].b = t->b;
			}
		}
	}
	for (int l = 1; l < GPU_LEVELS; l++)
		keep_cover(s_texels, level[l], owner[l], SIZE >> l);
	for (int i = 0; i < GPU_LEVEL_TEXELS; i++)
		s_levels.texels.words[i] = (unsigned)(255 - s_texels[i].there) << 24 | s_texels[i].r << 16 | s_texels[i].g << 8 | s_texels[i].b;
	return &s_levels;
}
