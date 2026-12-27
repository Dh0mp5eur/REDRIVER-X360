/* Draws what a PC build of the game sends through a pipe (pipe.c), with gpu_vk.c. */
#include <fenv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "gpu.h"
#include "pipe.h"

static int s_swap;
static FILE *s_out;

static void bytes(void *data, int count)
{
	if (fread(data, 1, count, stdin) != (size_t)count)
		_exit(0);	/* the game is gone */
}

static void words(void *data, int count)
{
	unsigned *w = data;

	bytes(data, count * 4);
	for (int i = 0; i < count && s_swap; i++)
		w[i] = __builtin_bswap32(w[i]);
}

static int word(void) { int w; words(&w, 1); return w; }
static void reply(const void *data, int count) { fwrite(data, 1, count, s_out); fflush(s_out); }

int main(void)
{
	static unsigned short texels[GPU_TEXTURE_SIZE * GPU_TEXTURE_SIZE];
	static GpuVertex vertices[GPU_MAX_BATCH + 6];
	static unsigned pixels[1920 * 1080];
	static unsigned char rgb[GPU_SCREEN_W * GPU_SCREEN_H * 3];
	int width = 0, height = 0, shown = 0, n, frame;

	/* As the game's FPUInit: a software Vulkan in the game's own program rounds so too, and the pictures
	 * can be compared. A real chip doesn't mind. */
	fesetround(FE_TOWARDZERO);
	/* what gpu_vk.c prints goes with the errors */
	s_out = fdopen(dup(1), "wb");
	dup2(2, 1);
	setvbuf(stdout, NULL, _IOLBF, 0);
	s_swap = word() != 1;
	for (;;)
		switch (n = word())
		{
			case PIPE_OPEN: width = word(); height = word(); n = gpu_open(width, height); reply(&n, 4); break;
			case PIPE_CLOSE: gpu_close(); break;
			case PIPE_CREATE: n = gpu_create_texture(); reply(&n, 4); break;
			case PIPE_DESTROY: gpu_destroy_texture(word()); break;
			case PIPE_LOAD:
				n = word();
				bytes(texels, sizeof(texels));
				for (int i = 0; i < GPU_TEXTURE_SIZE * GPU_TEXTURE_SIZE && s_swap; i++)
					texels[i] = texels[i] >> 8 | texels[i] << 8;
				gpu_load_texture(n, texels);
				break;
			case PIPE_LEVELS:
			{
				static unsigned levels[GPU_LEVEL_TEXELS];
				const int wide = (n = word(), word());

				if (wide)
					words(levels, GPU_LEVEL_TEXELS);
				else
				{
					unsigned short *narrow = (unsigned short *)levels;

					bytes(levels, GPU_LEVEL_TEXELS * 2);
					for (int i = 0; i < GPU_LEVEL_TEXELS && s_swap; i++)
						narrow[i] = narrow[i] >> 8 | narrow[i] << 8;
				}
				gpu_load_levels(n, wide, levels);
				break;
			}
			case PIPE_FOG: { float table[64]; words(table, 64); gpu_set_fog(table); break; }
			case PIPE_LAMPS:
			{
				float position[GPU_MAX_LAMPS][4], colour[GPU_MAX_LAMPS][4];

				n = word(); words(position, n * 4); words(colour, n * 4);
				gpu_set_lamps(n, position, colour);
				static int most;	/* tells that the lamps are tried */
				if (n > most)
					fprintf(stderr, "[render] picture %d: %d lamps\n", shown, most = n);
				break;
			}
			case PIPE_DRAW:
			{
				GpuState state;

				frame = word(); n = word(); words(&state, sizeof(state) / 4); words(vertices, n * sizeof(GpuVertex) / 4);
				for (int i = 0; i < n && s_swap; i++)	/* bytes, not a number */
				{
					unsigned c;

					memcpy(&c, vertices[i].rgba, 4); c = __builtin_bswap32(c); memcpy(vertices[i].rgba, &c, 4);
				}
				gpu_draw(frame, &state, vertices, n);
				break;
			}
			case PIPE_CLEAR:
			{
				int v[3], clip[4]; float depth;

				words(v, 3); words(&depth, 1); words(clip, 4);
				gpu_clear(v[0], v[1], v[2], depth, clip);
				break;
			}
			case PIPE_READ: gpu_read_frame(word(), pixels); reply(pixels, width * height * 4); break;
			case PIPE_WRITE: n = word(); words(pixels, width * height); gpu_write_frame(n, pixels); break;
			case PIPE_PICTURE:
			{
				int v[7];

				words(v, 7); bytes(pixels, v[1] * v[2] * 4);
				gpu_draw_picture(v[0], (unsigned char *)pixels, v[1], v[2], v[3], v[4], v[5], v[6]);
				break;
			}
			case PIPE_COUNTED:	/* the sun: the log tells when it hides */
			{
				static int last = -1;

				n = gpu_counted(); reply(&n, 4);
				if (n != last)
					fprintf(stderr, "[render] picture %d: %d pixels counted\n", shown, last = n);
				break;
			}
			case PIPE_PRESENT: gpu_present(word()); shown++; break;
			case PIPE_SCREEN: gpu_read_screen(rgb); reply(rgb, sizeof(rgb)); break;
			default: fprintf(stderr, "server: unknown call %d\n", n); _exit(1);
		}
}
