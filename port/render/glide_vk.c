/*
 * port/render/glide_vk.c - Glide on Vulkan 1.0, the device of grSetDevice for the Xbox 360 and for
 * screenshots on a PC. It replaces D3DGlide/glide_gl.c, whose logic it keeps function by function:
 * read its comments first. The chip is behind gpu.h.
 *
 * What differs from the OpenGL device:
 * - states are gathered in gl_state and go with each batch (DrawVertices);
 * - each frame has a copy in memory (gl_lfb). It is only read back when something was drawn since the
 *   last time, and only sent when the chip needs the frame: the menus lock it several times a frame,
 *   and reading a frame back is slow on the console;
 * - pixels of the LFB and 16 bit textures are words in the host's order, as the game has them;
 * - the pixels of the sun are counted about three frames late, so that nothing waits (gpu.h).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "dr_types.h"
#include "debug.h"
#include "dr_globals.h"
#include "shell.h"
#include "Engine/3dfx/gfxinit.h"
#include "Engine/3dfx/object.h"
#include "Engine/3dfx/polydraw.h"

#include "D3DGlide/d3dglide.h"
#include "D3DGlide/glide_ptrs.h"
#include "D3DGlide/glide_gl.h"

#include "map.h"

#include "gpu.h"
#include "mips.h"
#ifdef HOST_VK
#include "host.h"
#endif

#include <SDL.h>

#define MAX_TEXTURES	32		// as the D3D path: texture memory is 32 surfaces of 64k
#define MAX_VERTICES	GPU_MAX_BATCH	// as the D3D path
#define TEXTURE_SIZE	GPU_TEXTURE_SIZE
#define MAX_LAMPS		GPU_MAX_LAMPS	// as lamps[] in object.c

#define VIDEO_WIDTH		640
#define VIDEO_HEIGHT	480

// the part of the way to far_clip that polygons fade out on
#define FAR_FADE_PART	0.15f

// As EMULTEXTURE: a list (prev) of texture sets, each a list (next) of palette copies
typedef struct GLEMULTEXTURE GLEMULTEXTURE;

struct GLEMULTEXTURE
{
	int image;					// of gpu.h, as every image here
	int tset;
	int palette;
	unsigned char *palette_data;
	GLEMULTEXTURE *next;
	GLEMULTEXTURE *prev;
	unsigned char *pixels;		// the 8 bit data of the set, kept by the first copy
	unsigned char palette_copy[1024];	// the palette the copy has, or gets when it is drawn with (stale)
	int replaced16;				// 16 bit data was put in, the copy is not made again from pixels
	int stale;					// palette_copy changed since image was made (RefreshCopy)
	int spare;					// the image before, to write the next one without waiting for the GPU
	unsigned long long content;	// of the 16 bit data in image (PageHash), 0: it has other data
};

typedef struct GLTEXTURE
{
	int image;
	int emulated;
	int palette2;				// the palette copy2 was chosen for
	GLEMULTEXTURE *emultexture;
	GLEMULTEXTURE *copy2;
} GLTEXTURE;

static int gl_width;
static int gl_height;

// frame buffer
static int gl_back;				// which of the two is the back buffer
static int gl_video_width;
static int gl_video_height;
static int gl_colour_masked;
static int gl_depth_masked;
static int gl_query_active;
static int gl_fog_on;
static int gl_fog_full;
static int gl_flipped;			// polygons upside down, the board's lower left origin

// LFB
static unsigned int *gl_lfb[2];	// 0x00RRGGBB, a copy of each frame
static int gl_lfb_valid[2];		// 1 it holds what the frame does, or will; 2 the frame is all gl_lfb_colour
static unsigned int gl_lfb_colour[2];
static int gl_lfb_changed[2];	// and the frame hasn't got it yet (SendLfb)
static unsigned short *gl_lfb16;	// what a 16 bit lock gives
static int gl_lfb_locked;		// frame buffer index + 1
static int gl_lfb_depth;

// drawing
static int gl_active;
static GpuState gl_state;		// clip, blend and so on, as the calls set them
static int gl_bound;			// the image drawn with last, which a line takes
static GLEMULTEXTURE *gl_bound_copy;	// it is this one's
static int gl_lamp_count;		// [A] the lamps given to the shader (SyncLamps), -1 none yet
static float gl_lamp_position[MAX_LAMPS][4];
static float gl_lamp_colour[MAX_LAMPS][4];
static GpuVertex gl_vb[MAX_TEXTURES + 1][MAX_VERTICES];
static int gl_vbcount[MAX_TEXTURES + 1];
static float gl_depth_bias;
static float gl_screen_scale = 1.0f;
static float gl_screen_scale64 = 64.0f;
static float gl_far_fade;
static int gl_vertex_alpha;		// the polygons blend by the alpha of their vertices (gl_SetVertexAlpha)

// textures
static GLTEXTURE gl_textures[MAX_TEXTURES];
static GLEMULTEXTURE *gl_emulated_textures;

// the images LoadPage keeps
typedef struct PAGE
{
	int image;
	unsigned int used;			// gl_page_clock when it was last a copy's
	unsigned long long content;
} PAGE;

#define MAX_PAGES		48

static PAGE gl_pages[MAX_PAGES];
static int gl_page_count;
static unsigned int gl_page_clock;
static int gl_current_palette;
static unsigned char gl_palettes_seen[64][1024];	// each palette as last selected
static int gl_palettes_new[64];	// a copy was made with the palette after it was last selected
static GrTextureFilterMode_t gl_min_filter;
static GrTextureFilterMode_t gl_mag_filter;
static int gl_tset;				// MAX_TEXTURES: no texture, as in glide2x.c
static int gl_last_tset;

// the state glide2x.c keeps in the device
static int gl_modulate;			// D3DTSS_COLOROP
static int gl_colorarg_diffuse;	// D3DTSS_COLORARG1
static int gl_alpha_test;		// D3DRENDERSTATE_ALPHATESTENABLE
static int gl_alpha_less;		// D3DRENDERSTATE_ALPHAFUNC: D3DCMP_LESS or D3DCMP_ALWAYS
static GrAlpha_t gl_alpha_ref;

static int gl_alphacompare_less;
static int gl_alphacompare_changed;
static GrCombineOther_t gl_last_colorcombine_mode;
static GrAlphaBlendFnc_t gl_last_alphablend_sf;
static GrAlphaBlendFnc_t gl_last_alphablend_df;
static GrCombineLocal_t gl_last_alphacombine_local;
static GrCombineOther_t gl_last_alphacombine_other;
static GrCmpFnc_t gl_last_alphatest_function;
static GrCmpFnc_t gl_last_depthbuffer_function;
static GrDepthBufferMode_t gl_last_depthbuffer_mode;

// for emulated 8 bit textures, ARGB1555 maps to itself
static unsigned short gl_texlookup16[65536];
static unsigned short gl_mipmap[TEXTURE_SIZE * TEXTURE_SIZE];

// mips.c: the texture set its rectangles are of
static int gl_rects_tset = -1;
static int gLoadingLevelTextures;

//------------------------------------------------------------------------------------------
// Set up

// Black until something is loaded
static void CreateImage(int *image)
{
	*image = gpu_create_texture();

	if (!*image)
		LogQuick("Vulkan: out of textures");
}

static void CreateTextures(void)
{
	int i;

	for (i = 0; i < MAX_TEXTURES; i++)
	{
		CreateImage(&gl_textures[i].image);

		gl_textures[i].emulated = 1;
		gl_textures[i].palette2 = -1;
		gl_textures[i].emultexture = NULL;
		gl_textures[i].copy2 = NULL;
	}

	gl_min_filter = GR_TEXTUREFILTER_POINT_SAMPLED;
	gl_mag_filter = GR_TEXTUREFILTER_POINT_SAMPLED;
	gl_current_palette = -1;
	gl_tset = 0;
	gl_last_tset = 0;
}

// As SetupRenderStates. The last_ values go too: unlike the device's state they would outlive the
// device, and keep the game's first call from reaching it.
static void SetupRenderStates(void)
{
	gl_modulate = 1;
	gl_colorarg_diffuse = 0;
	gl_alpha_test = 0;
	gl_alpha_less = 0;
	gl_alpha_ref = 0;
	gl_alphacompare_less = 0;
	gl_alphacompare_changed = 0;
	gl_depth_bias = 0.0f;
	gl_fog_on = 0;
	gl_fog_full = 0;

	gl_last_colorcombine_mode = -1;
	gl_last_alphablend_sf = -1;
	gl_last_alphablend_df = -1;
	gl_last_alphacombine_local = -1;
	gl_last_alphacombine_other = -1;
	gl_last_alphatest_function = -1;
	gl_last_depthbuffer_function = -1;
	gl_last_depthbuffer_mode = -1;

	memset(gl_vbcount, 0, sizeof(gl_vbcount));

	memset(&gl_state, 0, sizeof(gl_state));
	gl_state.alpha_ref = GPU_ALPHA_REF_OFF;
	gl_state.blend = GPU_BLEND_OFF;
	gl_state.cull = GPU_CULL_NONE;
	gl_state.depth_test = 1;
	gl_state.depth_func = GR_CMP_LEQUAL;
	gl_state.clip[2] = gl_width;
	gl_state.clip[3] = gl_height;
	gl_state.flipped = gl_flipped;
	gl_bound = 0;
	gl_bound_copy = NULL;
}

static void FX_CALL gl_SstWinClose(void);
static void FX_CALL gl_BufferClear(GrColor_t color, GrAlpha_t alpha, FxU16 depth);
static void FX_CALL gl_BufferSwap(int swap_interval);
static void FlushBatchedPrims(void);

// What oow and x, y scale by, as ResetViewport has it
static float ViewScale(void)
{
	if (gl_width * 3 > gl_height * 4)
		return (float)gl_height / 480.0f;

	return (float)gl_width / 640.0f;
}

// NOTE: the OpenGL device drops pixels through a pattern fixed to the screen, which sparkles as the car
// moves. Here they go transparent over the sky, which is drawn first (DrawHorizon).
static void UpdateFarFade(void)
{
	float scale;

	scale = ViewScale();

	gl_state.fade_scale = gl_screen_scale * scale;
	gl_state.fade_start = gl_far_fade * (1.0f - FAR_FADE_PART);
	gl_state.fade_range = gl_far_fade * FAR_FADE_PART;
}

// The copies of the frames, for this size. Both frames start black.
static int CreateLfb(void)
{
	int i;

	for (i = 0; i < 2; i++)
	{
		free(gl_lfb[i]);

		gl_lfb[i] = calloc(gl_width * gl_height, 4);
		gl_lfb_valid[i] = 1;
		gl_lfb_changed[i] = 0;
	}

	free(gl_lfb16);
	gl_lfb16 = malloc(gl_width * gl_height * 2);

	return gl_lfb[0] && gl_lfb[1] && gl_lfb16;
}

static FxBool OpenDevice(int width, int height)
{
	if (gl_active)
		gl_SstWinClose();

	gl_width = width;
	gl_height = height;

	if (!CreateLfb() || !gpu_open(width, height))
	{
		LogQuick("Vulkan: no frame buffer");
		gl_SstWinClose();
		return FXFALSE;
	}

	CreateTextures();

	gl_back = 0;
	gl_colour_masked = 0;
	gl_depth_masked = 0;
	gl_query_active = 0;
	gl_lfb_locked = 0;
	gl_lamp_count = -1;

	SetupRenderStates();
	UpdateFarFade();

	gl_active = 1;

	gl_BufferClear(0, 0, GR_WDEPTHVALUE_FARTHEST);
	gl_BufferSwap(0);
	gl_BufferClear(0, 0, GR_WDEPTHVALUE_FARTHEST);
	gl_BufferSwap(0);

	return FXTRUE;
}

// hWnd is not used, the resolution is display_width x display_height in both modes.
// With the lower left origin the polygons and the clip window turn upside down, and what goes through
// the LFB stays upright, as on the board: the game locks it with the upper left origin.
static FxBool FX_CALL gl_SstWinOpen(FxU32 hWnd, GrScreenResolution_t screen_resolution, GrScreenRefresh_t refresh_rate,
	GrColorFormat_t color_format, GrOriginLocation_t origin_location, int nColBuffers, int nAuxBuffers)
{
	gl_flipped = origin_location == GR_ORIGIN_LOWER_LEFT;

	return OpenDevice(display_width, display_height);
}

// The frames and textures go. The chip stays open, and shows the last picture.
static void FX_CALL gl_SstWinClose(void)
{
	int i;

	gl_ReleaseEmulatedTextures();

	for (i = 0; i < MAX_TEXTURES; i++)
	{
		gpu_destroy_texture(gl_textures[i].image);
		gl_textures[i].image = 0;
	}

	gl_active = 0;

	gpu_close();

	for (i = 0; i < 2; i++)
	{
		free(gl_lfb[i]);
		gl_lfb[i] = NULL;
	}

	free(gl_lfb16);
	gl_lfb16 = NULL;

	gl_width = 0;
	gl_height = 0;
}

static void FX_CALL gl_GlideShutdown(void)
{
	gl_SstWinClose();
}

// Reports a single Voodoo board with one TMU, as the D3D path did.
static FxBool FX_CALL gl_SstQueryHardware(GrHwConfiguration *hwconfig)
{
	hwconfig->num_sst = 1;
	hwconfig->SSTs[0].type = GR_SSTTYPE_VOODOO;
	hwconfig->SSTs[0].sstBoard.VoodooConfig.fbRam = 2;
	hwconfig->SSTs[0].sstBoard.VoodooConfig.fbiRev = 2;
	hwconfig->SSTs[0].sstBoard.VoodooConfig.nTexelfx = 1;
	hwconfig->SSTs[0].sstBoard.VoodooConfig.sliDetect = FXFALSE;
	hwconfig->SSTs[0].sstBoard.VoodooConfig.tmuConfig[0].tmuRev = 1;
	hwconfig->SSTs[0].sstBoard.VoodooConfig.tmuConfig[0].tmuRam = 2;

	return FXTRUE;
}

static FxBool FX_CALL gl_SstQueryBoards(GrHwConfiguration *hwconfig)
{
	return gl_SstQueryHardware(hwconfig);
}

static FxBool FX_CALL gl_SstControl(FxU32 code)
{
	return FXTRUE;
}

static FxU32 FX_CALL gl_SstScreenWidth(void)
{
	return gl_width;
}

static FxU32 FX_CALL gl_SstScreenHeight(void)
{
	return gl_height;
}

static void FX_CALL gl_GlideGetVersion(char version[80])
{
	sprintf(version, "2.43 ( Vulkan )");
}

//------------------------------------------------------------------------------------------
// Frame buffer

// The frame gets what the game wrote in its copy
static void SendLfb(int index)
{
	if (gl_lfb_changed[index])
		gpu_write_frame(index, gl_lfb[index]);

	gl_lfb_changed[index] = 0;
}

// Only the clip window. What waits in the batches is drawn after it, as on the OpenGL device.
static void FX_CALL gl_BufferClear(GrColor_t color, GrAlpha_t alpha, FxU16 depth)
{
	const int *clip = gl_state.clip;
	int what;
	int x, y;

	if (!gl_active)
		return;

	what = (gl_colour_masked ? 0 : GPU_CLEAR_COLOUR) | (gl_depth_masked ? 0 : GPU_CLEAR_DEPTH);

	if (what & GPU_CLEAR_COLOUR)
	{
		// the copy stays good when it is all cleared, or was good before
		if (clip[0] <= 0 && clip[1] <= 0 && clip[0] + clip[2] >= gl_width && clip[1] + clip[3] >= gl_height)
		{
			gl_lfb_colour[gl_back] = color & 0xFFFFFF;
			gl_lfb_valid[gl_back] = 2;
			gl_lfb_changed[gl_back] = 0;
		}
		else if (gl_lfb_valid[gl_back] != 1)
		{
			gl_lfb_valid[gl_back] = 0;
		}
		else
		{
			SendLfb(gl_back);

			for (y = max(clip[1], 0); y < min(clip[1] + clip[3], gl_height); y++)
				for (x = max(clip[0], 0); x < min(clip[0] + clip[2], gl_width); x++)
					gl_lfb[gl_back][y * gl_width + x] = color & 0xFFFFFF;
		}
	}

	gpu_clear(gl_back, what, color, depth != GR_WDEPTHVALUE_FARTHEST && depth != 0 ? 0.0f : 1.0f, clip);
}

// NOTE: swap_interval has no use: the console always waits for the screen, and a PC here has none.
static void FX_CALL gl_BufferSwap(int swap_interval)
{
	if (!gl_active)
		return;

	FlushBatchedPrims();

	SendLfb(gl_back);
	gpu_present(gl_back);

	SDL_GL_SwapWindow(gWindow);

	gl_back ^= 1;
}

// Shows the last swapped frame again. The game may be anywhere in a frame, what it has drawn so far
// stays in the back buffer.
void gl_RepaintWindow(void)
{
	if (gl_active)
		gpu_present(gl_back ^ 1);
}

// Gives the device another size. Only the frames and their copies are made again, the textures and the
// state stay. Both frames start black. 0 when it fails.
int gl_ResizeDevice(int width, int height)
{
	if (!gl_active || gl_lfb_locked)
		return 0;

	if (width == gl_width && height == gl_height)
		return 1;

	FlushBatchedPrims();

	gl_width = width;
	gl_height = height;

	if (!CreateLfb() || !gpu_open(width, height))
	{
		LogQuick("Vulkan: no frame buffer");
		gl_SstWinClose();
		return 0;
	}

	gl_back = 0;
	gl_state.clip[0] = 0;
	gl_state.clip[1] = 0;
	gl_state.clip[2] = gl_width;
	gl_state.clip[3] = gl_height;

	UpdateFarFade();

	return 1;
}

//------------------------------------------------------------------------------------------
// Video

// The videos are always 640x480, whatever the resolution of the game. The device is open for them
// between ShutdownDrawingSystem and InitDrawingSystem, so the window is repainted as ever.
int gl_StartVideo(void)
{
	return OpenDevice(VIDEO_WIDTH, VIDEO_HEIGHT);
}

// Leaves the window black
void gl_StopVideo(void)
{
	gl_BufferClear(0, 0, GR_WDEPTHVALUE_FARTHEST);
	gl_BufferSwap(0);

	gl_SstWinClose();
}

int gl_SetVideoSize(int width, int height)
{
	gl_video_width = width;
	gl_video_height = height;

	return 1;
}

// As StepVideo does: the full width, double height, in the middle. data is B, G, R, x bytes, top row
// first.
void gl_ShowVideoFrame(const void *data)
{
	SendLfb(gl_back);

	gpu_draw_picture(gl_back, data, gl_video_width, gl_video_height,
		0, (VIDEO_HEIGHT - 2 * gl_video_height) >> 1, VIDEO_WIDTH, 2 * gl_video_height);
	gl_lfb_valid[gl_back] = 0;

	gl_BufferSwap(1);
}

static void FX_CALL gl_ClipWindow(FxU32 minx, FxU32 miny, FxU32 maxx, FxU32 maxy)
{
	if (gl_active)
	{
		FlushBatchedPrims();

		// OpenGL refuses a window of negative size and keeps the last one
		if ((int)(maxx - minx) < 0 || (int)(maxy - miny) < 0)
			return;

		gl_state.clip[0] = minx;
		gl_state.clip[1] = gl_flipped ? gl_height - maxy : miny;
		gl_state.clip[2] = maxx - minx;
		gl_state.clip[3] = maxy - miny;
	}
}

static void FX_CALL gl_ColorMask(FxBool rgb, FxBool a)
{
	gl_colour_masked = rgb != FXTRUE;
}

static void FX_CALL gl_DepthMask(FxBool mask)
{
	if (gl_active)
	{
		FlushBatchedPrims();

		gl_depth_masked = mask != FXTRUE;
	}
}

//------------------------------------------------------------------------------------------
// Linear frame buffer

// GR_LFBWRITEMODE_8888 is what grLfbLock asks for: 0x00RRGGBB words, which fits the frontend's
// copy routines. Anything else is RGB565, which general.c (debug text, screenshot) and debris.c write
// and read directly.
static FxBool FX_CALL gl_LfbLock(GrLock_t type, GrBuffer_t buffer, GrLfbWriteMode_t writeMode, GrOriginLocation_t origin, FxBool pixelPipeline, GrLfbInfo_t *info)
{
	unsigned int c;
	int index;
	int i;

	if (!gl_active)
		return FXFALSE;

	FlushBatchedPrims();

	if (buffer == GR_BUFFER_BACKBUFFER)
		index = gl_back;
	else if (buffer == GR_BUFFER_FRONTBUFFER)
		index = gl_back ^ 1;
	else
		return FXFALSE;

	if (gl_lfb_valid[index] != 1)
	{
		if (!gl_lfb_valid[index])
			gpu_read_frame(index, gl_lfb[index]);

		for (i = 0; gl_lfb_valid[index] == 2 && i < gl_width * gl_height; i++)
			gl_lfb[index][i] = gl_lfb_colour[index];

		gl_lfb_valid[index] = 1;
		gl_lfb_changed[index] = 0;
	}

	if (writeMode == GR_LFBWRITEMODE_8888)
	{
		gl_lfb_depth = 32;

		info->lfbPtr = gl_lfb[index];
		info->strideInBytes = gl_width * 4;
		info->writeMode = GR_LFBWRITEMODE_8888;
	}
	else
	{
		gl_lfb_depth = 16;

		// to the nearest, as OpenGL converts
		for (i = 0; i < gl_width * gl_height; i++)
		{
			c = gl_lfb[index][i];
			gl_lfb16[i] = (unsigned short)(((c >> 16 & 0xFF) * 31 + 127) / 255 << 11 |
				((c >> 8 & 0xFF) * 63 + 127) / 255 << 5 | ((c & 0xFF) * 31 + 127) / 255);
		}

		info->lfbPtr = gl_lfb16;
		info->strideInBytes = gl_width * 2;
		info->writeMode = GR_LFBWRITEMODE_565;
	}

	info->origin = GR_ORIGIN_UPPER_LEFT;

	gl_lfb_locked = index + 1;

	return FXTRUE;
}

static FxBool FX_CALL gl_LfbUnlock(GrLock_t type, GrBuffer_t buffer)
{
	unsigned int c;
	int index;
	int i;

	if (!gl_active)
		return FXFALSE;

	if (gl_lfb_locked && type != GR_LFB_READ_ONLY)
	{
		index = gl_lfb_locked - 1;

		for (i = 0; gl_lfb_depth == 16 && i < gl_width * gl_height; i++)
		{
			c = gl_lfb16[i];
			gl_lfb[index][i] = ((c >> 11) * 255 + 15) / 31 << 16 | ((c >> 5 & 63) * 255 + 31) / 63 << 8 | ((c & 31) * 255 + 15) / 31;
		}

		gl_lfb_changed[index] = 1;

		// a line can draw with whatever is bound
		gl_bound = 0;
		gl_bound_copy = NULL;
	}

	gl_lfb_locked = 0;

	return FXTRUE;
}

// grLfbLock of the OpenGL device
FxBool gl_LfbLockInfo(GrBuffer_t buffer, LFB_INFO *info)
{
	if (gl_LfbLock(GR_LFB_WRITE_ONLY, buffer, GR_LFBWRITEMODE_8888, GR_ORIGIN_UPPER_LEFT, FXFALSE, &info->info) != FXTRUE)
		return FXFALSE;

	info->depth = 32;
	info->rbits = 0;
	info->rshift = 16;
	info->gbits = 0;
	info->gshift = 8;
	info->bbits = 0;
	info->bshift = 0;

	return FXTRUE;
}

//------------------------------------------------------------------------------------------
// Textures

// The smaller levels are made while a level file's textures are read, their places in the page known by
// then (ReadLevelFile). What is loaded later, in the game, has only its full size.
static void LoadTexels(int image, const unsigned short *texels, int tset)
{
	static MipRect rects[1024];
	const MipLevels *levels;
	const TEX_INFO *info;
	int count;
	int i;

#ifdef HOST_VK
	if (host_plain())
		gLoadingLevelTextures = 0;
#endif

	if (!gLoadingLevelTextures || tinfo_block == NULL)
	{
		gpu_load_texture(image, texels);
		return;
	}

	if (tset != gl_rects_tset)
	{
		count = 0;

		for (i = 0, info = tinfo_block; i < num_textures && count < 1024; i++, info++)
		{
			if (info->tset == tset)
			{
				// w and h are one less
				rects[count].x = info->u;
				rects[count].y = info->v;
				rects[count].w = info->w + 1;
				rects[count].h = info->h + 1;
				count++;
			}
		}

		mips_set_rects(rects, count);
		gl_rects_tset = tset;
	}

	levels = mips_make(texels);
	gpu_load_levels(image, levels->wide, &levels->texels);
}

// A new level: other textures under the same numbers
void gl_BeginLevelTextures(int on)
{
	gLoadingLevelTextures = on;
	gl_rects_tset = -1;
}

// As BlitMipmap8. The original has a transparent palette index in it, but set to -1, which a byte
// never is, so the alpha bit stays 0 and the alpha test lets everything through.
static void BlitMipmap8(const unsigned char *src, const unsigned char *palette, unsigned short *dst)
{
	unsigned short colours[256];
	int i;

	for (i = 0; i < 256; i++, palette += 4)
		colours[i] = (unsigned short)(((palette[2] >> 3) << 10) | ((palette[1] >> 3) << 5) | (palette[0] >> 3));

	for (i = 0; i < TEXTURE_SIZE * TEXTURE_SIZE; i++)
		dst[i] = colours[src[i]];
}

// The copy from the palette it has now
static void MakeCopy(GLEMULTEXTURE *copy, const unsigned char *pixels)
{
	memcpy(copy->palette_copy, copy->palette_data, sizeof(copy->palette_copy));
	copy->replaced16 = 0;
	copy->stale = 0;
	copy->content = 0;

	BlitMipmap8(pixels, copy->palette_copy, gl_mipmap);
	LoadTexels(copy->image, gl_mipmap, copy->tset);
}

// Gives a copy that is about to be drawn with its new palette. The GPU may still be drawing the last
// frame with its image, and writing there waits for it: two images take turns.
static void RefreshCopy(const GLEMULTEXTURE *set, GLEMULTEXTURE *copy)
{
	int image;

	if (!copy->stale)
		return;

	copy->stale = 0;
	copy->content = 0;

	if (!copy->spare)
		copy->spare = gpu_create_texture();

	if (copy->spare)
	{
		image = copy->spare;
		copy->spare = copy->image;
		copy->image = image;
	}

	BlitMipmap8(set->pixels, copy->palette_copy, gl_mipmap);
	gpu_load_texture(copy->image, gl_mipmap);
}

static GLEMULTEXTURE *GetEmulatedTexture(int tset)
{
	GLEMULTEXTURE *et;

	for (et = gl_emulated_textures; et; et = et->prev)
	{
		if (et->tset == tset)
			return et;
	}

	return NULL;
}

// The 16 bit copy of an 8 bit texture set with one palette: a new texture set, or one more palette of
// a known one. As the D3D path did.
int gl_CreateEmulatedTexture(int tset, unsigned char *data, int palette, char *palette_data)
{
	GLEMULTEXTURE *set;
	GLEMULTEXTURE *copy;

	if (!gl_active)
		return 0;

	copy = (GLEMULTEXTURE *)malloc(sizeof(GLEMULTEXTURE));

	if (copy == NULL)
		return 0;

	CreateImage(&copy->image);

	copy->tset = tset;
	copy->palette = palette;
	copy->palette_data = (unsigned char *)palette_data;
	copy->next = NULL;
	copy->prev = NULL;
	copy->pixels = NULL;
	copy->spare = 0;

	if (palette >= 0 && palette < 64)
		gl_palettes_new[palette] = 1;

	set = GetEmulatedTexture(tset);

	if (set)
	{
		while (set->next)
			set = set->next;

		set->next = copy;
	}
	else
	{
		copy->prev = gl_emulated_textures;
		gl_emulated_textures = copy;

		copy->pixels = (unsigned char *)malloc(TEXTURE_SIZE * TEXTURE_SIZE);

		if (copy->pixels)
			memcpy(copy->pixels, data, TEXTURE_SIZE * TEXTURE_SIZE);
	}

	MakeCopy(copy, data);

	return 1;
}

// As the D3D path, but the texture memory doesn't go on pointing at what was freed.
void gl_ReleaseEmulatedTextures(void)
{
	GLEMULTEXTURE *set;
	GLEMULTEXTURE *copy;
	GLEMULTEXTURE *next;
	GLEMULTEXTURE *prev;
	int i;

	FlushBatchedPrims();

	for (set = gl_emulated_textures; set; set = prev)
	{
		prev = set->prev;

		for (copy = set; copy; copy = next)
		{
			next = copy->next;

			gpu_destroy_texture(copy->image);

			if (copy->spare)
				gpu_destroy_texture(copy->spare);

			free(copy->pixels);
			free(copy);
		}
	}

	for (i = 0; i < gl_page_count; i++)
		gpu_destroy_texture(gl_pages[i].image);

	gl_page_count = 0;
	gl_emulated_textures = NULL;
	gl_current_palette = -1;
	gl_bound_copy = NULL;

	for (i = 0; i < MAX_TEXTURES; i++)
	{
		gl_textures[i].palette2 = -1;
		gl_textures[i].emultexture = NULL;
		gl_textures[i].copy2 = NULL;
	}
}

// Texture memory is emulated as on the D3D path: the address selects the surface.
// NOTE: an 8 bit texture with no emulated copy is left out, in glide2x.c it is written as it is into
// a 16 bit surface
static void DownloadPage(FxU32 startAddress, GrTexInfo *info, int tset)
{
	FxU32 surface;

	if (!gl_active)
		return;

	FlushBatchedPrims();

	if (info->format == GR_TEXFMT_P_8)
		return;

	surface = 2 * (startAddress >> 17);

	if (surface >= MAX_TEXTURES || info->largeLod != GR_LOD_256)
		return;

	LoadTexels(gl_textures[surface].image, info->data, tset);

	gl_textures[surface].emulated = 0;
	gl_textures[surface].palette2 = -1;
	gl_textures[surface].emultexture = NULL;
	gl_textures[surface].copy2 = NULL;
}

static void FX_CALL gl_TexDownloadMipMap(GrChipID_t tmu, FxU32 startAddress, FxU32 evenOdd, GrTexInfo *info)
{
	DownloadPage(startAddress, info, -1);
}

// As the D3D path: an 8 bit texture only marks its surface, the copies are there already.
void gl_TexDownloadMipMapSet(GrChipID_t tmu, FxU32 startAddress, FxU32 evenOdd, GrTexInfo *info, int tset)
{
	GLEMULTEXTURE *set;
	FxU32 surface;

	if (!gl_active)
		return;

	FlushBatchedPrims();

	if (info->format != GR_TEXFMT_P_8)
	{
		DownloadPage(startAddress, info, tset);
		return;
	}

	set = GetEmulatedTexture(tset);
	surface = startAddress >> 16;

	if (set && surface < MAX_TEXTURES)
	{
		gl_textures[surface].emulated = 1;
		gl_textures[surface].palette2 = -1;
		gl_textures[surface].emultexture = set;
		gl_textures[surface].copy2 = NULL;
	}
}

// New data for a texture set in texture memory
void gl_TexDownload8(GrChipID_t tmu, FxU32 startAddress, FxU32 evenOdd, GrTexInfo *info, int tset)
{
	GLEMULTEXTURE *copy;

	if (!gl_active)
		return;

	FlushBatchedPrims();

	copy = info->format == GR_TEXFMT_P_8 ? GetEmulatedTexture(tset) : NULL;

	if (copy == NULL)
	{
		gl_TexDownloadMipMap(tmu, startAddress, evenOdd, info);
		return;
	}

	if (copy->pixels)
		memcpy(copy->pixels, info->data, TEXTURE_SIZE * TEXTURE_SIZE);

	for (; copy; copy = copy->next)
	{
		if (copy->palette >= 0 && copy->palette < 64)
			gl_palettes_new[copy->palette] = 1;

		MakeCopy(copy, (unsigned char *)info->data);
	}
}

static unsigned long long PageHash(const void *data)
{
	const unsigned int *word = data;
	unsigned long long hash = 1;
	int i;

	for (i = 0; i < TEXTURE_SIZE * TEXTURE_SIZE / 2; i += 2)
	{
		hash = (hash ^ ((unsigned long long)word[i] << 32 | word[i + 1])) * 0x9E3779B97F4A7C15ull;
		hash ^= hash >> 32;
	}

	return hash ? hash : 1;
}

// Gives the copy an image with this data. The full screen map puts its pages, 25 of them, one after the
// other in one texture, every frame: written in place, each waits until the GPU has drawn the one before
// (50 ms a frame on the console). The images it had are kept, and change places with the copy's.
static void LoadPage(GLEMULTEXTURE *copy, const void *data)
{
	const unsigned long long content = PageHash(data);
	PAGE *page;
	PAGE had;
	int i;

	gl_page_clock++;

	if (copy->content == content)
		return;

	page = NULL;

	for (i = 0; i < gl_page_count && !page; i++)
	{
		if (gl_pages[i].content == content)
			page = &gl_pages[i];
	}

	if (!page && gl_page_count < MAX_PAGES)
	{
		i = gpu_create_texture();

		if (i)
		{
			page = &gl_pages[gl_page_count++];
			page->image = i;
			page->content = 0;
		}
	}

	if (!page)
	{
		// the one unused for longest
		for (i = 0; i < gl_page_count; i++)
		{
			if (!page || gl_pages[i].used < page->used)
				page = &gl_pages[i];
		}
	}

	if (page)
	{
		had.image = copy->image;
		had.content = copy->content;
		had.used = gl_page_clock;

		copy->image = page->image;
		copy->content = page->content;
		*page = had;
	}

	if (copy->content != content)
		gpu_load_texture(copy->image, data);

	copy->content = content;

	if (gl_bound_copy == copy)
		gl_bound = copy->image;
}

// New 16 bit data for the copies with the current palette
void gl_TexDownload16(int tset, void *data)
{
	GLEMULTEXTURE *copy;

	if (!gl_active)
		return;

	FlushBatchedPrims();

	for (copy = GetEmulatedTexture(tset); copy; copy = copy->next)
	{
		if (copy->palette == gl_current_palette)
		{
			LoadPage(copy, data);
			copy->replaced16 = 1;
			copy->stale = 0;
		}
	}
}

// The palette number picks the copy of the emulated textures. A copy whose palette changed since it
// was made (DoNeonColourCycle rotates palette 19, used in LA) is made again: on Glide the palette is
// downloaded to the card and the textures follow it. Here only when it is drawn with (RefreshCopy).
void gl_TexDownloadPalette(int palette, void *data)
{
	GLEMULTEXTURE *set;
	GLEMULTEXTURE *copy;

	if (!gl_active)
		return;

	FlushBatchedPrims();

	gl_current_palette = palette;

	if (data == NULL || palette < 0 || palette >= 64)
		return;

	if (!gl_palettes_new[palette] && memcmp(gl_palettes_seen[palette], data, sizeof(gl_palettes_seen[palette])) == 0)
		return;

	memcpy(gl_palettes_seen[palette], data, sizeof(gl_palettes_seen[palette]));
	gl_palettes_new[palette] = 0;

	for (set = gl_emulated_textures; set; set = set->prev)
	{
		if (set->pixels == NULL)
			continue;

		for (copy = set; copy; copy = copy->next)
		{
			if (copy->palette != palette || copy->replaced16 ||
				memcmp(copy->palette_copy, copy->palette_data, sizeof(copy->palette_copy)) == 0)
				continue;

			memcpy(copy->palette_copy, copy->palette_data, sizeof(copy->palette_copy));
			copy->stale = 1;
		}
	}
}

static void FX_CALL gl_TexDownloadTable(GrChipID_t tmu, GrTexTable_t type, void *data)
{
	FlushBatchedPrims();
}

// The copy for the current palette, with its colours up to date
static GLEMULTEXTURE *GetCurrentCopy(int tset)
{
	GLTEXTURE *texture;
	GLEMULTEXTURE *copy;

	texture = &gl_textures[tset];

	if (texture->palette2 != gl_current_palette)
	{
		for (copy = texture->emultexture; copy; copy = copy->next)
		{
			if (copy->palette == gl_current_palette)
				break;
		}

		texture->copy2 = copy ? copy : texture->emultexture;
		texture->palette2 = gl_current_palette;
	}

	if (texture->copy2)
		RefreshCopy(texture->emultexture, texture->copy2);

	return texture->copy2;
}

static void FX_CALL gl_TexSource(GrChipID_t tmu, FxU32 startAddress, FxU32 evenOdd, GrTexInfo *info)
{
	FxU32 surface;

	if (!gl_active)
		return;

	if (info->format == GR_TEXFMT_P_8)
		surface = startAddress >> 16;
	else
		surface = 2 * (startAddress >> 17);

	if (surface < MAX_TEXTURES)
	{
		gl_tset = surface;
		gl_last_tset = surface;
	}
}

static FxU32 FX_CALL gl_TexMaxAddress(GrChipID_t tmu)
{
	if (tmu != GR_TMU0)
		return 0;

	return 0x1FFFF8;	// 32 surfaces of 64k
}

static void FX_CALL gl_TexFilterMode(GrChipID_t tmu, GrTextureFilterMode_t minfilter_mode, GrTextureFilterMode_t magfilter_mode)
{
	FlushBatchedPrims();

	gl_min_filter = minfilter_mode;
	gl_mag_filter = magfilter_mode;
}

//------------------------------------------------------------------------------------------
// State

static void UpdateAlphaTest(void)
{
	gl_state.alpha_ref = gl_alpha_test && gl_alpha_less ? (float)gl_alpha_ref : GPU_ALPHA_REF_OFF;
}

// Fog goes by w as it is at 640 wide.
// NOTE: [A] oow grows with the width of the screen, so Glide's fog thins out at higher resolutions.
// Here it is the same at all of them, the one of 640x480.
// On the board fog doesn't change the alpha, so it leaves the shadows that darken by it alone. These
// go by the colour here (gl_colorarg_diffuse), which fog would change.
static void UpdateFog(void)
{
	float scale;

	scale = 0.0f;

	// a scale that takes every w past the end of the table, where it is all fog
	if (gl_fog_on && !gl_colorarg_diffuse)
		scale = gl_fog_full ? 1000000.0f : ViewScale();

	gl_state.fog_scale = scale;
}

static void SetBlend(int blend)
{
	gl_state.blend = blend;

	gl_alpha_test = 1;
}

// The modes of the D3D path with everything a device may lack taken as there, and the one of the
// searchlights, which that path didn't have. The combinations it didn't name change nothing.
static void FX_CALL gl_AlphaBlendFunction(GrAlphaBlendFnc_t rgb_sf, GrAlphaBlendFnc_t rgb_df, GrAlphaBlendFnc_t alpha_sf, GrAlphaBlendFnc_t alpha_df)
{
	if (!gl_active || (rgb_sf == gl_last_alphablend_sf && rgb_df == gl_last_alphablend_df))
		return;

	gl_last_alphablend_sf = rgb_sf;
	gl_last_alphablend_df = rgb_df;

	FlushBatchedPrims();

	if (gl_alphacompare_changed)
	{
		gl_alpha_less = gl_alphacompare_less;
		gl_colorarg_diffuse = 0;
		gl_alphacompare_changed = 0;
	}

	if (rgb_sf == GR_BLEND_SRC_COLOR)
	{
		SetBlend(GPU_BLEND_LIGHT);
	}
	else if (rgb_sf == GR_BLEND_ONE)
	{
		if (rgb_df == GR_BLEND_ZERO)
			gl_state.blend = GPU_BLEND_OFF;
		else if (rgb_df == GR_BLEND_ONE)
			SetBlend(GPU_BLEND_ADD);
		else if (rgb_df == GR_BLEND_ONE_MINUS_SRC_COLOR)
			SetBlend(GPU_BLEND_SCREEN);
	}
	else if (rgb_sf == GR_BLEND_ZERO)
	{
		// the shadow of a textured polygon: the colour comes from the vertex, the shape from the alpha
		if (rgb_df == GR_BLEND_ONE_MINUS_SRC_ALPHA)
		{
			gl_colorarg_diffuse = 1;
			gl_alpha_less = 1;
			gl_alphacompare_changed = 1;
		}

		SetBlend(GPU_BLEND_DARKEN);
	}

	UpdateAlphaTest();
	UpdateFog();
}

// Only the alpha test follows: on unless the alpha is the constant colour
static void FX_CALL gl_AlphaCombine(GrCombineFunction_t function, GrCombineFactor_t factor, GrCombineLocal_t local, GrCombineOther_t other, FxBool invert)
{
	if (!gl_active || (local == gl_last_alphacombine_local && other == gl_last_alphacombine_other))
		return;

	gl_last_alphacombine_local = local;
	gl_last_alphacombine_other = other;

	FlushBatchedPrims();

	gl_alpha_test = other != GR_COMBINE_OTHER_CONSTANT;

	UpdateAlphaTest();
}

// Every function other than GR_CMP_ALWAYS is D3DCMP_LESS, as on the D3D path
static void FX_CALL gl_AlphaTestFunction(GrCmpFnc_t function)
{
	if (!gl_active || function == gl_last_alphatest_function)
		return;

	gl_last_alphatest_function = function;

	FlushBatchedPrims();

	gl_alphacompare_less = function != GR_CMP_ALWAYS;
	gl_alpha_less = gl_alphacompare_less;

	UpdateAlphaTest();
}

static void FX_CALL gl_AlphaTestReferenceValue(GrAlpha_t value)
{
	if (gl_active)
	{
		gl_alpha_ref = value;

		UpdateAlphaTest();
	}
}

// Only "texture or not" is emulated, as on the D3D path
static void FX_CALL gl_ColorCombine(GrCombineFunction_t function, GrCombineFactor_t factor, GrCombineLocal_t local, GrCombineOther_t other, FxBool invert)
{
	if (gl_active && other != gl_last_colorcombine_mode)
	{
		gl_last_colorcombine_mode = other;

		FlushBatchedPrims();

		if (other == GR_COMBINE_OTHER_TEXTURE)
		{
			gl_modulate = 1;
			gl_tset = gl_last_tset;
		}
		else
		{
			gl_modulate = 0;

			if (gl_tset != MAX_TEXTURES)
			{
				gl_last_tset = gl_tset;
				gl_tset = MAX_TEXTURES;
			}
		}
	}
}

// Screen y runs the other way in Direct3D, but the frame buffer is upside down: the two cancel, and
// what it calls clockwise is counter clockwise here. As there this also reaches what is in the batches.
static void FX_CALL gl_CullMode(GrCullMode_t mode)
{
	if (!gl_active)
		return;

	if (mode == GR_CULL_DISABLE)
	{
		gl_state.cull = GPU_CULL_NONE;
	}
	else if (mode == GR_CULL_NEGATIVE)
	{
		gl_state.cull = GPU_CULL_BACK;
	}
	else if (mode == GR_CULL_POSITIVE)
	{
		gl_state.cull = GPU_CULL_FRONT;
	}
}

// Glide units to Direct3D z; negative biases (towards the viewer) are scaled down
static void FX_CALL gl_DepthBiasLevel(FxI16 level)
{
	gl_depth_bias = (float)level;

	if (gl_depth_bias < 0.0f)
		gl_depth_bias *= 0.03846f;
}

static void FX_CALL gl_DepthBufferFunction(GrCmpFnc_t function)
{
	if (!gl_active || function == gl_last_depthbuffer_function)
		return;

	gl_last_depthbuffer_function = function;

	FlushBatchedPrims();

	gl_state.depth_func = function;
}

static void FX_CALL gl_DepthBufferMode(GrDepthBufferMode_t mode)
{
	if (!gl_active || mode == gl_last_depthbuffer_mode)
		return;

	gl_last_depthbuffer_mode = mode;

	FlushBatchedPrims();

	gl_state.depth_test = mode != GR_DEPTHBUFFER_DISABLE;
}

void gl_SetScreenScale(float scale)
{
	if (gl_active && scale != gl_screen_scale)
		FlushBatchedPrims();

	gl_screen_scale = scale;
	gl_screen_scale64 = scale * 64.0f;

	if (gl_active)
		UpdateFarFade();
}

// Polygons go out through a pattern on the last stretch before far_dist, instead of being cut
// there. 0 turns it off.
void gl_SetFarFade(float far_dist)
{
	if (gl_active && far_dist != gl_far_fade)
	{
		FlushBatchedPrims();

		gl_far_fade = far_dist;

		UpdateFarFade();
	}
}

// [A]
// Blends polygons by the alpha of their vertices, which the Glide calls can't ask for. Turning it
// off leaves the blend unset: the caller has to call grAlphaBlendFunction before it draws again.
void gl_SetVertexAlpha(int on)
{
	if (!gl_active || on == gl_vertex_alpha)
		return;

	FlushBatchedPrims();

	gl_vertex_alpha = on;

	if (on)
	{
		gl_state.blend = GPU_BLEND_ALPHA;
		gl_state.alpha_ref = GPU_ALPHA_REF_OFF;
	}
	else
	{
		gl_last_alphablend_sf = -1;
		gl_last_alphablend_df = -1;

		UpdateAlphaTest();
	}
}

//------------------------------------------------------------------------------------------
// Drawing

// [A]
// OPENDRIVER_PIXEL_LIGHTS: the point in camera space and whether the lamps light it (the mark of
// AddLampLight). x and y come back from the screen position as the projection made them
// (VertexRotatePers_D3D, ProjectClipPoint): x = tx * oow * DIST + d3d_screen_xmid. z is the
// camera z the D3D path keeps in the vertex (SetPosition, SetClipVertex): oow does not give it,
// ooz_table is made with screen_scale times display_width / 640 (ResetViewport). Every vertex
// gets the point, so a triangle lit at only some of its vertices fades the light across it
// instead of moving it.
static void FillLampVertex(const GrVertex *gv, GpuVertex *dv)
{
#ifdef OPENDRIVER_PIXEL_LIGHTS
	float scale;

	if (gv->oow > 0.0f)
	{
		scale = 1.0f / (gv->oow * DIST);

		dv->lx = (gv->x - d3d_screen_xmid) * scale;
		dv->ly = (gv->y - d3d_screen_ymid) * scale;
		dv->lz = gv->z;
	}
	else
	{
		dv->lx = 0.0f;
		dv->ly = 0.0f;
		dv->lz = 0.0f;
	}

	dv->lit = gv->tmuvtx[1].oow == PIXEL_LAMP_MARK ? 1.0f : 0.0f;
#else
	dv->lx = 0.0f;
	dv->ly = 0.0f;
	dv->lz = 0.0f;
	dv->lit = 0.0f;
#endif
}

// All but z. The colour goes through one int as in MAKE_VERTEX, the alpha is usually 0.
static void FillVertex(const GrVertex *gv, GpuVertex *dv)
{
	float tscale;
	unsigned int colour;

	tscale = 1.0f / 256.0f / gv->oow;
	colour = ((int)gv->g << 8) | (int)gv->b | ((int)gv->r << 16);

	dv->x = gv->x;
	dv->y = gv->y;
	dv->rhw = gv->oow;
	dv->rgba[0] = (unsigned char)(colour >> 16);
	dv->rgba[1] = (unsigned char)(colour >> 8);
	dv->rgba[2] = (unsigned char)colour;
	dv->rgba[3] = gl_vertex_alpha ? (unsigned char)gv->a : (unsigned char)(colour >> 24);
	dv->u = gv->tmuvtx[0].sow * tscale;
	dv->v = gv->tmuvtx[0].tow * tscale;

	FillLampVertex(gv, dv);
}

// MAKE_VERTEX. z comes from oow (w buffer emulation).
static void MakeVertex(const GrVertex *gv, GpuVertex *dv)
{
	FillVertex(gv, dv);

	if (gl_depth_bias != 0.0f)
		dv->z = 1.0f - gl_screen_scale64 / (gl_screen_scale / gv->oow + gl_depth_bias);
	else
		dv->z = 1.0f - gv->oow * 64.0f;
}

// MAKE_VERTEX_REAL3D, for the game's own polygons: the bias goes on oow itself
static void MakeVertexReal3D(const GrVertex *gv, GpuVertex *dv)
{
	FillVertex(gv, dv);

	if (gl_depth_bias != 0.0f)
		dv->z = 1.0f - gl_screen_scale64 / (gv->oow + gl_depth_bias);
	else
		dv->z = 1.0f - gv->oow * 64.0f;
}

// Room in the batch of the current texture set
// NOTE: glide2x.c doesn't check, a batch that fills up runs over into the next one
static GpuVertex *BatchVertices(int count)
{
	GpuVertex *v;

	if (gl_vbcount[gl_tset] + count > MAX_VERTICES)
		FlushBatchedPrims();

	v = &gl_vb[gl_tset][gl_vbcount[gl_tset]];

	gl_vbcount[gl_tset] += count;

	return v;
}

static int TextureStageMode(void)
{
	if (!gl_modulate)
		return GPU_DIFFUSE;

	return gl_colorarg_diffuse ? GPU_DIFFUSE_SQUARED : GPU_TEXTURED;
}

static void DrawVertices(int lines, int mode, const GpuVertex *v, int count)
{
	union { float f; int i; } limit;
	float fade_range;
	int far;
	int i;

	SendLfb(gl_back);

	gl_state.lines = lines;
	gl_state.mode = mode;
	gl_state.texture = gl_bound;
	gl_state.smooth = (gl_min_filter != GR_TEXTUREFILTER_POINT_SAMPLED) | (gl_mag_filter != GR_TEXTUREFILTER_POINT_SAMPLED) << 1;
	gl_state.count = gl_query_active;
	gl_state.depth_write = !gl_depth_masked && !gl_query_active;
	gl_state.lit = 0;

	for (i = 0; i < count && !gl_state.lit; i++)
		gl_state.lit = v[i].lit != 0.0f;

	// only what has a vertex on the last stretch pays for the fade
	// NOTE: numbers above 0 compare as integers do, without a branch
	fade_range = gl_state.fade_range;

	if (fade_range > 0.0f && gl_state.fade_scale > 0.0f)
	{
		limit.f = gl_state.fade_scale / gl_state.fade_start;
		far = 0;

		for (i = 0; i < count; i++)
			far |= ((const int *)&v[i].rhw)[0] - limit.i;

		if (far >= 0)
			gl_state.fade_range = 0.0f;
	}

#ifdef HOST_VK
	if (host_skips_drawing())
	{
		gl_state.fade_range = fade_range;
		return;
	}
#endif

	gpu_draw(gl_back, &gl_state, v, count);
	gl_state.fade_range = fade_range;

	gl_lfb_valid[gl_back] = 0;
}

// [A]
// OPENDRIVER_PIXEL_LIGHTS: before a triangle the lamps light (the mark of AddLampLight) is batched,
// gives the shader the lamps as they are now (AddLamp in object.c, in camera space). When they
// changed since the last time, the batches go first with the old ones: the rear view mirror
// inverts the lamps (InvertLamps) while the main view's polygons still wait.
static void SyncLamps(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
#ifdef OPENDRIVER_PIXEL_LIGHTS
	float position[MAX_LAMPS][4];
	float colour[MAX_LAMPS][4];
	int count;
	int i;

	if (a->tmuvtx[1].oow != PIXEL_LAMP_MARK && b->tmuvtx[1].oow != PIXEL_LAMP_MARK && c->tmuvtx[1].oow != PIXEL_LAMP_MARK)
		return;

	count = num_lamps < MAX_LAMPS ? num_lamps : MAX_LAMPS;

	memset(position, 0, sizeof(position));
	memset(colour, 0, sizeof(colour));

	for (i = 0; i < count; i++)
	{
		position[i][0] = lamps[i].position.vx;
		position[i][1] = lamps[i].position.vy;
		position[i][2] = lamps[i].position.vz;
		position[i][3] = lamps[i].scale;

		colour[i][0] = lamps[i].color.vx / 255.0f;
		colour[i][1] = lamps[i].color.vy / 255.0f;
		colour[i][2] = lamps[i].color.vz / 255.0f;
	}

	if (count == gl_lamp_count && memcmp(position, gl_lamp_position, sizeof(position)) == 0 &&
		memcmp(colour, gl_lamp_colour, sizeof(colour)) == 0)
		return;

	FlushBatchedPrims();

	gl_lamp_count = count;
	memcpy(gl_lamp_position, position, sizeof(position));
	memcpy(gl_lamp_colour, colour, sizeof(colour));

	gpu_set_lamps(count, position, colour);
#endif
}

// Draws the triangles batched per texture set (the last one holds untextured ones)
static void FlushBatchedPrims(void)
{
	int tset;

	if (!gl_active)
		return;

	// all the new textures before the first draw, each one ends the render pass
	for (tset = 0; tset < MAX_TEXTURES; tset++)
	{
		if (gl_vbcount[tset] && gl_textures[tset].emulated)
			GetCurrentCopy(tset);
	}

	for (tset = 0; tset < MAX_TEXTURES + 1; tset++)
	{
		if (gl_vbcount[tset])
		{
			if (tset != MAX_TEXTURES)
			{
				gl_bound_copy = gl_textures[tset].emulated ? GetCurrentCopy(tset) : NULL;
				gl_bound = gl_textures[tset].emulated ? (gl_bound_copy ? gl_bound_copy->image : 0) : gl_textures[tset].image;
			}

			DrawVertices(0, tset == MAX_TEXTURES ? GPU_DIFFUSE : TextureStageMode(), gl_vb[tset], gl_vbcount[tset]);

			gl_vbcount[tset] = 0;
		}
	}
}

// A line doesn't wait for the batches and uses the texture state as it is
static void DrawLineVertices(const GpuVertex v[2])
{
	if (gl_bound_copy && gl_bound_copy->stale)
	{
		RefreshCopy(GetEmulatedTexture(gl_bound_copy->tset), gl_bound_copy);
		gl_bound = gl_bound_copy->image;
	}

	DrawVertices(1, TextureStageMode(), v, 2);
}

static void FX_CALL gl_DrawLine(const GrVertex *v1, const GrVertex *v2)
{
	GpuVertex v[2];

	if (gl_active)
	{
		MakeVertex(v1, &v[0]);
		MakeVertex(v2, &v[1]);

		DrawLineVertices(v);
	}
}

static void FX_CALL gl_DrawLine_Real3D(const GrVertex *v1, const GrVertex *v2)
{
	GpuVertex v[2];

	if (gl_active)
	{
		MakeVertexReal3D(v1, &v[0]);
		MakeVertexReal3D(v2, &v[1]);

		DrawLineVertices(v);
	}
}

// A quad as two triangles; nverts is ignored, as on the D3D path
// NOTE: [A] SyncLamps for OPENDRIVER_PIXEL_LIGHTS (the lamps mark all 4 vertices or none)
static void FX_CALL gl_DrawPolygonVertexList(int nverts, const GrVertex vlist[])
{
	GpuVertex *v;

	if (gl_active)
	{
		SyncLamps(&vlist[0], &vlist[1], &vlist[2]);

		v = BatchVertices(6);

		MakeVertex(&vlist[0], &v[0]);
		MakeVertex(&vlist[1], &v[1]);
		MakeVertex(&vlist[2], &v[2]);

		v[3] = v[0];
		v[4] = v[2];

		MakeVertex(&vlist[3], &v[5]);
	}
}

// NOTE: [A] SyncLamps for OPENDRIVER_PIXEL_LIGHTS
static void FX_CALL gl_DrawPolygonVertexList_Real3D(int nverts, const GrVertex vlist[])
{
	GpuVertex *v;

	if (gl_active)
	{
		SyncLamps(&vlist[0], &vlist[1], &vlist[2]);

		v = BatchVertices(6);

		MakeVertexReal3D(&vlist[0], &v[0]);
		MakeVertexReal3D(&vlist[1], &v[1]);
		MakeVertexReal3D(&vlist[2], &v[2]);

		v[3] = v[0];
		v[4] = v[2];

		MakeVertexReal3D(&vlist[3], &v[5]);
	}
}

// Also guDrawTriangleWithClip: the clipping is Vulkan's
// NOTE: [A] SyncLamps for OPENDRIVER_PIXEL_LIGHTS
static void FX_CALL gl_DrawTriangle(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
	GpuVertex *v;

	if (gl_active)
	{
		SyncLamps(a, b, c);

		v = BatchVertices(3);

		MakeVertex(a, &v[0]);
		MakeVertex(b, &v[1]);
		MakeVertex(c, &v[2]);
	}
}

// gDrawTriangle and gDrawTriangleWithClip
// NOTE: [A] SyncLamps for OPENDRIVER_PIXEL_LIGHTS
static void FX_CALL gl_DrawTriangle_Real3D(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
	GpuVertex *v;

	if (gl_active)
	{
		SyncLamps(a, b, c);

		v = BatchVertices(3);

		MakeVertexReal3D(a, &v[0]);
		MakeVertexReal3D(b, &v[1]);
		MakeVertexReal3D(c, &v[2]);
	}
}

//------------------------------------------------------------------------------------------
// What the D3D path leaves empty

static void FX_CALL gl_AADrawLine(const GrVertex *v1, const GrVertex *v2)
{
}

static void FX_CALL gl_AADrawPoint(const GrVertex *pt)
{
}

static void FX_CALL gl_AADrawPolygon(const int nverts, const int ilist[], const GrVertex vlist[])
{
}

static void FX_CALL gl_AADrawPolygonVertexList(const int nverts, const GrVertex vlist[])
{
}

static void FX_CALL gl_AADrawTriangle(const GrVertex *a, const GrVertex *b, const GrVertex *c, FxBool ab_antialias, FxBool bc_antialias, FxBool ca_antialias)
{
}

static void FX_CALL gl_AlphaControlsITRGBLighting(FxBool enable)
{
}

static int FX_CALL gl_BufferNumPending(void)
{
	return 0;
}

static void FX_CALL gl_CheckForRoom(FxI32 n)
{
}

static void FX_CALL gl_ChromakeyMode(GrChromakeyMode_t mode)
{
}

static void FX_CALL gl_ChromakeyValue(GrColor_t value)
{
}

static void FX_CALL gl_ConstantColorValue4(float a, float r, float g, float b)
{
}

static void FX_CALL gl_ConstantColorValue(GrColor_t value)
{
}

static void FX_CALL gl_DisableAllEffects(void)
{
}

static void FX_CALL gl_DitherMode(GrDitherMode_t mode)
{
}

static void FX_CALL gl_DrawPlanarPolygon(int nverts, const int ilist[], const GrVertex vlist[])
{
}

static void FX_CALL gl_DrawPlanarPolygonVertexList(int nverts, const GrVertex vlist[])
{
}

static void FX_CALL gl_DrawPoint(const GrVertex *pt)
{
}

static void FX_CALL gl_DrawPolygon(int nverts, const int ilist[], const GrVertex vlist[])
{
}

// ARGB, the colour format of the device
static void FX_CALL gl_FogColorValue(GrColor_t fogcolor)
{
	if (gl_active)
	{
		FlushBatchedPrims();

		gl_state.fog_colour[0] = ((fogcolor >> 16) & 0xFF) / 255.0f;
		gl_state.fog_colour[1] = ((fogcolor >> 8) & 0xFF) / 255.0f;
		gl_state.fog_colour[2] = (fogcolor & 0xFF) / 255.0f;
	}
}

static void FX_CALL gl_FogMode(GrFogMode_t mode)
{
	if (gl_active)
	{
		FlushBatchedPrims();

		gl_fog_on = mode != GR_FOG_DISABLE;

		UpdateFog();
	}
}

// What is drawn next is all fog colour, whatever its w, for as long as fog is on
void gl_SetFullFog(int full)
{
	if (gl_active)
	{
		FlushBatchedPrims();

		gl_fog_full = full;

		UpdateFog();
	}
}

static void FX_CALL gl_FogTable(const GrFog_t ft[64])
{
	float table[GR_FOG_TABLE_SIZE];
	int i;

	if (gl_active)
	{
		FlushBatchedPrims();

		for (i = 0; i < GR_FOG_TABLE_SIZE; i++)
			table[i] = ft[i] / 255.0f;

		gpu_set_fog(table);
	}
}

static void FX_CALL gl_GammaCorrectionValue(float value)
{
}

static void FX_CALL gl_GlideGetState(GrState *state)
{
}

static void FX_CALL gl_GlideSetState(const GrState *state)
{
}

static void FX_CALL gl_GlideShamelessPlug(const FxBool on)
{
}

static void FX_CALL gl_Hints(GrHint_t hintType, FxU32 hintMask)
{
}

static void FX_CALL gl_LfbConstantAlpha(GrAlpha_t alpha)
{
}

static void FX_CALL gl_LfbConstantDepth(FxU16 depth)
{
}

static FxBool FX_CALL gl_LfbReadRegion(GrBuffer_t src_buffer, FxU32 src_x, FxU32 src_y, FxU32 src_width, FxU32 src_height, FxU32 dst_stride, void *dst_data)
{
	return 0;
}

static void FX_CALL gl_LfbWriteColorFormat(GrColorFormat_t colorFormat)
{
}

static void FX_CALL gl_LfbWriteColorSwizzle(FxBool swizzleBytes, FxBool swapWords)
{
}

static FxBool FX_CALL gl_LfbWriteRegion(GrBuffer_t dst_buffer, FxU32 dst_x, FxU32 dst_y, GrLfbSrcFmt_t src_format, FxU32 src_width, FxU32 src_height, FxI32 src_stride, void *src_data)
{
	return 0;
}

static void FX_CALL gl_RenderBuffer(GrBuffer_t buffer)
{
}

static void FX_CALL gl_ResetTriStats()
{
}

static void FX_CALL gl_Splash(float x, float y, float width, float height, FxU32 frame)
{
}

static void FX_CALL gl_SstIdle(void)
{
}

static FxBool FX_CALL gl_SstIsBusy(void)
{
	return 0;
}

static void FX_CALL gl_SstOrigin(GrOriginLocation_t origin)
{
}

// Only pixelsOut, for the sun in DrawLensFlare: the pixels drawn since gl_SstResetPerfStats, but of
// some frames ago (gpu_counted).
static void FX_CALL gl_SstPerfStats(GrSstPerfStats_t *pStats)
{
	memset(pStats, 0, sizeof(GrSstPerfStats_t));

	if (!gl_query_active)
		return;

	FlushBatchedPrims();

	gl_query_active = 0;

	pStats->pixelsOut = gpu_counted();
}

// NOTE: what is drawn for the count leaves no depth behind (DrawVertices). The square of the sun is a
// little closer than the flare drawn after it, which would lose those pixels.
static void FX_CALL gl_SstResetPerfStats(void)
{
	if (!gl_active || gl_query_active)
		return;

	FlushBatchedPrims();

	gl_query_active = 1;
}

static void FX_CALL gl_SstSelect(int which_sst)
{
}

static FxU32 FX_CALL gl_SstStatus(void)
{
	return 0;
}

static FxBool FX_CALL gl_SstVRetraceOn(void)
{
	return 0;
}

static FxU32 FX_CALL gl_SstVideoLine(void)
{
	return 0;
}

static FxU32 FX_CALL gl_TexCalcMemRequired(GrLOD_t lodmin, GrLOD_t lodmax, GrAspectRatio_t aspect, GrTextureFormat_t fmt)
{
	return 0;
}

static void FX_CALL gl_TexClampMode(GrChipID_t tmu, GrTextureClampMode_t s_clampmode, GrTextureClampMode_t t_clampmode)
{
}

static void FX_CALL gl_TexCombine(GrChipID_t tmu, GrCombineFunction_t rgb_function, GrCombineFactor_t rgb_factor, GrCombineFunction_t alpha_function, GrCombineFactor_t alpha_factor, FxBool rgb_invert, FxBool alpha_invert)
{
}

static void FX_CALL gl_TexCombineFunction(GrChipID_t tmu, GrTextureCombineFnc_t fnc)
{
}

static void FX_CALL gl_TexDetailControl(GrChipID_t tmu, int lod_bias, FxU8 detail_scale, float detail_max)
{
}

static void FX_CALL gl_TexDownloadMipMapLevel(GrChipID_t tmu, FxU32 startAddress, GrLOD_t thisLod, GrLOD_t largeLod, GrAspectRatio_t aspectRatio, GrTextureFormat_t format, FxU32 evenOdd, void *data)
{
}

static void FX_CALL gl_TexDownloadMipMapLevelPartial(GrChipID_t tmu, FxU32 startAddress, GrLOD_t thisLod, GrLOD_t largeLod, GrAspectRatio_t aspectRatio, GrTextureFormat_t format, FxU32 evenOdd, void *data, int start, int end)
{
}

static void FX_CALL gl_TexDownloadTablePartial(GrChipID_t tmu, GrTexTable_t type, void *data, int start, int end)
{
}

static void FX_CALL gl_TexLodBiasValue(GrChipID_t tmu, float bias)
{
}

static FxU32 FX_CALL gl_TexMinAddress(GrChipID_t tmu)
{
	return 0;
}

static void FX_CALL gl_TexMipMapMode(GrChipID_t tmu, GrMipMapMode_t mode, FxBool lodBlend)
{
}

static void FX_CALL gl_TexMultibase(GrChipID_t tmu, FxBool enable)
{
}

static void FX_CALL gl_TexMultibaseAddress(GrChipID_t tmu, GrTexBaseRange_t range, FxU32 startAddress, FxU32 evenOdd, GrTexInfo *info)
{
}

static void FX_CALL gl_TexNCCTable(GrChipID_t tmu, GrNCCTable_t table)
{
}

static FxU32 FX_CALL gl_TexTextureMemRequired(FxU32 evenOdd, GrTexInfo *info)
{
	return 0;
}

static void FX_CALL gl_TriStats(FxU32 *trisProcessed, FxU32 *trisDrawn)
{
}

static FxBool FX_CALL glgu_3dfGetInfo(const char *filename, Gu3dfInfo *info)
{
	return 0;
}

static FxBool FX_CALL glgu_3dfLoad(const char *filename, Gu3dfInfo *data)
{
	return 0;
}

static void FX_CALL glgu_AADrawTriangleWithClip(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
}

static void FX_CALL glgu_AlphaSource(GrAlphaSource_t mode)
{
}

static void FX_CALL glgu_ColorCombineFunction(GrColorCombineFnc_t fnc)
{
}

static void FX_CALL glgu_DrawPolygonVertexListWithClip(int nverts, const GrVertex vlist[])
{
}

static int FX_CALL glgu_EncodeRLE16(void *dst, void *src, FxU32 width, FxU32 height)
{
	return 0;
}

static FxU16 FX_CALL glgu_EndianSwapBytes(FxU16 value)
{
	return 0;
}

static FxU32 FX_CALL glgu_EndianSwapWords(FxU32 value)
{
	return 0;
}

static float FX_CALL glgu_FogTableIndexToW(int i)
{
	return (float)(pow(2.0, 3.0 + (double)(i >> 2)) / (double)(8 - (i & 3)));
}

static void FX_CALL glgu_FogGenerateExp2(GrFog_t fogtable[64], float density)
{
}

// As in the Glide utilities: scaled so that the last entry is all fog
static void FX_CALL glgu_FogGenerateExp(GrFog_t fogtable[64], float density)
{
	float scale;
	float fog;
	int i;

	scale = 255.0f / (1.0f - (float)exp(-density * glgu_FogTableIndexToW(GR_FOG_TABLE_SIZE - 1)));

	for (i = 0; i < GR_FOG_TABLE_SIZE; i++)
	{
		fog = (1.0f - (float)exp(-density * glgu_FogTableIndexToW(i))) * scale;

		if (fog > 255.0f)
			fog = 255.0f;

		fogtable[i] = (GrFog_t)fog;
	}
}

static void FX_CALL glgu_FogGenerateLinear(GrFog_t fogtable[64], float nearZ, float farZ)
{
}

static GrMipMapId_t FX_CALL glgu_TexAllocateMemory(GrChipID_t tmu, FxU8 odd_even_mask, int width, int height, GrTextureFormat_t fmt, GrMipMapMode_t mm_mode, GrLOD_t smallest_lod, GrLOD_t largest_lod, GrAspectRatio_t aspect, GrTextureClampMode_t s_clamp_mode, GrTextureClampMode_t t_clamp_mode, GrTextureFilterMode_t minfilter_mode, GrTextureFilterMode_t magfilter_mode, float lod_bias, FxBool trilinear)
{
	return 0;
}

static FxBool FX_CALL glgu_TexChangeAttributes(GrMipMapId_t mmid, int width, int height, GrTextureFormat_t fmt, GrMipMapMode_t mm_mode, GrLOD_t smallest_lod, GrLOD_t largest_lod, GrAspectRatio_t aspect, GrTextureClampMode_t s_clamp_mode, GrTextureClampMode_t t_clamp_mode, GrTextureFilterMode_t minFilterMode, GrTextureFilterMode_t magFilterMode)
{
	return 0;
}

static void FX_CALL glgu_TexCombineFunction(GrChipID_t tmu, GrTextureCombineFnc_t fnc)
{
}

static FxU16 * FX_CALL glgu_TexCreateColorMipMap(void)
{
	return 0;
}

static void FX_CALL glgu_TexDownloadMipMap(GrMipMapId_t mmid, const void *src, const GuNccTable *table)
{
}

static void FX_CALL glgu_TexDownloadMipMapLevel(GrMipMapId_t mmid, GrLOD_t lod, const void **src)
{
}

static GrMipMapId_t FX_CALL glgu_TexGetCurrentMipMap(GrChipID_t tmu)
{
	return 0;
}

static GrMipMapInfo * FX_CALL glgu_TexGetMipMapInfo(GrMipMapId_t mmid)
{
	return 0;
}

static FxU32 FX_CALL glgu_TexMemQueryAvail(GrChipID_t tmu)
{
	return 0;
}

static void FX_CALL glgu_TexMemReset(void)
{
}

static void FX_CALL glgu_TexSource(GrMipMapId_t id)
{
}

static void FX_CALL gl_GlideInit(void)
{
}

//------------------------------------------------------------------------------------------
// The device

// Fills the pointer table
int UseGLDevice(void)
{
	int i;

	grAADrawLine = gl_AADrawLine;
	grAADrawPoint = gl_AADrawPoint;
	grAADrawPolygon = gl_AADrawPolygon;
	grAADrawPolygonVertexList = gl_AADrawPolygonVertexList;
	grAADrawTriangle = gl_AADrawTriangle;
	grAlphaBlendFunction = gl_AlphaBlendFunction;
	grAlphaCombine = gl_AlphaCombine;
	grAlphaControlsITRGBLighting = gl_AlphaControlsITRGBLighting;
	grAlphaTestFunction = gl_AlphaTestFunction;
	grAlphaTestReferenceValue = gl_AlphaTestReferenceValue;
	grBufferClear = gl_BufferClear;
	grBufferNumPending = gl_BufferNumPending;
	grBufferSwap = gl_BufferSwap;
	grCheckForRoom = gl_CheckForRoom;
	grChromakeyMode = gl_ChromakeyMode;
	grChromakeyValue = gl_ChromakeyValue;
	grClipWindow = gl_ClipWindow;
	grColorCombine = gl_ColorCombine;
	grColorMask = gl_ColorMask;
	grConstantColorValue4 = gl_ConstantColorValue4;
	grConstantColorValue = gl_ConstantColorValue;
	grCullMode = gl_CullMode;
	grDepthBiasLevel = gl_DepthBiasLevel;
	grDepthBufferFunction = gl_DepthBufferFunction;
	grDepthBufferMode = gl_DepthBufferMode;
	grDepthMask = gl_DepthMask;
	grDisableAllEffects = gl_DisableAllEffects;
	grDitherMode = gl_DitherMode;
	grDrawLine = gl_DrawLine;
	grDrawPlanarPolygon = gl_DrawPlanarPolygon;
	grDrawPlanarPolygonVertexList = gl_DrawPlanarPolygonVertexList;
	grDrawPoint = gl_DrawPoint;
	grDrawPolygon = gl_DrawPolygon;
	grDrawPolygonVertexList = gl_DrawPolygonVertexList;
	grDrawTriangle = gl_DrawTriangle;
	grFogColorValue = gl_FogColorValue;
	grFogMode = gl_FogMode;
	grFogTable = gl_FogTable;
	grGammaCorrectionValue = gl_GammaCorrectionValue;
	grGlideGetState = gl_GlideGetState;
	grGlideGetVersion = gl_GlideGetVersion;
	grGlideSetState = gl_GlideSetState;
	grGlideShamelessPlug = gl_GlideShamelessPlug;
	grHints = gl_Hints;
	grLfbConstantAlpha = gl_LfbConstantAlpha;
	grLfbConstantDepth = gl_LfbConstantDepth;
	gr_LfbLock = gl_LfbLock;
	grLfbReadRegion = gl_LfbReadRegion;
	gr_LfbUnlock = gl_LfbUnlock;
	grLfbWriteColorFormat = gl_LfbWriteColorFormat;
	grLfbWriteColorSwizzle = gl_LfbWriteColorSwizzle;
	grLfbWriteRegion = gl_LfbWriteRegion;
	grRenderBuffer = gl_RenderBuffer;
	grResetTriStats = gl_ResetTriStats;
	grSplash = gl_Splash;
	grSstIdle = gl_SstIdle;
	grSstIsBusy = gl_SstIsBusy;
	grSstOrigin = gl_SstOrigin;
	grSstPerfStats = gl_SstPerfStats;
	grSstQueryBoards = gl_SstQueryBoards;
	grSstResetPerfStats = gl_SstResetPerfStats;
	grSstScreenHeight = gl_SstScreenHeight;
	grSstScreenWidth = gl_SstScreenWidth;
	grSstSelect = gl_SstSelect;
	grSstStatus = gl_SstStatus;
	grSstVRetraceOn = gl_SstVRetraceOn;
	grSstVideoLine = gl_SstVideoLine;
	grTexCalcMemRequired = gl_TexCalcMemRequired;
	grTexClampMode = gl_TexClampMode;
	grTexCombine = gl_TexCombine;
	grTexCombineFunction = gl_TexCombineFunction;
	grTexDetailControl = gl_TexDetailControl;
	grTexDownloadMipMap = gl_TexDownloadMipMap;
	grTexDownloadMipMapLevel = gl_TexDownloadMipMapLevel;
	grTexDownloadMipMapLevelPartial = gl_TexDownloadMipMapLevelPartial;
	grTexDownloadTable = gl_TexDownloadTable;
	grTexDownloadTablePartial = gl_TexDownloadTablePartial;
	grTexFilterMode = gl_TexFilterMode;
	grTexLodBiasValue = gl_TexLodBiasValue;
	grTexMaxAddress = gl_TexMaxAddress;
	grTexMinAddress = gl_TexMinAddress;
	grTexMipMapMode = gl_TexMipMapMode;
	grTexMultibase = gl_TexMultibase;
	grTexMultibaseAddress = gl_TexMultibaseAddress;
	grTexNCCTable = gl_TexNCCTable;
	grTexSource = gl_TexSource;
	grTexTextureMemRequired = gl_TexTextureMemRequired;
	grTriStats = gl_TriStats;
	gu3dfGetInfo = glgu_3dfGetInfo;
	gu3dfLoad = glgu_3dfLoad;
	guAADrawTriangleWithClip = glgu_AADrawTriangleWithClip;
	guAlphaSource = glgu_AlphaSource;
	guColorCombineFunction = glgu_ColorCombineFunction;
	guDrawPolygonVertexListWithClip = glgu_DrawPolygonVertexListWithClip;
	guDrawTriangleWithClip = gl_DrawTriangle;
	guEncodeRLE16 = glgu_EncodeRLE16;
	guEndianSwapBytes = glgu_EndianSwapBytes;
	guEndianSwapWords = glgu_EndianSwapWords;
	guFogGenerateExp2 = glgu_FogGenerateExp2;
	guFogGenerateExp = glgu_FogGenerateExp;
	guFogGenerateLinear = glgu_FogGenerateLinear;
	guFogTableIndexToW = glgu_FogTableIndexToW;
	guTexAllocateMemory = glgu_TexAllocateMemory;
	guTexChangeAttributes = glgu_TexChangeAttributes;
	guTexCombineFunction = glgu_TexCombineFunction;
	guTexCreateColorMipMap = glgu_TexCreateColorMipMap;
	gu_TexDownloadMipMap = glgu_TexDownloadMipMap;
	guTexDownloadMipMapLevel = glgu_TexDownloadMipMapLevel;
	guTexGetCurrentMipMap = glgu_TexGetCurrentMipMap;
	guTexGetMipMapInfo = glgu_TexGetMipMapInfo;
	guTexMemQueryAvail = glgu_TexMemQueryAvail;
	guTexMemReset = glgu_TexMemReset;
	guTexSource = glgu_TexSource;
	gr_GlideInit = gl_GlideInit;
	gr_GlideShutdown = gl_GlideShutdown;
	gr_SstQueryHardware = gl_SstQueryHardware;
	gr_SstWinOpen = gl_SstWinOpen;
	gr_SstWinClose = gl_SstWinClose;
	gr_SstControl = gl_SstControl;

	gDrawLine = gl_DrawLine_Real3D;
	gDrawPolygonVertexList = gl_DrawPolygonVertexList_Real3D;
	gDrawTriangle = gl_DrawTriangle_Real3D;
	gDrawTriangleWithClip = gl_DrawTriangle_Real3D;

	for (i = 0; i < 65536; i++)
		gl_texlookup16[i] = (unsigned short)i;

	return 1;
}

// ARGB1555
void gl_GetHWSettings(HARDWARE_SETTINGS *settings)
{
	settings->rbits = 3;
	settings->rshift = 10;
	settings->gbits = 3;
	settings->gshift = 5;
	settings->bbits = 3;
	settings->bshift = 0;
	settings->abits = 7;
	settings->ashift = 15;
	settings->emulate_8bit = 1;
	settings->device_flags = -1;
	settings->texlookup16 = gl_texlookup16;
}
