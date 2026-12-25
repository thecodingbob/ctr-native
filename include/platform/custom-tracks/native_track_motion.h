#ifndef CTR_NATIVE_TRACK_MOTION_H
#define CTR_NATIVE_TRACK_MOTION_H

#include <stdint.h>

/* LEV extension. One channel per ordinary InstDef, in definition order.
 * Offsets are relative to the LEV payload. All times are simulation ticks. */
enum { NATIVE_TRACK_MOTION_TAG = 0x314d544e, TRACK_MOTION_WORLD = 1, TRACK_MOTION_DRIVER, TRACK_MOTION_GUIDE };

struct NativeTrackPose
{
	int16_t position[3], rotation[3][3], frame;
};

struct NativeTrackWaypoint
{
	int16_t position[3], scale;
};

struct NativeTrackMotion
{
	uint32_t kind, offset;
	uint16_t count, period;
	/* Guide offsets and local Y rotation in Q12. */
	uint16_t speed, height;
	int16_t focus, sine, cosine, reserved;
};

#endif
