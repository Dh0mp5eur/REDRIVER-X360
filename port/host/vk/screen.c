/* The end of a frame in the builds that draw: the clock, the trace and the pictures (host.h). */
#include <SDL.h>
#include <stdlib.h>
#include "host.h"
#ifdef HOST_VK
#include "gpu.h"
#else
void gpu_read_screen(unsigned char *rgb);	/* ../gl/egl.c */
enum { GPU_SCREEN_W = 1280, GPU_SCREEN_H = 720 };
#endif

void SDL_GL_SwapWindow(SDL_Window *window)
{
	static unsigned char rgb[GPU_SCREEN_W * GPU_SCREEN_H * 3];
	unsigned frame = host_frames() + 1;

	if (trace_on)
		trace_frame(frame, NULL, 0, 32);
	if (host_shot_wanted(frame))
	{
		gpu_read_screen(rgb);
		host_shot(frame, rgb, GPU_SCREEN_W, GPU_SCREEN_H);
	}
	host_frame(NULL, 0, 0, 0);
}
