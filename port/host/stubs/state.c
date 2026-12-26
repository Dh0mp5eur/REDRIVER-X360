/* One line of the game's state, to check that a game is running. */
#include <stdio.h>
#include "dr_globals.h"
#include "handling.h"
#include "shell.h"
#include "host.h"

void host_report(unsigned frame)
{
	printf("host: frame %u, %u ms, level %d, mode %d, FrameCount %d, player %d %d %d\n",
		frame, host_ms(), (int)GameLevel, (int)GameMode, (int)FrameCount,
		(int)car_data[0].st.n.fposition[0], (int)car_data[0].st.n.fposition[1],
		(int)car_data[0].st.n.fposition[2]);
}
