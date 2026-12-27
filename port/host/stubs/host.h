/* The headless host: a virtual clock, scripted keys, screenshots.
 *
 * Time only passes when the game asks for it (waits, ticks, buffer swaps), so a run is the same
 * each time and on both targets.
 * HOST_FRAMES=n          exit after n buffer swaps
 * HOST_KEYS="100:return 160:down"   holds a key (SDL scancode name, spaces as _) from that swap
 *                        for 4 swaps; "200-900:up" holds it over the range
 * HOST_PAD="100:a 200-900:rt 300-350:lx=-20000"   a controller and no keyboard, as on the console: a b x y
 *                        start back lb rb ls rs up down left right, lx ly rx ry lt rt; "" is one at rest
 * HOST_SHOT="90 500"     save what is in the linear frame buffer at these swaps, shot<n>.ppm
 * HOST_SHOT_NAME=path     save them as path_<frame>.ppm; HOST_DRAW_ALL, HOST_SIZE: port/render/shot.sh
 * HOST_DETAIL=0..3       the game's graphics level, its default is 1: no lamps, fog, mirror or sun flare
 * HOST_DENSITY="32 16"   cars and pedestrians, instead of the level's
 * HOST_OPTIONS="mirror=0 view=30000"   options on top of the level's (set_options in host.c)
 * HOST_PLAIN=1           as the original OpenGL device: no smaller levels of the textures
 * HOST_WATCH=1           the options when they change, and every 250 swaps what there is to draw
 * HOST_ROUTE="x,z x,z"   drives through these points of the map, HOST_PAD="" being set too (route.c)
 * HOST_ROADS=n           at that swap, list the roads of the city, for HOST_ROUTE, and exit
 * HOST_WAV=file          the sound the game makes (audio.c)
 * HOST_RUMBLE=file       the motors the game asks for, by swap: the big one, the small one (0 to 65535)
 * HOST_ROOFS=n           at that swap, list the garages and tunnels of the city and exit
 * HOST_LANGUAGE=1        the console's language: 0 English, 1 French, 2 German, 3 Spanish, 4 Italian, as
 *                        GameLanguageNames; the test scripts then link ../game/packs beside the data
 * HOST_VERBOSE=1         one line every 100 swaps, and the files not found
 * HOST_TRACE=file        frame traces (trace.c); HOST_DUMP=n lists all that swap n draws and plays
 */
#ifndef HOST_H
#define HOST_H

void host_frame(const void *lfb, int width, int height, int depth);
void host_advance(unsigned ms);
void host_report(unsigned frame);
void host_roofs(void);
unsigned host_ms(void);
unsigned host_frames(void);

/* The other threads (sdl.c) and the sound (audio.c), at each millisecond */
int host_in_thread(void);
void host_run_threads(int all);
void host_sound_advance(void);
void host_sound_close(void);

extern int trace_on;
void trace_call(int kind, const char *name, int ints, const int *iv, int floats, const float *fv);
void trace_data(int kind, const char *name, const void *data, int size, int count);
void trace_frame(unsigned frame, const void *lfb, int pixels, int depth);
void trace_close(void);
const unsigned char *host_keys(void);
struct host_pad { unsigned char buttons[32]; short axes[6]; };	/* SDL's order */
const struct host_pad *host_pad(void);	/* NULL: none */

/* The builds that draw (port/host/vk) */
int host_shot_wanted(unsigned frame);
void host_shot(unsigned frame, const unsigned char *rgb, int width, int height);
int host_skips_drawing(void);
int host_plain(void);
void host_roads(void);
int host_route(int *steer, int *rt, int *lt);
void host_size(int *width, int *height);

#endif
