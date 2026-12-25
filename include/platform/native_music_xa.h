#ifndef NATIVE_MUSIC_XA_H
#define NATIVE_MUSIC_XA_H
#include <stdbool.h>
#include <stddef.h>

enum NativeMusicXaCommand
{
	MUSIC_XA_START, MUSIC_XA_STOP, MUSIC_XA_PAUSE, MUSIC_XA_RESUME, MUSIC_XA_FADE_OUT,
	MUSIC_XA_TEMPO, MUSIC_XA_VOLUME, MUSIC_XA_MASTER
};

typedef bool (*NativeMusicXaResolver)(const char *identity, unsigned char *streams[2], size_t sizes[2]);
void NativeMusicXa_SetResolver(NativeMusicXaResolver resolver);

/* The resolver transfers malloc-owned buffers. NULL identity detaches both. */
bool NativeMusicXa_Load(const char *identity, int volume);
bool NativeMusicXa_Control(enum NativeMusicXaCommand command, int value);
/* Called under the HOWL music lock. Returns true once when a fade ends. */
bool NativeMusicXa_TickFade(void);
#endif
