#ifndef NATIVE_MUSIC_XA_H
#define NATIVE_MUSIC_XA_H
#include <stdbool.h>
#include <stddef.h>

enum NativeMusicXaCommand
{
	MUSIC_XA_START, MUSIC_XA_STOP, MUSIC_XA_PAUSE, MUSIC_XA_RESUME, MUSIC_XA_FADE_OUT,
	MUSIC_XA_TEMPO, MUSIC_XA_VOLUME, MUSIC_XA_MASTER
};

/* Borrow the loaded track until detached with NULL. */
bool NativeMusicXa_Attach(const unsigned char *normal, size_t normalSize, const unsigned char *final, size_t finalSize, int volume);
bool NativeMusicXa_Control(enum NativeMusicXaCommand command, int value);
/* Called under the HOWL music lock. Returns true once when a fade ends. */
bool NativeMusicXa_TickFade(void);
#endif
