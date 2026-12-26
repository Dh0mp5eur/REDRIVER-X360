/* The output side of al_mix.c, the OpenAL the game calls. */
#ifndef AL_MIX_H
#define AL_MIX_H

enum { ALMIX_RATE = 48000, ALMIX_BLOCK = 256 };

/* The next frames of all the sources, stereo, 16 bits. For one thread to call. */
void AlMix_Render(short *out, int frames);

#endif
