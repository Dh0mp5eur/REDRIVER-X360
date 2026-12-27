/* gpu.h for the big-endian PC build: no Vulkan runs there, so every call goes to an x86 program
 * (server.c, $HOST_GPU_SERVER) that draws it with the console's renderer. What the game makes in its
 * own byte order, 16 bit texels, pixels, floats, is sent as it is, as the console's chip gets it. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "gpu.h"
#include "pipe.h"

static FILE *s_out;
static int s_in, s_width, s_height;

static void words(const void *data, int count)
{
	if (fwrite(data, 4, count, s_out) != (size_t)count)
		_exit(5);
}
#define SEND(...) do { int sent[] = { __VA_ARGS__ }; words(sent, sizeof(sent) / 4); } while (0)

static void reply(void *data, int bytes)
{
	fflush(s_out);
	while (bytes > 0)
	{
		int n = read(s_in, data, bytes);

		if (n <= 0)
		{
			fprintf(stderr, "host: the drawing program stopped\n");
			_exit(5);
		}
		data = (char *)data + n; bytes -= n;
	}
}

/* The program is little-endian. */
static void reply_words(unsigned *data, int count)
{
	reply(data, count * 4);
	for (int i = 0; i < count; i++)
	{
		const unsigned char *b = (unsigned char *)&data[i];
		data[i] = b[0] | b[1] << 8 | b[2] << 16 | (unsigned)b[3] << 24;
	}
}

static void start(void)
{
	const char *server = getenv("HOST_GPU_SERVER");
	int out[2], in[2];

	if (!server || pipe(out) || pipe(in))
		_exit(5);
	if (!fork())
	{
		dup2(out[0], 0); dup2(in[1], 1);
		close(out[0]); close(out[1]); close(in[0]); close(in[1]);
		execl("/bin/sh", "sh", "-c", server, NULL);
		_exit(5);
	}
	close(out[0]); close(in[1]);
	s_in = in[0];
	s_out = fdopen(out[1], "wb");
	setvbuf(s_out, NULL, _IOFBF, 1 << 20);
	SEND(1);	/* tells the byte order */
}

int gpu_open(int width, int height)
{
	unsigned result;

	if (!s_out)
		start();
	s_width = width; s_height = height;
	SEND(PIPE_OPEN, width, height);
	reply_words(&result, 1);
	return result;
}

void gpu_close(void) { if (s_out) SEND(PIPE_CLOSE); }

int gpu_create_texture(void)
{
	unsigned texture;

	SEND(PIPE_CREATE);
	reply_words(&texture, 1);
	return texture;
}

void gpu_destroy_texture(int texture) { if (texture) SEND(PIPE_DESTROY, texture); }

void gpu_load_texture(int texture, const unsigned short *texels)
{
	SEND(PIPE_LOAD, texture);
	words(texels, GPU_TEXTURE_SIZE * GPU_TEXTURE_SIZE / 2);
}

void gpu_load_levels(int texture, int wide, const void *texels)
{
	SEND(PIPE_LEVELS, texture, wide);
	words(texels, wide ? GPU_LEVEL_TEXELS : GPU_LEVEL_TEXELS / 2);
}

void gpu_set_fog(const float table[64])
{
	SEND(PIPE_FOG);
	words(table, 64);
}

void gpu_set_lamps(int count, const float position[][4], const float colour[][4])
{
	SEND(PIPE_LAMPS, count);
	words(position, count * 4);
	words(colour, count * 4);
}

void gpu_draw(int frame, const GpuState *state, const GpuVertex *vertices, int count)
{
	SEND(PIPE_DRAW, frame, count);
	words(state, sizeof(*state) / 4);
	words(vertices, count * sizeof(*vertices) / 4);
}

void gpu_clear(int frame, int what, unsigned colour, float depth, const int clip[4])
{
	SEND(PIPE_CLEAR, frame, what, colour);
	words(&depth, 1);
	words(clip, 4);
}

void gpu_read_frame(int frame, unsigned *pixels)
{
	SEND(PIPE_READ, frame);
	reply_words(pixels, s_width * s_height);
}

void gpu_write_frame(int frame, const unsigned *pixels)
{
	SEND(PIPE_WRITE, frame);
	words(pixels, s_width * s_height);
}

void gpu_draw_picture(int frame, const unsigned char *bgrx, int width, int height, int x, int y, int w, int h)
{
	SEND(PIPE_PICTURE, frame, width, height, x, y, w, h);
	words(bgrx, width * height);
}

int gpu_counted(void)
{
	unsigned count;

	SEND(PIPE_COUNTED);
	reply_words(&count, 1);
	return count;
}

void gpu_present(int frame) { SEND(PIPE_PRESENT, frame); }

void gpu_read_screen(unsigned char *rgb)
{
	SEND(PIPE_SCREEN);
	reply(rgb, GPU_SCREEN_W * GPU_SCREEN_H * 3);
}
