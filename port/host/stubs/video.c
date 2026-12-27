/* The OpenGL Glide device (D3DGlide/glide_gl.c) replaced: nothing is drawn. Only the linear frame
 * buffer is real, so that what the game writes there itself (menus, loading screens) can be saved
 * (HOST_SHOT, host.h). The empty entries were generated from D3DGlide/glide_ptrs.h. */
#include <stdlib.h>
#include <string.h>
#include "D3DGlide/system.h"
#include "D3DGlide/glide_gl.h"
#include "D3DGlide/glide_ptrs.h"
#include "dr_globals.h"
#include "Engine/3dfx/gfxinit.h"
#include "host.h"

static unsigned int *s_lfb;
static int s_width, s_height, s_depth = 32;
static unsigned short s_lookup16[65536];

static void resize(int width, int height)
{
	free(s_lfb);
	s_lfb = calloc(width * height, 4);
	s_width = width;
	s_height = height;
}

/* What is drawn goes to the trace (trace.c). */
static void call(const char *name, int value) { trace_call('d', name, 1, &value, 0, NULL); }

static void trace_texture(const char *name, FxU32 address, GrTexInfo *info, int tset)
{
	int v[] = { address, info->format, info->largeLod, tset };

	trace_call('t', name, 4, v, 0, NULL);
	trace_data('t', "texels", info->data, info->format == GR_TEXFMT_P_8 ? 1 : 2, 65536);
}

static void vertex(const GrVertex *v)
{
	float f[] = { v->x, v->y, v->r, v->g, v->b, v->a, v->ooz, v->oow, v->tmuvtx[0].sow, v->tmuvtx[0].tow };

	trace_call('d', "v", 0, NULL, 10, f);
}

static void FX_CALL s_grAADrawLine(const GrVertex *v1, const GrVertex *v2)
{
	call("grAADrawLine", 0);
	vertex(v1);
	vertex(v2);
}

static void FX_CALL s_grAADrawPoint(const GrVertex *pt)
{
	call("grAADrawPoint", 0);
	vertex(pt);
}

static void FX_CALL s_grAADrawPolygon(const int nverts, const int ilist[], const GrVertex vlist[])
{
	call("grAADrawPolygon", nverts);
	for (int i = 0; i < nverts; i++)
		vertex(&vlist[ilist[i]]);
}

static void FX_CALL s_grAADrawPolygonVertexList(const int nverts, const GrVertex vlist[])
{
	call("grAADrawPolygonVertexList", nverts);
	for (int i = 0; i < nverts; i++)
		vertex(&vlist[i]);
}

static void FX_CALL s_grAADrawTriangle(const GrVertex *a, const GrVertex *b, const GrVertex *c, FxBool ab_antialias, FxBool bc_antialias, FxBool ca_antialias)
{
	call("grAADrawTriangle", 0);
	vertex(a);
	vertex(b);
	vertex(c);
}

static void FX_CALL s_grAlphaBlendFunction(GrAlphaBlendFnc_t rgb_sf, GrAlphaBlendFnc_t rgb_df, GrAlphaBlendFnc_t alpha_sf, GrAlphaBlendFnc_t alpha_df)
{
	int v[] = { rgb_sf, rgb_df, alpha_sf, alpha_df };
	trace_call('d', "grAlphaBlendFunction", 4, v, 0, NULL);
}

static void FX_CALL s_grAlphaCombine(GrCombineFunction_t function, GrCombineFactor_t factor, GrCombineLocal_t local, GrCombineOther_t other, FxBool invert)
{
	int v[] = { function, factor, local, other, invert };
	trace_call('d', "grAlphaCombine", 5, v, 0, NULL);
}

static void FX_CALL s_grAlphaControlsITRGBLighting(FxBool enable) {}
static void FX_CALL s_grAlphaTestFunction(GrCmpFnc_t function) {}
static void FX_CALL s_grAlphaTestReferenceValue(GrAlpha_t value) {}
static void FX_CALL s_grBufferClear(GrColor_t color, GrAlpha_t alpha, FxU16 depth) {}
static int FX_CALL s_grBufferNumPending(void) { return 0; }
static void FX_CALL s_grCheckForRoom(FxI32 n) {}
static void FX_CALL s_grChromakeyMode(GrChromakeyMode_t mode) {}
static void FX_CALL s_grChromakeyValue(GrColor_t value) {}
static void FX_CALL s_grClipWindow(FxU32 minx, FxU32 miny, FxU32 maxx, FxU32 maxy) {}
static void FX_CALL s_grColorCombine(GrCombineFunction_t function, GrCombineFactor_t factor, GrCombineLocal_t local, GrCombineOther_t other, FxBool invert) {}
static void FX_CALL s_grColorMask(FxBool rgb, FxBool a) {}
static void FX_CALL s_grConstantColorValue4(float a, float r, float g, float b)
{
	float v[] = { a, r, g, b };
	trace_call('d', "grConstantColorValue4", 0, NULL, 4, v);
}

static void FX_CALL s_grConstantColorValue(GrColor_t value)
{
	call("grConstantColorValue", value);
}

static void FX_CALL s_grCullMode(GrCullMode_t mode) {}
static void FX_CALL s_grDepthBiasLevel(FxI16 level) {}
static void FX_CALL s_grDepthBufferFunction(GrCmpFnc_t function) {}
static void FX_CALL s_grDepthBufferMode(GrDepthBufferMode_t mode) {}
static void FX_CALL s_grDepthMask(FxBool mask) {}
static void FX_CALL s_grDisableAllEffects(void) {}
static void FX_CALL s_grDitherMode(GrDitherMode_t mode) {}
static void FX_CALL s_grDrawLine(const GrVertex *v1, const GrVertex *v2)
{
	call("grDrawLine", 0);
	vertex(v1);
	vertex(v2);
}

static void FX_CALL s_grDrawPlanarPolygon(int nverts, const int ilist[], const GrVertex vlist[])
{
	call("grDrawPlanarPolygon", nverts);
	for (int i = 0; i < nverts; i++)
		vertex(&vlist[ilist[i]]);
}

static void FX_CALL s_grDrawPlanarPolygonVertexList(int nverts, const GrVertex vlist[])
{
	call("grDrawPlanarPolygonVertexList", nverts);
	for (int i = 0; i < nverts; i++)
		vertex(&vlist[i]);
}

static void FX_CALL s_grDrawPoint(const GrVertex *pt)
{
	call("grDrawPoint", 0);
	vertex(pt);
}

static void FX_CALL s_grDrawPolygon(int nverts, const int ilist[], const GrVertex vlist[])
{
	call("grDrawPolygon", nverts);
	for (int i = 0; i < nverts; i++)
		vertex(&vlist[ilist[i]]);
}

static void FX_CALL s_grDrawPolygonVertexList(int nverts, const GrVertex vlist[])
{
	call("grDrawPolygonVertexList", nverts);
	for (int i = 0; i < nverts; i++)
		vertex(&vlist[i]);
}

static void FX_CALL s_grDrawTriangle(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
	call("grDrawTriangle", 0);
	vertex(a);
	vertex(b);
	vertex(c);
}

static void FX_CALL s_grFogColorValue(GrColor_t fogcolor) {}
static void FX_CALL s_grFogMode(GrFogMode_t mode) {}
static void FX_CALL s_grFogTable(const GrFog_t ft[64]) {}
static void FX_CALL s_grGammaCorrectionValue(float value) {}
static void FX_CALL s_grGlideGetState(GrState *state) {}
static void FX_CALL s_grGlideGetVersion(char version[80]) {}
static void FX_CALL s_grGlideSetState(const GrState *state) {}
static void FX_CALL s_grGlideShamelessPlug(const FxBool on) {}
static void FX_CALL s_grHints(GrHint_t hintType, FxU32 hintMask) {}
static void FX_CALL s_grLfbConstantAlpha(GrAlpha_t alpha) {}
static void FX_CALL s_grLfbConstantDepth(FxU16 depth) {}
static FxBool FX_CALL s_grLfbReadRegion(GrBuffer_t src_buffer, FxU32 src_x, FxU32 src_y, FxU32 src_width, FxU32 src_height, FxU32 dst_stride, void *dst_data) { return 0; }
static void FX_CALL s_grLfbWriteColorFormat(GrColorFormat_t colorFormat) {}
static void FX_CALL s_grLfbWriteColorSwizzle(FxBool swizzleBytes, FxBool swapWords) {}
static FxBool FX_CALL s_grLfbWriteRegion(GrBuffer_t dst_buffer, FxU32 dst_x, FxU32 dst_y, GrLfbSrcFmt_t src_format, FxU32 src_width, FxU32 src_height, FxI32 src_stride, void *src_data) { return 0; }
static void FX_CALL s_grRenderBuffer(GrBuffer_t buffer) {}
static void FX_CALL s_grResetTriStats(void) {}
static void FX_CALL s_grSplash(float x, float y, float width, float height, FxU32 frame) {}
static void FX_CALL s_grSstIdle(void) {}
static FxBool FX_CALL s_grSstIsBusy(void) { return 0; }
static void FX_CALL s_grSstOrigin(GrOriginLocation_t origin) {}
static void FX_CALL s_grSstPerfStats(GrSstPerfStats_t *pStats) {}
static void FX_CALL s_grSstResetPerfStats(void) {}
static void FX_CALL s_grSstSelect(int which_sst) {}
static FxU32 FX_CALL s_grSstStatus(void) { return 0; }
static FxBool FX_CALL s_grSstVRetraceOn(void) { return 0; }
static FxU32 FX_CALL s_grSstVideoLine(void) { return 0; }
static FxU32 FX_CALL s_grTexCalcMemRequired(GrLOD_t lodmin, GrLOD_t lodmax, GrAspectRatio_t aspect, GrTextureFormat_t fmt) { return 0; }
static void FX_CALL s_grTexClampMode(GrChipID_t tmu, GrTextureClampMode_t s_clampmode, GrTextureClampMode_t t_clampmode) {}
static void FX_CALL s_grTexCombine(GrChipID_t tmu, GrCombineFunction_t rgb_function, GrCombineFactor_t rgb_factor, GrCombineFunction_t alpha_function, GrCombineFactor_t alpha_factor, FxBool rgb_invert, FxBool alpha_invert) {}
static void FX_CALL s_grTexCombineFunction(GrChipID_t tmu, GrTextureCombineFnc_t fnc) {}
static void FX_CALL s_grTexDetailControl(GrChipID_t tmu, int lod_bias, FxU8 detail_scale, float detail_max) {}
static void FX_CALL s_grTexDownloadMipMap(GrChipID_t tmu, FxU32 startAddress, FxU32 evenOdd, GrTexInfo *info) { trace_texture("grTexDownloadMipMap", startAddress, info, -1); }
static void FX_CALL s_grTexDownloadMipMapLevel(GrChipID_t tmu, FxU32 startAddress, GrLOD_t thisLod, GrLOD_t largeLod, GrAspectRatio_t aspectRatio, GrTextureFormat_t format, FxU32 evenOdd, void *data) {}
static void FX_CALL s_grTexDownloadMipMapLevelPartial(GrChipID_t tmu, FxU32 startAddress, GrLOD_t thisLod, GrLOD_t largeLod, GrAspectRatio_t aspectRatio, GrTextureFormat_t format, FxU32 evenOdd, void *data, int start, int end) {}
static void FX_CALL s_grTexDownloadTable(GrChipID_t tmu, GrTexTable_t type, void *data) {}
static void FX_CALL s_grTexDownloadTablePartial(GrChipID_t tmu, GrTexTable_t type, void *data, int start, int end) {}
static void FX_CALL s_grTexFilterMode(GrChipID_t tmu, GrTextureFilterMode_t minfilter_mode, GrTextureFilterMode_t magfilter_mode) {}
static void FX_CALL s_grTexLodBiasValue(GrChipID_t tmu, float bias) {}
static FxU32 FX_CALL s_grTexMinAddress(GrChipID_t tmu) { return 0; }
static void FX_CALL s_grTexMipMapMode(GrChipID_t tmu, GrMipMapMode_t mode, FxBool lodBlend) {}
static void FX_CALL s_grTexMultibase(GrChipID_t tmu, FxBool enable) {}
static void FX_CALL s_grTexMultibaseAddress(GrChipID_t tmu, GrTexBaseRange_t range, FxU32 startAddress, FxU32 evenOdd, GrTexInfo *info) { trace_texture("grTexDownloadMipMap", startAddress, info, -1); }
static void FX_CALL s_grTexNCCTable(GrChipID_t tmu, GrNCCTable_t table) {}
static void FX_CALL s_grTexSource(GrChipID_t tmu, FxU32 startAddress, FxU32 evenOdd, GrTexInfo *info)
{
	call("grTexSource", startAddress);
}

static FxU32 FX_CALL s_grTexTextureMemRequired(FxU32 evenOdd, GrTexInfo *info) { return 0; }
static void FX_CALL s_grTriStats(FxU32 *trisProcessed, FxU32 *trisDrawn) {}
static FxBool FX_CALL s_gu3dfGetInfo(const char *filename, Gu3dfInfo *info) { return 0; }
static FxBool FX_CALL s_gu3dfLoad(const char *filename, Gu3dfInfo *data) { return 0; }
static void FX_CALL s_guAADrawTriangleWithClip(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
	call("guAADrawTriangleWithClip", 0);
	vertex(a);
	vertex(b);
	vertex(c);
}

static void FX_CALL s_guAlphaSource(GrAlphaSource_t mode) {}
static void FX_CALL s_guColorCombineFunction(GrColorCombineFnc_t fnc) {}
static void FX_CALL s_guDrawPolygonVertexListWithClip(int nverts, const GrVertex vlist[])
{
	call("guDrawPolygonVertexListWithClip", nverts);
	for (int i = 0; i < nverts; i++)
		vertex(&vlist[i]);
}

static void FX_CALL s_guDrawTriangleWithClip(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
	call("guDrawTriangleWithClip", 0);
	vertex(a);
	vertex(b);
	vertex(c);
}

static int FX_CALL s_guEncodeRLE16(void *dst, void *src, FxU32 width, FxU32 height) { return 0; }
static FxU16 FX_CALL s_guEndianSwapBytes(FxU16 value) { return 0; }
static FxU32 FX_CALL s_guEndianSwapWords(FxU32 value) { return 0; }
static void FX_CALL s_guFogGenerateExp2(GrFog_t fogtable[64], float density) {}
static void FX_CALL s_guFogGenerateExp(GrFog_t fogtable[64], float density) {}
static void FX_CALL s_guFogGenerateLinear(GrFog_t fogtable[64], float nearZ, float farZ) {}
static float FX_CALL s_guFogTableIndexToW(int i) { return 0; }
static GrMipMapId_t FX_CALL s_guTexAllocateMemory(GrChipID_t tmu, FxU8 odd_even_mask, int width, int height, GrTextureFormat_t fmt, GrMipMapMode_t mm_mode, GrLOD_t smallest_lod, GrLOD_t largest_lod, GrAspectRatio_t aspect, GrTextureClampMode_t s_clamp_mode, GrTextureClampMode_t t_clamp_mode, GrTextureFilterMode_t minfilter_mode, GrTextureFilterMode_t magfilter_mode, float lod_bias, FxBool trilinear) { return 0; }
static FxBool FX_CALL s_guTexChangeAttributes(GrMipMapId_t mmid, int width, int height, GrTextureFormat_t fmt, GrMipMapMode_t mm_mode, GrLOD_t smallest_lod, GrLOD_t largest_lod, GrAspectRatio_t aspect, GrTextureClampMode_t s_clamp_mode, GrTextureClampMode_t t_clamp_mode, GrTextureFilterMode_t minFilterMode, GrTextureFilterMode_t magFilterMode) { return 0; }
static void FX_CALL s_guTexCombineFunction(GrChipID_t tmu, GrTextureCombineFnc_t fnc) {}
static FxU16 * FX_CALL s_guTexCreateColorMipMap(void) { return 0; }
static void FX_CALL s_gu_TexDownloadMipMap(GrMipMapId_t mmid, const void *src, const GuNccTable *table) {}
static void FX_CALL s_guTexDownloadMipMapLevel(GrMipMapId_t mmid, GrLOD_t lod, const void **src) {}
static GrMipMapId_t FX_CALL s_guTexGetCurrentMipMap(GrChipID_t tmu) { return 0; }
static GrMipMapInfo * FX_CALL s_guTexGetMipMapInfo(GrMipMapId_t mmid) { return 0; }
static FxU32 FX_CALL s_guTexMemQueryAvail(GrChipID_t tmu) { return 0; }
static void FX_CALL s_guTexMemReset(void) {}
static void FX_CALL s_guTexSource(GrMipMapId_t id) {}
static void FX_CALL s_gr_GlideInit(void) {}
static void FX_CALL s_gr_GlideShutdown(void) {}
static void FX_CALL s_gr_SstWinClose(void) {}
static void FX_CALL s_gDrawLine(const GrVertex *v1, const GrVertex *v2)
{
	call("gDrawLine", 0);
	vertex(v1);
	vertex(v2);
}

static void FX_CALL s_gDrawPolygonVertexList(int nverts, const GrVertex vlist[])
{
	call("gDrawPolygonVertexList", nverts);
	for (int i = 0; i < nverts; i++)
		vertex(&vlist[i]);
}

static void FX_CALL s_gDrawTriangle(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
	call("gDrawTriangle", 0);
	vertex(a);
	vertex(b);
	vertex(c);
}

static void FX_CALL s_gDrawTriangleWithClip(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
	call("gDrawTriangleWithClip", 0);
	vertex(a);
	vertex(b);
	vertex(c);
}


static FxBool FX_CALL s_gr_SstWinOpen(FxU32 hWnd, GrScreenResolution_t res, GrScreenRefresh_t rate,
	GrColorFormat_t format, GrOriginLocation_t origin, int colour, int aux)
{
	resize(display_width, display_height);
	return FXTRUE;
}

static int s_locked;	/* the CPU may have drawn since the last swap */

static void trace_swap(void)
{
	if (trace_on)
		trace_frame(host_frames() + 1, s_locked ? s_lfb : NULL, s_width * s_height, s_depth);
	s_locked = 0;
}

static void FX_CALL s_grBufferSwap(int swap_interval)
{
	trace_swap();
	host_frame(s_lfb, s_width, s_height, s_depth);
}

static FxBool FX_CALL s_gr_LfbLock(GrLock_t type, GrBuffer_t buffer, GrLfbWriteMode_t mode,
	GrOriginLocation_t origin, FxBool pipeline, GrLfbInfo_t *info)
{
	if (!s_lfb)
		return FXFALSE;
	s_locked = 1;
	s_depth = mode == GR_LFBWRITEMODE_8888 ? 32 : 16;
	info->lfbPtr = s_lfb;
	info->strideInBytes = s_width * (s_depth / 8);
	info->writeMode = mode == GR_LFBWRITEMODE_8888 ? mode : GR_LFBWRITEMODE_565;
	info->origin = GR_ORIGIN_UPPER_LEFT;
	return FXTRUE;
}

static FxBool FX_CALL s_gr_LfbUnlock(GrLock_t type, GrBuffer_t buffer) { return FXTRUE; }

static FxBool FX_CALL s_gr_SstQueryHardware(GrHwConfiguration *hw)
{
	memset(hw, 0, sizeof(*hw));
	hw->num_sst = 1;
	hw->SSTs[0].type = GR_SSTTYPE_VOODOO;
	hw->SSTs[0].sstBoard.VoodooConfig.fbRam = 2;
	hw->SSTs[0].sstBoard.VoodooConfig.fbiRev = 2;
	hw->SSTs[0].sstBoard.VoodooConfig.nTexelfx = 1;
	hw->SSTs[0].sstBoard.VoodooConfig.tmuConfig[0].tmuRev = 1;
	hw->SSTs[0].sstBoard.VoodooConfig.tmuConfig[0].tmuRam = 2;
	return FXTRUE;
}

static FxBool FX_CALL s_grSstQueryBoards(GrHwConfiguration *hw) { return s_gr_SstQueryHardware(hw); }
static FxU32 FX_CALL s_grSstScreenWidth(void) { return s_width; }
static FxU32 FX_CALL s_grSstScreenHeight(void) { return s_height; }
static FxBool FX_CALL s_gr_SstControl(FxU32 code) { return FXTRUE; }
static FxU32 FX_CALL s_grTexMaxAddress(GrChipID_t tmu) { return tmu == GR_TMU0 ? 0x1FFFF8 : 0; }

int UseGLDevice(void)
{
	int i;

	grAADrawLine = s_grAADrawLine;
	grAADrawPoint = s_grAADrawPoint;
	grAADrawPolygon = s_grAADrawPolygon;
	grAADrawPolygonVertexList = s_grAADrawPolygonVertexList;
	grAADrawTriangle = s_grAADrawTriangle;
	grAlphaBlendFunction = s_grAlphaBlendFunction;
	grAlphaCombine = s_grAlphaCombine;
	grAlphaControlsITRGBLighting = s_grAlphaControlsITRGBLighting;
	grAlphaTestFunction = s_grAlphaTestFunction;
	grAlphaTestReferenceValue = s_grAlphaTestReferenceValue;
	grBufferClear = s_grBufferClear;
	grBufferNumPending = s_grBufferNumPending;
	grBufferSwap = s_grBufferSwap;
	grCheckForRoom = s_grCheckForRoom;
	grChromakeyMode = s_grChromakeyMode;
	grChromakeyValue = s_grChromakeyValue;
	grClipWindow = s_grClipWindow;
	grColorCombine = s_grColorCombine;
	grColorMask = s_grColorMask;
	grConstantColorValue4 = s_grConstantColorValue4;
	grConstantColorValue = s_grConstantColorValue;
	grCullMode = s_grCullMode;
	grDepthBiasLevel = s_grDepthBiasLevel;
	grDepthBufferFunction = s_grDepthBufferFunction;
	grDepthBufferMode = s_grDepthBufferMode;
	grDepthMask = s_grDepthMask;
	grDisableAllEffects = s_grDisableAllEffects;
	grDitherMode = s_grDitherMode;
	grDrawLine = s_grDrawLine;
	grDrawPlanarPolygon = s_grDrawPlanarPolygon;
	grDrawPlanarPolygonVertexList = s_grDrawPlanarPolygonVertexList;
	grDrawPoint = s_grDrawPoint;
	grDrawPolygon = s_grDrawPolygon;
	grDrawPolygonVertexList = s_grDrawPolygonVertexList;
	grDrawTriangle = s_grDrawTriangle;
	grFogColorValue = s_grFogColorValue;
	grFogMode = s_grFogMode;
	grFogTable = s_grFogTable;
	grGammaCorrectionValue = s_grGammaCorrectionValue;
	grGlideGetState = s_grGlideGetState;
	grGlideGetVersion = s_grGlideGetVersion;
	grGlideSetState = s_grGlideSetState;
	grGlideShamelessPlug = s_grGlideShamelessPlug;
	grHints = s_grHints;
	grLfbConstantAlpha = s_grLfbConstantAlpha;
	grLfbConstantDepth = s_grLfbConstantDepth;
	gr_LfbLock = s_gr_LfbLock;
	grLfbReadRegion = s_grLfbReadRegion;
	gr_LfbUnlock = s_gr_LfbUnlock;
	grLfbWriteColorFormat = s_grLfbWriteColorFormat;
	grLfbWriteColorSwizzle = s_grLfbWriteColorSwizzle;
	grLfbWriteRegion = s_grLfbWriteRegion;
	grRenderBuffer = s_grRenderBuffer;
	grResetTriStats = s_grResetTriStats;
	grSplash = s_grSplash;
	grSstIdle = s_grSstIdle;
	grSstIsBusy = s_grSstIsBusy;
	grSstOrigin = s_grSstOrigin;
	grSstPerfStats = s_grSstPerfStats;
	grSstQueryBoards = s_grSstQueryBoards;
	grSstResetPerfStats = s_grSstResetPerfStats;
	grSstScreenHeight = s_grSstScreenHeight;
	grSstScreenWidth = s_grSstScreenWidth;
	grSstSelect = s_grSstSelect;
	grSstStatus = s_grSstStatus;
	grSstVRetraceOn = s_grSstVRetraceOn;
	grSstVideoLine = s_grSstVideoLine;
	grTexCalcMemRequired = s_grTexCalcMemRequired;
	grTexClampMode = s_grTexClampMode;
	grTexCombine = s_grTexCombine;
	grTexCombineFunction = s_grTexCombineFunction;
	grTexDetailControl = s_grTexDetailControl;
	grTexDownloadMipMap = s_grTexDownloadMipMap;
	grTexDownloadMipMapLevel = s_grTexDownloadMipMapLevel;
	grTexDownloadMipMapLevelPartial = s_grTexDownloadMipMapLevelPartial;
	grTexDownloadTable = s_grTexDownloadTable;
	grTexDownloadTablePartial = s_grTexDownloadTablePartial;
	grTexFilterMode = s_grTexFilterMode;
	grTexLodBiasValue = s_grTexLodBiasValue;
	grTexMaxAddress = s_grTexMaxAddress;
	grTexMinAddress = s_grTexMinAddress;
	grTexMipMapMode = s_grTexMipMapMode;
	grTexMultibase = s_grTexMultibase;
	grTexMultibaseAddress = s_grTexMultibaseAddress;
	grTexNCCTable = s_grTexNCCTable;
	grTexSource = s_grTexSource;
	grTexTextureMemRequired = s_grTexTextureMemRequired;
	grTriStats = s_grTriStats;
	gu3dfGetInfo = s_gu3dfGetInfo;
	gu3dfLoad = s_gu3dfLoad;
	guAADrawTriangleWithClip = s_guAADrawTriangleWithClip;
	guAlphaSource = s_guAlphaSource;
	guColorCombineFunction = s_guColorCombineFunction;
	guDrawPolygonVertexListWithClip = s_guDrawPolygonVertexListWithClip;
	guDrawTriangleWithClip = s_guDrawTriangleWithClip;
	guEncodeRLE16 = s_guEncodeRLE16;
	guEndianSwapBytes = s_guEndianSwapBytes;
	guEndianSwapWords = s_guEndianSwapWords;
	guFogGenerateExp2 = s_guFogGenerateExp2;
	guFogGenerateExp = s_guFogGenerateExp;
	guFogGenerateLinear = s_guFogGenerateLinear;
	guFogTableIndexToW = s_guFogTableIndexToW;
	guTexAllocateMemory = s_guTexAllocateMemory;
	guTexChangeAttributes = s_guTexChangeAttributes;
	guTexCombineFunction = s_guTexCombineFunction;
	guTexCreateColorMipMap = s_guTexCreateColorMipMap;
	gu_TexDownloadMipMap = s_gu_TexDownloadMipMap;
	guTexDownloadMipMapLevel = s_guTexDownloadMipMapLevel;
	guTexGetCurrentMipMap = s_guTexGetCurrentMipMap;
	guTexGetMipMapInfo = s_guTexGetMipMapInfo;
	guTexMemQueryAvail = s_guTexMemQueryAvail;
	guTexMemReset = s_guTexMemReset;
	guTexSource = s_guTexSource;
	gr_GlideInit = s_gr_GlideInit;
	gr_GlideShutdown = s_gr_GlideShutdown;
	gr_SstQueryHardware = s_gr_SstQueryHardware;
	gr_SstWinOpen = s_gr_SstWinOpen;
	gr_SstWinClose = s_gr_SstWinClose;
	gr_SstControl = s_gr_SstControl;
	gDrawLine = s_gDrawLine;
	gDrawPolygonVertexList = s_gDrawPolygonVertexList;
	gDrawTriangle = s_gDrawTriangle;
	gDrawTriangleWithClip = s_gDrawTriangleWithClip;

	for (i = 0; i < 65536; i++)
		s_lookup16[i] = (unsigned short)i;
	return 1;
}

void gl_GetHWSettings(HARDWARE_SETTINGS *settings)
{
	settings->rbits = settings->gbits = settings->bbits = 3;
	settings->rshift = 10;
	settings->gshift = 5;
	settings->bshift = 0;
	settings->abits = 7;
	settings->ashift = 15;
	settings->emulate_8bit = 1;
	settings->device_flags = -1;
	settings->texlookup16 = s_lookup16;
}

FxBool gl_LfbLockInfo(GrBuffer_t buffer, LFB_INFO *info)
{
	if (!s_gr_LfbLock(GR_LFB_WRITE_ONLY, buffer, GR_LFBWRITEMODE_8888, GR_ORIGIN_UPPER_LEFT, FXFALSE, &info->info))
		return FXFALSE;
	info->depth = 32;
	info->rbits = info->gbits = info->bbits = info->bshift = 0;
	info->rshift = 16;
	info->gshift = 8;
	return FXTRUE;
}

int gl_ResizeDevice(int width, int height) { if (width != s_width || height != s_height) resize(width, height); return 1; }
int gl_StartVideo(void) { resize(640, 480); return 1; }
int gl_SetVideoSize(int width, int height) { return 1; }
void gl_StopVideo(void) {}
void gl_ShowVideoFrame(const void *data) { trace_swap(); host_frame(s_lfb, s_width, s_height, s_depth); }
void gl_RepaintWindow(void) {}
void gl_SetScreenScale(float scale) {}
void gl_SetFullFog(int full) {}
void gl_SetFarFade(float far_dist) {}
void gl_BeginLevelTextures(int on) {}
void gl_SetVertexAlpha(int on) {}
int gl_CreateEmulatedTexture(int tset, unsigned char *data, int palette, char *palette_data)
{
	trace_data('t', "emulated", data, 1, 65536);
	trace_data('t', "palette", palette_data, 1, 1024);
	return 0;
}
void gl_ReleaseEmulatedTextures(void) {}
void gl_TexDownloadMipMapSet(GrChipID_t tmu, FxU32 startAddress, FxU32 evenOdd, GrTexInfo *info, int tset) 
{
	trace_texture("gl_TexDownloadMipMapSet", startAddress, info, tset);
}
void gl_TexDownload8(GrChipID_t tmu, FxU32 startAddress, FxU32 evenOdd, GrTexInfo *info, int tset) 
{
	trace_texture("gl_TexDownload8", startAddress, info, tset);
}
void gl_TexDownload16(int tset, void *data) { trace_data('t', "tex16", data, 2, 65536); }
void gl_TexDownloadPalette(int palette, void *data) { trace_data('t', "palette", data, 1, 1024); }
