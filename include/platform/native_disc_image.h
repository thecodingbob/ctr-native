#ifndef NATIVE_DISC_IMAGE_H
#define NATIVE_DISC_IMAGE_H

#include <macros.h>

#include <stddef.h>

#define NATIVE_DISC_IMAGE_PATH_MAX 1024

struct NativeDiscImageFile
{
	u32 lba;
	u32 size;
};

enum NativeDiscImageId
{
	NATIVE_DISC_IMAGE_BASE,
	NATIVE_DISC_IMAGE_EUROPE,
	NATIVE_DISC_IMAGE_COUNT,
};

// The mounted path remains valid until the slot changes. NULL if unmounted.
const char *NativeDiscImage_Path(enum NativeDiscImageId id);
// NULL unmounts the slot. A failed replacement leaves its previous disc active.
int NativeDiscImage_Mount(enum NativeDiscImageId id, const char *path);
struct SDL_IOStream;
// Borrows the stream and changes its position without modifying either mounted slot.
int NativeDiscImage_ReadBoot(struct SDL_IOStream *stream, char *boot, size_t capacity);
u32 NativeDiscImage_Generation(void);
int NativeDiscImage_FindFile(const char *path, struct NativeDiscImageFile *fileOut);
int NativeDiscImage_ReadDataSectors(const struct NativeDiscImageFile *file, u32 sector, u32 sectorCount, void *dst);
int NativeDiscImage_ReadRawSectors(const struct NativeDiscImageFile *file, u32 sector, u32 sectorCount, void *dst);
int NativeDiscImage_ReadFileBytes(const char *path, int rawSectors, u8 **dataOut, int *sizeOut);

int NativeDiscImage_FindFileOn(enum NativeDiscImageId image, const char *path, struct NativeDiscImageFile *fileOut);
int NativeDiscImage_ReadDataSectorsOn(enum NativeDiscImageId image, const struct NativeDiscImageFile *file, u32 sector, u32 sectorCount, void *dst);
int NativeDiscImage_ReadRawSectorsOn(enum NativeDiscImageId image, const struct NativeDiscImageFile *file, u32 sector, u32 sectorCount, void *dst);
int NativeDiscImage_ReadFileBytesOn(enum NativeDiscImageId image, const char *path, int rawSectors, u8 **dataOut, int *sizeOut);

// Get borrows a mounted cursor on the main thread. A worker must open and
// close its own reader, which remains valid across mount changes.
struct NativeDiscImage *NativeDiscImage_Get(enum NativeDiscImageId id);
struct NativeDiscImage *NativeDiscImage_OpenReader(const char *path);
void NativeDiscImage_CloseReader(struct NativeDiscImage *image);
int NativeDiscImage_FindFileFrom(struct NativeDiscImage *image, const char *path, struct NativeDiscImageFile *fileOut);
int NativeDiscImage_ReadRawSectorsFrom(struct NativeDiscImage *image, const struct NativeDiscImageFile *file, u32 sector, u32 sectorCount, void *dst);
int NativeDiscImage_ReadFileBytesFrom(struct NativeDiscImage *image, const char *path, int rawSectors, u8 **dataOut, int *sizeOut);

#endif
