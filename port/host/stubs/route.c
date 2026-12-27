/* HOST_ROUTE="x,z x,z ...": drives the player's car through these points of the map, in the game's units, with the
 * controller of HOST_PAD (which must be set, "" will do): the same streets at each graphics level. It backs off when
 * it is stuck, keeps to HOST_SPEED, and prints when each point is reached. Then it stays where it is. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "dr_globals.h"
#include "glaunch.h"
#include "handling.h"
#include "map.h"
#include "frontend/cheats.h"
#include "host.h"

extern int GamePaused;

/* rt, lt: the pedals; steer: -32768 to 32767, right is positive */
int host_route(int *steer, int *rt, int *lt)
{
	static float points[64][2];
	static int count = -1, at, last_frame, slow, back;
	static float last_x, last_z, speed, limit = 90;
	const CAR_DATA *car = &car_data[0];
	const float x = car->location.vx, z = car->location.vz;

	if (count < 0)
	{
		const char *p = getenv("HOST_ROUTE"), *s = getenv("HOST_SPEED");
		int used;

		count = 0;
		if (s)
			limit = atof(s);
		while (p && count < 64 && sscanf(p, " %f,%f%n", &points[count][0], &points[count][1], &used) == 2)
		{
			p += used;
			count++;
		}
	}
	if (!count)
		return 0;
	*steer = 0; *rt = 0; *lt = 0;
	gCheatFlags.Invincibility = 1;	/* it knocks into things */
	if (game_frame < 5 || GamePaused)
		return 1;
	if (game_frame != last_frame)
	{
		speed = speed * 0.9f + 0.1f * hypotf(x - last_x, z - last_z) / (game_frame - last_frame);
		last_x = x; last_z = z; last_frame = game_frame;
	}
	if (at == count)
	{
		*lt = speed > 5 ? 32767 : 0;
		return 1;
	}
	if (hypotf(points[at][0] - x, points[at][1] - z) < 2500)
	{
		printf("route: point %d at game frame %d\n", ++at, game_frame);
		return 1;
	}

	const float ahead = hypotf(points[at][0] - x, points[at][1] - z);
	float turn = atan2f(points[at][0] - x, points[at][1] - z) * 4096 / 6.2831853f - car->direction, wanted = limit;

	turn = remainderf(turn, 4096);
	if (ahead < 25000 && at + 1 < count)	/* slowly round the corners */
		wanted = 40 + ahead / 25000 * (limit - 40);
	if (fabsf(turn) > 300)
		wanted = 35;
	slow = speed < 5 ? slow + 1 : 0;
	if (slow > 60)
	{
		slow = 0; back = game_frame + 60;
	}
	if (game_frame < back)
	{
		*lt = 32767; *steer = turn > 0 ? -32767 : 32767;
		return 1;
	}
	turn *= 80;
	*steer = turn > 32767 ? 32767 : turn < -32767 ? -32767 : (int)turn;
	*rt = speed < wanted ? 32767 : 0;
	*lt = speed > wanted * 1.3f ? 20000 : 0;
	return 1;
}

/* HOST_ROADS: the city's roads (ends, lanes) for a HOST_ROUTE */
void host_roads(void)
{
	for (int i = 0; i < NumRoads; i++)
		printf("road %d: %d %d %d %d, dir %d, junctions %d %d, lanes %d, one way %d, %.50s\n", i, RoadBounds[i].x1, RoadBounds[i].y1,
			RoadBounds[i].x2, RoadBounds[i].y2, RoadBounds[i].dir, Roads[i].JunctionA, Roads[i].JunctionB, Roads[i].NumLanes,
			Roads[i].IsOneWay, Roads[i].Name);
}
