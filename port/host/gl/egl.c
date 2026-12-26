/* The original OpenGL device (D3DGlide/glide_gl.c) without a window, on Mesa's software OpenGL: what
 * the Vulkan one is compared with. */
#include <stdio.h>
#include <stdlib.h>
#include <glad/glad.h>
#include <SDL.h>
#include "host.h"

/* The little of EGL/egl.h that is needed */
typedef void *EGLDisplay, *EGLSurface, *EGLContext, *EGLConfig;
typedef int EGLint;
enum
{
	EGL_NONE = 0x3038, EGL_SURFACE_TYPE = 0x3033, EGL_PBUFFER_BIT = 1, EGL_RENDERABLE_TYPE = 0x3040, EGL_OPENGL_BIT = 8,
	EGL_RED_SIZE = 0x3024, EGL_GREEN_SIZE = 0x3023, EGL_BLUE_SIZE = 0x3022, EGL_HEIGHT = 0x3056, EGL_WIDTH = 0x3057,
	EGL_CONTEXT_MAJOR_VERSION = 0x3098, EGL_CONTEXT_MINOR_VERSION = 0x30FB, EGL_OPENGL_API = 0x30A2,
	EGL_PLATFORM_SURFACELESS_MESA = 0x31DD
};
extern void *eglGetProcAddress(const char *name);
extern unsigned eglInitialize(EGLDisplay, EGLint *, EGLint *), eglBindAPI(unsigned), eglDestroyContext(EGLDisplay, EGLContext);
extern unsigned eglChooseConfig(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *);
extern unsigned eglMakeCurrent(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
extern EGLSurface eglCreatePbufferSurface(EGLDisplay, EGLConfig, const EGLint *);
extern EGLContext eglCreateContext(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
extern EGLint eglGetError(void);

static EGLDisplay s_display;
static EGLSurface s_surface;
static unsigned char s_screen[1280 * 720 * 4];
static PFNGLDRAWARRAYSPROC s_draw;

int SDL_GL_SetAttribute(SDL_GLattr attr, int value) { return 0; }
int SDL_GL_SetSwapInterval(int interval) { return 0; }
void *SDL_GL_GetProcAddress(const char *name) { return (void *)eglGetProcAddress(name); }

static void APIENTRY draw(GLenum mode, GLint first, GLsizei count)
{
	if (!host_skips_drawing())
		s_draw(mode, first, count);
}

SDL_GLContext SDL_GL_CreateContext(SDL_Window *window)
{
	static const EGLint config[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
		EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE };
	static const EGLint size[] = { EGL_WIDTH, 1280, EGL_HEIGHT, 720, EGL_NONE };
	static const EGLint version[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE };
	EGLConfig c;
	EGLContext context;
	EGLint n;

	if (!s_display)
	{
		s_display = ((EGLDisplay (*)(unsigned, void *, const EGLint *))eglGetProcAddress("eglGetPlatformDisplayEXT"))(EGL_PLATFORM_SURFACELESS_MESA, NULL, NULL);
		if (!eglInitialize(s_display, NULL, NULL))
		{
			fprintf(stderr, "egl: no display, %x\n", eglGetError());
			exit(1);
		}
	}
	eglBindAPI(EGL_OPENGL_API);
	if (!eglChooseConfig(s_display, config, &c, 1, &n) || !n)
		return NULL;
	if (!s_surface)
		s_surface = eglCreatePbufferSurface(s_display, c, size);
	context = eglCreateContext(s_display, c, NULL, version);
	if (!context || !eglMakeCurrent(s_display, s_surface, s_surface, context))
	{
		fprintf(stderr, "egl: no context, %x\n", eglGetError());
		return NULL;
	}
	return context;
}

void SDL_GL_DeleteContext(SDL_GLContext context)
{
	eglMakeCurrent(s_display, NULL, NULL, NULL);
	eglDestroyContext(s_display, context);
	s_draw = NULL;
}

/* Every swap comes through here first (screen.c): the window's picture is still in the back buffer. */
void gpu_read_screen(unsigned char *rgb)
{
	glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
	glPixelStorei(GL_PACK_ALIGNMENT, 4);
	glReadPixels(0, 0, 1280, 720, GL_RGBA, GL_UNSIGNED_BYTE, s_screen);
	for (int y = 0; y < 720; y++)
		for (int x = 0; x < 1280; x++)
			for (int i = 0; i < 3; i++)
				rgb[(y * 1280 + x) * 3 + i] = s_screen[((719 - y) * 1280 + x) * 4 + i];
}

int __real_gladLoadGLLoader(GLADloadproc load);
int __wrap_gladLoadGLLoader(GLADloadproc load)
{
	int result = __real_gladLoadGLLoader(load);

	s_draw = glad_glDrawArrays;
	glad_glDrawArrays = draw;
	return result;
}
