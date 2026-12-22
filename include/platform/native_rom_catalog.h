#ifndef NATIVE_ROM_CATALOG_H
#define NATIVE_ROM_CATALOG_H

#include <platform/native_disc_image.h>
#include <stdbool.h>

#define NATIVE_ROM_DIRECTORY "ROMS"

enum NativeRomStatus
{
	NATIVE_ROM_MISSING,
	NATIVE_ROM_UNKNOWN,
	NATIVE_ROM_IO_ERROR,
	NATIVE_ROM_MISMATCH,
	NATIVE_ROM_VERIFIED,
};

struct NativeRomFile
{
	enum NativeDiscImageId id;
	enum NativeRomStatus status;
	u32 crc32;
	char path[NATIVE_DISC_IMAGE_PATH_MAX];
};

struct NativeRomCatalog
{
	struct NativeRomFile files[NATIVE_DISC_IMAGE_COUNT];
};

const char *NativeRom_Title(enum NativeDiscImageId id);
const char *NativeRom_Filename(const struct NativeRomFile *file);
enum NativeRomStatus NativeRom_Identify(const char *path, struct NativeRomFile *file);
// Apply the same selection rule to a new import and a full directory scan.
bool NativeRom_Consider(struct NativeRomCatalog *catalog, const struct NativeRomFile *file);
// Reuses ID and CRC32 for unchanged files. Remove ROMS/.expanded-rom-cache to force a fresh scan.
// Skip unreadable BINs and retry them on the next scan. Missing ROMS means an empty catalog.
// A directory enumeration failure keeps the previous snapshot.
bool NativeRom_Scan(struct NativeRomCatalog *catalog, const char *assetsDir);

#endif
