#ifndef NATIVE_TRACK_XA_H
#define NATIVE_TRACK_XA_H

/* Alternative track.sca payload: two little-endian sector counts, followed
 * by normal and final-lap stereo Form 2 sectors without sync/address. */
#define TRACK_XA_MAGIC "XAM1"
enum { TRACK_XA_HEADER = 12, TRACK_XA_SECTOR = 2336, TRACK_XA_MAX_SECTORS = 8192,
       TRACK_XA_LIMIT = TRACK_XA_HEADER + 2 * TRACK_XA_MAX_SECTORS * TRACK_XA_SECTOR };

#endif
