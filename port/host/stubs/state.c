/* One line of the game's state, to check that a game is running, and the roofs of a city. */
#include <stdio.h>
#include "dr_globals.h"
#include "effects.h"
#include "map.h"
#include "handling.h"
#include "shell.h"
#include "host.h"

#define COLLISION_COVER	4	/* as in effects.c */

extern int covered_last;	/* gsound.c */
extern MATRIX (*matrix_mem)[4096];
void UnpackRegion(int region_to_unpack, int target_barrel_region);

void host_report(unsigned frame)
{
	printf("host: frame %u, %u ms, level %d, mode %d, FrameCount %d, player %d %d %d, cover %d\n",
		frame, host_ms(), (int)GameLevel, (int)GameMode, (int)FrameCount,
		(int)car_data[0].st.n.fposition[0], (int)car_data[0].st.n.fposition[1],
		(int)car_data[0].st.n.fposition[2], covered_last);
}

/* HOST_ROOFS: a line for the middle of each cover box of the city, with what GetCoverType says there.
   Each region is unpacked where the game would, so the game can't go on after this. */
void host_roofs(void)
{
	static const char *const names[] = { "none", "garage", "tunnel" };
	int across = cells_across / region_size;

	for (int region = 0; region < across * regions_down; region++)
	{
		int slot = (region % across & 1) + 2 * (region / across & 1);

		UnpackRegion(region, slot);

		for (int c = 0; c < region_size * region_size; c++)
		{
			for (int i = cell_ptrs[region_size * region_size * slot + c]; i != -1; i = cells[i].next)
			{
				CELL_OBJECT *cop = &cell_objects[cells[i].num];
				MODEL *model = model_pointers[cop->type];
				MATRIX *m = &(*matrix_mem)[cop->yang & 0xFFF];
				COLLISION_PACKET *packet;

				if (!(model->flags2 & MODEL_FLAG_INDOORS) || !model->collision_block)
					continue;

				packet = (COLLISION_PACKET *)(model->collision_block + 4);

				for (int n = 0; n < *(int *)model->collision_block; n++, packet++)
				{
					/* back from the box's space, see CheckForUnderCover */
					float x = cop->pos.vx + packet->xpos * m->m[0][0] + packet->zpos * m->m[0][2];
					float z = cop->pos.vz + packet->xpos * m->m[2][0] + packet->zpos * m->m[2][2];

					if (packet->type == COLLISION_COVER)
						printf("roof: %s at %.0f, %.0f, type %d, angle %d, box %d x %d\n",
							names[GetCoverType(x, (float)cop->pos.vy, z)], x, z, cop->type, cop->yang,
							packet->xsize, packet->zsize);
				}
			}
		}
	}
}
