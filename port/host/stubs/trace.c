/* Frame traces, to compare the little-endian and big-endian builds (port/tests/trace.sh).
 *
 * One line per buffer swap: the state of the game, then hashes of the cars, traffic, cops,
 * pedestrians and camera, and of everything sent to the display and the sound since the last
 * swap. A level that was just loaded adds a "level" line, with hashes of its data.
 * Values are hashed as numbers, never as bytes in memory, except for bytes. */
#include <stdarg.h>
#include "dr_types.h"
#include "dr_endian.h"
#include "dr_globals.h"
#include "ai.h"
#include "camera.h"
#include "chairs.h"
#include "cops.h"
#include "felony.h"
#include "general.h"
#include "glaunch.h"
#include "handling.h"
#include "frontend/config.h"
#include "map.h"
#include "motion_c.h"
#include "pedest.h"
#include "shell.h"
#include "Engine/3dfx/object.h"
#include "Engine/3dfx/polydraw.h"
#include "host.h"

#define CIV_LAYOUT	"14b h 6b h 15i"
#define PED_LAYOUT	"4h 21i 4h 20i"

extern int fc, gc;
extern int PolySizes[56];

static FILE *s_file;
static int s_dump, s_saves;
static unsigned s_draw = 2166136261u, s_draws, s_tex = 2166136261u, s_snd = 2166136261u;

int trace_on;

static unsigned add(unsigned h, unsigned v) { return (h ^ v) * 16777619u; }

static unsigned words(unsigned h, const void *data, int count)
{
	const unsigned *p = data;

	while (count-- > 0)
		h = add(h, *p++);
	return h;
}

static unsigned shorts(unsigned h, const void *data, int count)
{
	const unsigned short *p = data;

	while (count-- > 0)
		h = add(h, *p++);
	return h;
}

static unsigned bytes(unsigned h, const void *data, int count)
{
	const unsigned char *p = data;

	while (count-- > 0)
		h = add(h, *p++);
	return h;
}

/* Structures: hashed as they would be in a file. */
static unsigned fields(const void *data, int size, int count, const char *layout)
{
	static unsigned char copy[4096];
	const char *p = data;
	unsigned h = 2166136261u;

	for (; count-- > 0; p += size)
	{
		memcpy(copy, p, size);
		SwapLEFields(copy, size, 1, layout);
		h = bytes(h, copy, size);
	}
	return h;
}

__attribute__((constructor)) static void init(void)
{
	const char *name = getenv("HOST_TRACE"), *dump = getenv("HOST_DUMP"), *save = getenv("HOST_SAVES");

	if (name && !(s_file = fopen(name, "w")))
		exit(2);
	trace_on = s_file != NULL;
	s_dump = dump ? atoi(dump) : -1;
	s_saves = save ? atoi(save) : -1;
}

/* A call to the display ('d'), a texture upload ('t') or the sound ('s'): its numbers. */
void trace_call(int kind, const char *name, int ints, const int *iv, int floats, const float *fv)
{
	unsigned *h = kind == 'd' ? &s_draw : kind == 't' ? &s_tex : &s_snd;

	if (!trace_on)
		return;
	*h = bytes(*h, name, strlen(name));
	*h = words(*h, iv, ints);
	*h = words(*h, fv, floats);
	s_draws += kind == 'd';
	if ((int)host_frames() + 1 == s_dump)
	{
		fprintf(s_file, "  %s", name);
		for (int i = 0; i < ints; i++)
			fprintf(s_file, " %d", iv[i]);
		for (int i = 0; i < floats; i++)
			fprintf(s_file, " %.9g", fv[i]);
		fprintf(s_file, "\n");
	}
}

/* size: of a pixel or sample, 1, 2 or 4 bytes */
void trace_data(int kind, const char *name, const void *data, int size, int count)
{
	unsigned h = 2166136261u;
	int v;

	if (!trace_on || !data)
		return;
	h = size == 1 ? bytes(h, data, count) : size == 2 ? shorts(h, data, count) : words(h, data, count);
	v = h;
	trace_call(kind, name, 1, &v, 0, NULL);
}

static unsigned hash_model(unsigned h, MODEL *m, int instance)
{
	const unsigned char *poly = (unsigned char *)m->poly_block;
	int polys = (unsigned short)m->num_polys;

	h = add(h, m->version_number);
	h = add(h, m->shape_flags);
	h = words(h, &m->instance_number, 4);
	h = shorts(h, &m->num_vertices, 4);
	if (!instance)
	{
		h = words(h, (void *)m->vertices, (unsigned short)m->num_vertices * 4);
		h = words(h, (void *)m->normals, polys * 4);
		if (m->collision_block)
		{
			int n = *(int *)m->collision_block;
			h = shorts(add(h, n), (int *)m->collision_block + 1, n * 10);
		}
	}
	h = words(h, (void *)m->point_normals, (unsigned short)m->num_point_normals * 4);
	h = bytes(h, (void *)m->texture_set_info, (unsigned short)m->num_texture_sets);
	for (int i = 0; i < polys; i++)
	{
		h = bytes(h, poly, 2);
		h = words(h, poly + 4, PolySizes[*poly] / 4 - 1);
		poly += PolySizes[*poly];
	}
	return h;
}

static void level(void)
{
	static void *last;
	unsigned h = 2166136261u;

	/* once the game runs: everything is loaded */
	if (MapData == last || (MapData && game_frame < 2))
		return;
	last = MapData;
	if (!last)
		return;

	fprintf(s_file, "level %d models %d", GameLevel, num_models_in_pack);
	for (int i = 0; i < num_models_in_pack; i++)
		h = hash_model(h, model_pointers[i], model_pointers[i]->instance_number != -1);
	fprintf(s_file, " %08x", h);
	fprintf(s_file, " roads %d %08x %08x", NumRoads, fields(Roads, sizeof(ROAD), NumRoads, "3h 2b h 52b 2h"),
		fields(RoadBounds, sizeof(ROADBOUNDS), NumRoads, "4i 4b"));
	fprintf(s_file, " junctions %d %08x %08x", NumJunctions,
		fields(Junctions, sizeof(JUNCTION), NumJunctions, "h 2b h 2b 16h 2h"),
		words(2166136261u, JunctionPositions, NumJunctions * 2));
	fprintf(s_file, " cosmetics %08x", fields(car_cosmetics, sizeof(CAR_COSMETICS), 12, "56i 70h"));
	h = 2166136261u;
	for (int i = 0; i < 4; i++)
		if (MC_Data[i])
			h = words(h, MC_Data[i], mcd_frames[i] * (5 * num_objects + 4));
	fprintf(s_file, " motion %d %08x\n", num_objects, h);
}

/* HOST_SAVES=<frame>: writes every kind of save, reads it back and writes it again. */
static void saves(void)
{
	char name[64] = "ABC";
	int r[9];

	UpdateSavedGame(0, name);
	r[0] = LoadSavedGame(0);
	r[1] = CheckSaveGame(0, name);
	UpdateSavedGame(1, name);
	r[2] = CheckSaveGame(1, name);
	r[3] = UpdateSavedReplay(0, "DEF");
	r[4] = CheckReplay(0, name);
	r[5] = RestoreReplayReal(0);
	r[6] = UpdateSavedReplay(1, name);
	UpdateSavedOptions();
	r[7] = LoadSavedOptions();
	UpdateSavedOptions();
	UpdateSavedScores();
	LoadSavedScores();
	UpdateSavedScores();
	r[8] = CheckReplay(1, name);
	fprintf(s_file, "saves");
	for (int i = 0; i < 9; i++)
		fprintf(s_file, " %d", r[i]);
	fprintf(s_file, " %s\n", name);
}

void trace_frame(unsigned frame, const void *lfb, int pixels, int depth)
{
	const CAR_DATA *cp = &car_data[0];

	if (!trace_on)
		return;
	level();
	if ((int)frame == s_saves)
		saves();
	if (lfb)
		trace_data('d', "lfb", lfb, depth / 8, pixels);
	fprintf(s_file, "%u %u level %d mode %d game %d count %d pos %d %d %d rnd %08x cars %08x civ %08x cops %08x ped %d %08x cam %08x draw %u %08x tex %08x snd %08x\n",
		frame, host_ms(), (int)GameLevel, (int)GameMode, game_frame, (int)FrameCount,
		(int)cp->st.n.fposition[0], (int)cp->st.n.fposition[1], (int)cp->st.n.fposition[2],
		add(add(2166136261u, fc), gc), fields(car_data, sizeof(CAR_DATA), 66, CAR_DATA_LAYOUT),
		fields(civilian_ai_data, sizeof(CIV_STATE), 65, CIV_LAYOUT),
		words(2166136261u, &gCopData, sizeof(gCopData) / 4),
		pedestrian_count, fields(pedestrians, sizeof(PEDESTRIAN), 64, PED_LAYOUT),
		shorts(words(2166136261u, &camera_position, 4), &camera_angle, 3),
		s_draws, s_draw, s_tex, s_snd);
	/* the traffic in full: a car a line, its bytes, then its distances, roads and positions */
	for (int i = 0; i < 65 && (int)frame == s_dump; i++)
	{
		const CIV_STATE *c = &civilian_ai_data[i];

		fprintf(s_file, "  civ %d:", i);
		for (int j = 0; j < 14; j++)
			fprintf(s_file, " %d", ((const unsigned char *)c)[j]);
		fprintf(s_file, " | %d %d %d %d %d %d %d %d |", c->pathFlags, c->field_10, c->speedDamperTimer, c->blocked,
			c->stateFlags, c->pinged, c->isGangCar, c->coplife);
		for (int j = 0; j < 15; j++)
			fprintf(s_file, " %d", (&c->distAhead)[j]);
		fprintf(s_file, "\n");
	}
	s_draws = 0;
	/* a crash still leaves the last frames */
	if (frame % 50 == 0)
		fflush(s_file);
}

void trace_close(void)
{
	if (s_file)
		fclose(s_file);
	s_file = NULL;
}
