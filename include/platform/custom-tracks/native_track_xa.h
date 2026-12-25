#ifndef NATIVE_TRACK_XA_H
#define NATIVE_TRACK_XA_H

#define TRACK_XA_NORMAL "track.xa"
#define TRACK_XA_FINAL "track-final.xa"
enum { TRACK_XA_SECTOR = 2336, TRACK_XA_MAX_SECTORS = 8192,
       TRACK_XA_LIMIT = TRACK_XA_MAX_SECTORS * TRACK_XA_SECTOR };

#include <stdbool.h>
#include <string.h>

static inline bool TrackXa_StereoSector(const unsigned char *sector)
{
	return sector[1] == 0 && (sector[2] & 0x7f) == 0x64 && sector[3] == 1 && !memcmp(sector, sector + 4, 4);
}
#endif
