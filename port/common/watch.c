/* What the game draws with and how much of it, for the logs: its options say little, since missions,
 * replays and the starts of the levels change them. */
#include <stdio.h>
#include <string.h>

#include "dr_types.h"
#include "dr_globals.h"
#include "debris.h"
#include "denting.h"
#include "effects.h"
#include "glaunch.h"
#include "mirror.h"
#include "pedest.h"
#include "shadow.h"
#include "shell.h"
#include "Engine/3dfx/gfxinit.h"
#include "Engine/3dfx/object.h"
#include "watch.h"

extern int num_ai_cars_active, next_smoke, next_debris;
extern int water_count, trans_count, shadow_count, alpha_count, neon_count;

typedef struct { const char *name; int most; long long sum; } Count;

static Count s_counts[] = { { "cars" }, { "pedestrians" }, { "lamps" }, { "smoke" }, { "debris" }, { "see-through objects" } };
enum { COUNTS = sizeof(s_counts) / sizeof(s_counts[0]) };
static int s_frames, s_full_lamps;

void watch_settings(char *text, int size)
{
	snprintf(text, size, "detail %d; view %d, mirror %s %d, traffic %d, pedestrians %d, shadows %s, lamps %s, fog %d, "
		"smoke %d, debris %d, sun flare %d, light flares %d, shiny cars %d, coloured cars %d, tyre tracks %s, water %d, map %d, "
		"night brightness %d, screen %d %%, frames %s",
		gDetailLevel, (int)far_clip, gDoRearViewMirror ? "on" : "off", (int)mirror_far_clip, gTrafficDensity, max_pedestrians,
		!gDrawShadows ? "off" : gDoDetailedShadows ? "detailed" : "simple", !gRealTimeLights ? "off" : gUltraLamps ? "ultra" : "on",
		gFogAllowed, gDoSmoke, gDoDebris, gDoLensFlare, gDoLightFlare, gDoShinyCars, gDoMultiColouredCars,
		!gDoTyreTracks ? "off" : gDoTexturedTyreTracks ? "textured" : "plain", DrawSubmergedObjects, gDrawMap,
		gNightBrightness, (int)(screen_scale * 100.0f + 0.5f),
		gDoAutoInterpolation ? "auto" : gDoInterpolation ? "fixed" : "all");
}

int watch_frame(void)
{
	static int last[21];
	const int now[21] = { gDetailLevel, (int)far_clip, gDoRearViewMirror, (int)mirror_far_clip, gTrafficDensity, max_pedestrians,
		gDrawShadows, gDoDetailedShadows, gRealTimeLights, gUltraLamps, gFogAllowed, gDoSmoke, gDoDebris, gDoLensFlare,
		gDoShinyCars, gDoMultiColouredCars, gDoTyreTracks, gDoTexturedTyreTracks, DrawSubmergedObjects, gDrawMap,
		gNightBrightness };	/* not the light flares, which the game turns on and off itself */
	const int counts[COUNTS] = { num_ai_cars_active, pedestrian_count, num_lamps, next_smoke, next_debris,
		water_count + trans_count + shadow_count + alpha_count + neon_count };

	for (int i = 0; i < COUNTS; i++)
	{
		s_counts[i].sum += counts[i];
		if (counts[i] > s_counts[i].most)
			s_counts[i].most = counts[i];
	}
	s_full_lamps += num_lamps == 20;	/* MAX_LAMPS: the others are left out */
	s_frames++;

	if (!memcmp(now, last, sizeof(now)))
		return 0;
	memcpy(last, now, sizeof(now));
	return 1;
}

void watch_counts(char *text, int size)
{
	int at = 0;

	for (int i = 0; i < COUNTS && at < size; i++)
	{
		at += snprintf(text + at, size - at, "%s %d (%d)%s", s_counts[i].name,
			s_frames ? (int)(s_counts[i].sum / s_frames) : 0, s_counts[i].most, i < COUNTS - 1 ? ", " : "");
		s_counts[i].sum = s_counts[i].most = 0;
	}
	if (at < size)
		snprintf(text + at, size - at, ", %d frames with all 20 lamps", s_full_lamps);
	s_frames = s_full_lamps = 0;
}

const char *watch_city(void)
{
	static const char *const names[] = { "Miami", "San Francisco", "Los Angeles", "New York", "the interview", "training" };

	return GameLevel >= 0 && GameLevel < 6 ? names[GameLevel] : "?";
}
