/* OpenAL replaced: a device that accepts everything and plays nothing; every source has already
 * finished. No extensions. */
#include <string.h>
#include <AL/al.h>
#include <AL/alc.h>
#include "host.h"

static int s_dummy;
static ALuint s_names;

static void generate(ALsizei n, ALuint *names)
{
	while (n-- > 0)
		*names++ = ++s_names;
}

ALCdevice *alcOpenDevice(const ALCchar *name) { return (ALCdevice *)&s_dummy; }
ALCboolean alcCloseDevice(ALCdevice *d) { return ALC_TRUE; }
ALCcontext *alcCreateContext(ALCdevice *d, const ALCint *attr) { return (ALCcontext *)&s_dummy; }
ALCboolean alcMakeContextCurrent(ALCcontext *c) { return ALC_TRUE; }
void alcDestroyContext(ALCcontext *c) {}
ALCcontext *alcGetCurrentContext(void) { return (ALCcontext *)&s_dummy; }
ALCdevice *alcGetContextsDevice(ALCcontext *c) { return (ALCdevice *)&s_dummy; }
void *alcGetProcAddress(ALCdevice *d, const ALCchar *name) { return NULL; }
void *alGetProcAddress(const ALchar *name) { return NULL; }
ALCboolean alcIsExtensionPresent(ALCdevice *d, const ALCchar *name) { return ALC_FALSE; }
const ALCchar *alcGetString(ALCdevice *d, ALCenum param) { return ""; }

ALenum alGetError(void) { return AL_NO_ERROR; }
void alGenBuffers(ALsizei n, ALuint *b) { generate(n, b); }
void alGenSources(ALsizei n, ALuint *s) { generate(n, s); }
void alDeleteBuffers(ALsizei n, const ALuint *b) {}
void alDeleteSources(ALsizei n, const ALuint *s) {}
void alBufferData(ALuint b, ALenum format, const ALvoid *data, ALsizei size, ALsizei freq)
{
	int v[] = { format, size, freq };

	trace_call('s', "alBufferData", 3, v, 0, NULL);
	if (format == AL_FORMAT_MONO16 || format == AL_FORMAT_STEREO16)
		trace_data('s', "samples", data, 2, size / 2);
	else
		trace_data('s', "samples", data, 1, size);
}
void alBufferiv(ALuint b, ALenum param, const ALint *values) {}
void alDistanceModel(ALenum model) {}
void alDopplerFactor(ALfloat v) {}
void alSpeedOfSound(ALfloat v) {}
void alListenerf(ALenum p, ALfloat v) {}
void alListener3f(ALenum p, ALfloat a, ALfloat b, ALfloat c) {}
void alListenerfv(ALenum p, const ALfloat *v) {}
void alSourcef(ALuint s, ALenum p, ALfloat v) { int i[] = { s, p }; trace_call('s', "alSourcef", 2, i, 1, &v); }
void alSource3f(ALuint s, ALenum p, ALfloat a, ALfloat b, ALfloat c)
{
	int i[] = { s, p };
	float v[] = { a, b, c };

	trace_call('s', "alSource3f", 2, i, 3, v);
}
void alSourcei(ALuint s, ALenum p, ALint v) {}
void alSource3i(ALuint s, ALenum p, ALint a, ALint b, ALint c) {}
void alGetSourcei(ALuint s, ALenum p, ALint *v) { *v = p == AL_SOURCE_STATE ? AL_STOPPED : 0; }
void alSourcePlay(ALuint s) { int i = s; trace_call('s', "alSourcePlay", 1, &i, 0, NULL); }
void alSourcePause(ALuint s) {}
void alSourceStop(ALuint s) {}
void alSourceRewind(ALuint s) {}
void alSourceQueueBuffers(ALuint s, ALsizei n, const ALuint *b) {}
void alSourceUnqueueBuffers(ALuint s, ALsizei n, ALuint *b) { if (n > 0) memset(b, 0, n * sizeof(*b)); }

/* EFX: the game uses these whether or not the extension is there. */
void alGenFilters(ALsizei n, ALuint *f) { generate(n, f); }
void alDeleteFilters(ALsizei n, const ALuint *f) {}
void alFilteri(ALuint f, ALenum p, ALint v) {}
void alFilterf(ALuint f, ALenum p, ALfloat v) {}
void alGenEffects(ALsizei n, ALuint *e) { generate(n, e); }
void alDeleteEffects(ALsizei n, const ALuint *e) {}
void alEffecti(ALuint e, ALenum p, ALint v) {}
void alEffectf(ALuint e, ALenum p, ALfloat v) {}
void alEffectfv(ALuint e, ALenum p, const ALfloat *v) {}
void alGenAuxiliaryEffectSlots(ALsizei n, ALuint *s) { generate(n, s); }
void alDeleteAuxiliaryEffectSlots(ALsizei n, const ALuint *s) {}
void alAuxiliaryEffectSloti(ALuint s, ALenum p, ALint v) {}
void alAuxiliaryEffectSlotf(ALuint s, ALenum p, ALfloat v) {}
ALCboolean alcSetThreadContext(ALCcontext *c) { return ALC_TRUE; }
