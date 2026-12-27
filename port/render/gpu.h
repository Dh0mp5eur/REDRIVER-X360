/* What the Glide device (glide_vk.c) asks of the graphics chip: two frames that swap places, one
 * depth buffer, 256x256 ARGB1555 textures and batches of triangles.
 *
 * gpu_vk.c does it on Vulkan 1.0, for the console and for a PC. On a big-endian PC build
 * port/host/vk/pipe.c sends the same calls to an x86 program that draws them.
 * All data is in the host's own order: 16 bit texels, 32 bit pixels (0x00RRGGBB) and floats. */
#ifndef GPU_H
#define GPU_H

enum
{
	GPU_SCREEN_W = 1280, GPU_SCREEN_H = 720,	/* the picture shown; frames are scaled to fit */
	GPU_TEXTURE_SIZE = 256,
	GPU_LEVELS = 5,					/* 256 to 16 */
	GPU_LEVEL_TEXELS = 65536 + 16384 + 4096 + 1024 + 256,
	GPU_MAX_TEXTURES = 2048,
	GPU_MAX_LAMPS = 20,
	GPU_MAX_BATCH = 4500,			/* vertices */
	GPU_COUNT_SIZE = 64				/* the largest area whose pixels are counted, on a side */
};

typedef struct GpuVertex
{
	float x, y, z, rhw;				/* pixels, Direct3D's z, 1 / w */
	unsigned char rgba[4];
	float u, v;
	float lx, ly, lz, lit;			/* the point in camera space; 1 if the lamps light it, else 0 */
} GpuVertex;

/* What the texture stage gives */
enum { GPU_DIFFUSE, GPU_TEXTURED, GPU_DIFFUSE_SQUARED };

enum
{
	GPU_BLEND_OFF,
	GPU_BLEND_ADD,					/* one, one */
	GPU_BLEND_LIGHT,				/* destination colour, one */
	GPU_BLEND_DARKEN,				/* zero, one minus source colour */
	GPU_BLEND_SCREEN,				/* one, one minus source colour */
	GPU_BLEND_ALPHA,				/* source alpha, one minus source alpha */
	GPU_BLENDS
};

enum { GPU_CULL_NONE, GPU_CULL_BACK, GPU_CULL_FRONT };	/* front: counter-clockwise if y went up */

#define GPU_ALPHA_REF_OFF	256.0f	/* passes any alpha */

/* Every member is 4 bytes: pipe.c swaps them as words. */
typedef struct GpuState
{
	int texture;					/* 0: none, opaque black */
	int smooth;						/* 1 filtered when smaller, 2 when larger */
	int mode, blend, cull, lines;
	int depth_test, depth_write, depth_func;	/* depth_func: GR_CMP_NEVER to GR_CMP_ALWAYS */
	int count;						/* no colour: the pixels that pass are counted (gpu_counted) */
	int lit;						/* a vertex has lit set */
	int flipped;					/* y goes up */
	int clip[4];					/* x, y, width, height */
	float alpha_ref;				/* draws the alphas below it, 0 to 255 */
	float fog_colour[3], fog_scale;	/* 0: no fog. Else what w is multiplied by for the table */
	float fade_scale, fade_start, fade_range;	/* goes out from start on, by scale * w; range 0: no fade */
} GpuState;

/* Frames 0 and 1. 0 if it fails. */
int gpu_open(int width, int height);
void gpu_close(void);				/* the frames go; textures are the caller's */

/* 1 to GPU_MAX_TEXTURES - 1. What was drawn with a texture before stays as it was. */
int gpu_create_texture(void);
void gpu_destroy_texture(int texture);
void gpu_load_texture(int texture, const unsigned short *texels);
/* With its smaller levels, one after the other, GPU_LEVEL_TEXELS in all: 1555, or wide: 0xAARRGGBB words */
void gpu_load_levels(int texture, int wide, const void *texels);

void gpu_set_fog(const float table[64]);
/* position: x, y, z in camera space and 1 / range^2; colour: 0 to 1, the fourth unused */
void gpu_set_lamps(int count, const float position[][4], const float colour[][4]);

void gpu_draw(int frame, const GpuState *state, const GpuVertex *vertices, int count);
enum { GPU_CLEAR_COLOUR = 1, GPU_CLEAR_DEPTH = 2 };
void gpu_clear(int frame, int what, unsigned colour, float depth, const int clip[4]);

/* Whole frames, row after row. Reading waits for the chip. */
void gpu_read_frame(int frame, unsigned *pixels);
void gpu_write_frame(int frame, const unsigned *pixels);

/* A picture of B, G, R, x bytes over x, y, w, h of a frame, filtered */
void gpu_draw_picture(int frame, const unsigned char *bgrx, int width, int height, int x, int y, int w, int h);

/* The pixels drawn with count set, in a frame shown about three frames ago: nothing waits. */
int gpu_counted(void);

void gpu_present(int frame);

/* For screenshots on a PC: what gpu_present last showed, 1280x720 R, G, B bytes */
void gpu_read_screen(unsigned char *rgb);

#endif
