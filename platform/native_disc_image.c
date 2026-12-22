#include "platform/native_disc_image.h"

#include <platform/native_path.h>

#include <limits.h>
#include <SDL3/SDL.h>
#if !defined(_WIN32)
#include <dirent.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NATIVE_DISC_IMAGE_PATH_MAX          1024
#define NATIVE_DISC_IMAGE_BIN_PATH          "ctr-u.bin"
#define NATIVE_DISC_IMAGE_EU_BIN_PATH       "ctr-e.bin"
#define NATIVE_DISC_IMAGE_RAW_SECTOR_SIZE   2352u
#define NATIVE_DISC_IMAGE_READ_BLOCK_SECTORS 64u
#define NATIVE_DISC_IMAGE_FORM1_DATA_OFFSET 24u
#define NATIVE_DISC_IMAGE_FORM1_DATA_SIZE   2048u
#define NATIVE_DISC_IMAGE_MODE2_USER_OFFSET 16u
#define NATIVE_DISC_IMAGE_MODE2_USER_SIZE   2336u
#define NATIVE_DISC_IMAGE_PVD_LBA           16u
#define NATIVE_DISC_IMAGE_PVD_ROOT_RECORD   156u
#define NATIVE_DISC_IMAGE_DIRECTORY_FLAG    0x02u

// Each image must have one MODE2/2352 data track at byte zero. The user
// supplies all disc contents; native only uses this sector contract to read it.

struct NativeDiscImageDirRecord
{
	u32 lba;
	u32 size;
	u8 flags;
	u8 nameLen;
	const u8 *name;
};

struct NativeDiscImage
{
	SDL_IOStream *file;
	struct NativeDiscImageFile root;
	int available;
};

global_variable struct NativeDiscImage s_nativeDiscImages[NATIVE_DISC_IMAGE_COUNT];
global_variable u32 s_nativeDiscImageGeneration;

internal int NativeDiscImage_FindHostImagePath(char *dst, size_t dstSize, NativeStr8 assetsDir, const char *imageName)
{
#if defined(_WIN32)
	return NativePath_Join(dst, dstSize, assetsDir, NativeStr8_FromCString(imageName));
#else
	char dirPath[NATIVE_DISC_IMAGE_PATH_MAX];
	struct dirent *entry;
	int found = 0;

	if (!NativePath_NormalizeSlashes(dirPath, sizeof(dirPath), assetsDir))
	{
		return 0;
	}

	DIR *dir = opendir(dirPath);
	if (dir == NULL)
	{
		return 0;
	}

	while ((entry = readdir(dir)) != NULL)
	{
		NativeStr8 entryName = NativeStr8_FromCString(entry->d_name);

		if (!NativeStr8_EqualsIgnoreCaseAscii(entryName, NativeStr8_FromCString(imageName)))
		{
			continue;
		}

		found = NativePath_Join(dst, dstSize, NativeStr8_FromCString(dirPath), entryName);
		break;
	}

	closedir(dir);
	return found;
#endif
}

internal u32 NativeDiscImage_ReadLE32(const u8 *data)
{
	return ((u32)data[0]) | ((u32)data[1] << 8) | ((u32)data[2] << 16) | ((u32)data[3] << 24);
}

internal int NativeDiscImage_CheckRawSectorHeader(const u8 *sector)
{
	if ((sector[0] != 0x00) || (sector[11] != 0x00) || (sector[15] != 0x02))
	{
		return 0;
	}

	for (u32 i = 1; i < 11; i++)
	{
		if (sector[i] != 0xff)
		{
			return 0;
		}
	}

	return 1;
}

internal int NativeDiscImage_ReadRawSector(struct NativeDiscImage *image, u32 lba, u8 *sector)
{
	if (image->file == NULL)
	{
		return 0;
	}

	u64 offset = (u64)lba * NATIVE_DISC_IMAGE_RAW_SECTOR_SIZE;
	if (SDL_SeekIO(image->file, (Sint64)offset, SDL_IO_SEEK_SET) < 0)
	{
		return 0;
	}

	if (SDL_ReadIO(image->file, sector, NATIVE_DISC_IMAGE_RAW_SECTOR_SIZE) != NATIVE_DISC_IMAGE_RAW_SECTOR_SIZE)
	{
		return 0;
	}

	return NativeDiscImage_CheckRawSectorHeader(sector);
}

internal int NativeDiscImage_ReadDataSector(struct NativeDiscImage *image, u32 lba, u8 *payload)
{
	u8 sector[NATIVE_DISC_IMAGE_RAW_SECTOR_SIZE];

	if (!NativeDiscImage_ReadRawSector(image, lba, sector))
	{
		return 0;
	}

	memcpy(payload, &sector[NATIVE_DISC_IMAGE_FORM1_DATA_OFFSET], NATIVE_DISC_IMAGE_FORM1_DATA_SIZE);
	return 1;
}

internal int NativeDiscImage_ParseDirRecord(const u8 *src, size_t available, struct NativeDiscImageDirRecord *record)
{
	if ((src == NULL) || (record == NULL) || (available < 34))
	{
		return 0;
	}

	u8 length = src[0];
	if ((length == 0) || (length > available) || (length < 34))
	{
		return 0;
	}

	record->lba = NativeDiscImage_ReadLE32(&src[2]);
	record->size = NativeDiscImage_ReadLE32(&src[10]);
	record->flags = src[25];
	record->nameLen = src[32];
	record->name = &src[33];

	if ((u32)record->nameLen + 33u > length)
	{
		return 0;
	}

	return 1;
}

internal int NativeDiscImage_NameEquals(const struct NativeDiscImageDirRecord *record, NativeStr8 component)
{
	if ((record == NULL) || (record->name == NULL) || (component.ptr == NULL))
	{
		return 0;
	}

	size_t recordLen = record->nameLen;
	size_t componentLen = component.len;

	while ((recordLen > 0) && (record->name[recordLen - 1u] == ' '))
	{
		recordLen--;
	}

	if ((recordLen > 2) && (record->name[recordLen - 2u] == ';') && (record->name[recordLen - 1u] == '1'))
	{
		recordLen -= 2;
	}

	if ((componentLen > 2) && (component.ptr[componentLen - 2u] == ';') && (component.ptr[componentLen - 1u] == '1'))
	{
		componentLen -= 2;
	}

	if (recordLen != componentLen)
	{
		return 0;
	}

	for (size_t i = 0; i < componentLen; i++)
	{
		if (NativeStr8_ToUpperAscii(record->name[i]) != NativeStr8_ToUpperAscii(component.ptr[i]))
		{
			return 0;
		}
	}

	return 1;
}

internal NativeStr8 NativeDiscImage_NextPathComponent(NativeStr8 *path)
{
	NativeStr8 result = *path;

	while ((result.len != 0) && NativePath_IsSeparator(result.ptr[0]))
	{
		result = NativeStr8_Skip(result, 1);
	}

	for (size_t i = 0; i < result.len; i++)
	{
		if (NativePath_IsSeparator(result.ptr[i]))
		{
			NativeStr8 component = {result.ptr, i};
			*path = NativeStr8_Skip(result, i + 1u);
			return component;
		}
	}

	*path = NativeStr8_Skip(result, result.len);
	return result;
}

internal u32 NativeDiscImage_DataSectorCount(u32 size)
{
	return (size + (NATIVE_DISC_IMAGE_FORM1_DATA_SIZE - 1u)) / NATIVE_DISC_IMAGE_FORM1_DATA_SIZE;
}

internal u32 NativeDiscImage_RawSectorCount(u32 size)
{
	if ((size != 0) && ((size % NATIVE_DISC_IMAGE_MODE2_USER_SIZE) == 0))
	{
		return size / NATIVE_DISC_IMAGE_MODE2_USER_SIZE;
	}

	return NativeDiscImage_DataSectorCount(size);
}

internal int NativeDiscImage_ReadDirectoryBytes(struct NativeDiscImage *image, const struct NativeDiscImageFile *dir, u8 **dataOut, int *sizeOut)
{
	u8 *data;

	*dataOut = NULL;
	*sizeOut = 0;

	if ((dir == NULL) || (dir->size == 0) || (dir->size > 0x7fffffff))
	{
		return 0;
	}

	u32 sectorCount = NativeDiscImage_DataSectorCount(dir->size);
	if (sectorCount == 0)
	{
		return 0;
	}

	data = (u8 *)malloc((size_t)sectorCount * NATIVE_DISC_IMAGE_FORM1_DATA_SIZE);
	if (data == NULL)
	{
		return 0;
	}

	for (u32 sector = 0; sector < sectorCount; sector++)
	{
		if (!NativeDiscImage_ReadDataSector(image, dir->lba + sector, &data[sector * NATIVE_DISC_IMAGE_FORM1_DATA_SIZE]))
		{
			free(data);
			return 0;
		}
	}

	*dataOut = data;
	*sizeOut = (int)dir->size;
	return 1;
}

internal int NativeDiscImage_FindInDirectory(struct NativeDiscImage *image, const struct NativeDiscImageFile *dir, NativeStr8 component, struct NativeDiscImageFile *fileOut, u8 *flagsOut)
{
	u8 *data;
	int size;
	int found = 0;

	if (!NativeDiscImage_ReadDirectoryBytes(image, dir, &data, &size))
	{
		return 0;
	}

	int offset = 0;
	while (offset < size)
	{
		struct NativeDiscImageDirRecord record;
		u8 length = data[offset];

		if (length == 0)
		{
			offset = (offset + (int)NATIVE_DISC_IMAGE_FORM1_DATA_SIZE) & ~((int)NATIVE_DISC_IMAGE_FORM1_DATA_SIZE - 1);
			continue;
		}

		if ((length < 34) || (offset + length > size))
		{
			break;
		}

		if (NativeDiscImage_ParseDirRecord(&data[offset], (size_t)(size - offset), &record) && NativeDiscImage_NameEquals(&record, component))
		{
			fileOut->lba = record.lba;
			fileOut->size = record.size;
			*flagsOut = record.flags;
			found = 1;
			break;
		}

		offset += length;
	}

	free(data);
	return found;
}

internal int NativeDiscImage_LoadRoot(struct NativeDiscImage *image)
{
	u8 sector[NATIVE_DISC_IMAGE_RAW_SECTOR_SIZE];
	struct NativeDiscImageDirRecord root;

	if (!NativeDiscImage_ReadRawSector(image, NATIVE_DISC_IMAGE_PVD_LBA, sector))
	{
		return 0;
	}

	if ((memcmp(&sector[NATIVE_DISC_IMAGE_FORM1_DATA_OFFSET + 1], "CD001", 5) != 0) || (sector[NATIVE_DISC_IMAGE_FORM1_DATA_OFFSET] != 1) ||
	    (sector[NATIVE_DISC_IMAGE_FORM1_DATA_OFFSET + 6] != 1))
	{
		return 0;
	}

	if (!NativeDiscImage_ParseDirRecord(&sector[NATIVE_DISC_IMAGE_FORM1_DATA_OFFSET + NATIVE_DISC_IMAGE_PVD_ROOT_RECORD],
	                                    NATIVE_DISC_IMAGE_FORM1_DATA_SIZE - NATIVE_DISC_IMAGE_PVD_ROOT_RECORD, &root))
	{
		return 0;
	}

	image->root.lba = root.lba;
	image->root.size = root.size;
	return 1;
}

static int NativeDiscImage_Open(struct NativeDiscImage *image, const char *path)
{
	image->file = SDL_IOFromFile(path, "rb");
	if (!image->file) { return 0; }
	if (!NativeDiscImage_LoadRoot(image))
	{
		SDL_CloseIO(image->file);
		image->file = NULL;
		return 0;
	}
	image->available = 1;
	return 1;
}

int NativeDiscImage_Mount(enum NativeDiscImageId id, const char *path)
{
	if ((unsigned)id >= NATIVE_DISC_IMAGE_COUNT) { return 0; }
	struct NativeDiscImage next = {0};
	if (path && !NativeDiscImage_Open(&next, path)) { return 0; }
	struct NativeDiscImage *current = &s_nativeDiscImages[id];
	if (current->file) { SDL_CloseIO(current->file); }
	*current = next;
	s_nativeDiscImageGeneration++;
	return 1;
}

static int NativeDiscImage_MountNamed(enum NativeDiscImageId id, const char *assetsDir, const char *name)
{
	char path[NATIVE_DISC_IMAGE_PATH_MAX];
	if (assetsDir && NativeDiscImage_FindHostImagePath(path, sizeof(path), NativeStr8_FromCString(assetsDir), name) &&
	    NativeDiscImage_Mount(id, path))
	{
		return 1;
	}
	NativeDiscImage_Mount(id, NULL);
	return 0;
}

int NativeDiscImage_Init(const char *assetsDir)
{
	int base = NativeDiscImage_MountNamed(NATIVE_DISC_IMAGE_BASE, assetsDir, NATIVE_DISC_IMAGE_BIN_PATH);
	NativeDiscImage_MountNamed(NATIVE_DISC_IMAGE_EUROPE, assetsDir, NATIVE_DISC_IMAGE_EU_BIN_PATH);
	return base;
}

int NativeDiscImage_ReadBoot(const char *path, char *boot, size_t capacity)
{
	struct NativeDiscImage image = {0};
	if (!path || !boot || !capacity || !NativeDiscImage_Open(&image, path)) { return 0; }
	struct NativeDiscImageFile cnf;
	u8 flags;
	u8 data[NATIVE_DISC_IMAGE_FORM1_DATA_SIZE + 1];
	int ok = NativeDiscImage_FindInDirectory(&image, &image.root, NATIVE_STR8_LIT("SYSTEM.CNF"), &cnf, &flags) &&
	         !(flags & NATIVE_DISC_IMAGE_DIRECTORY_FLAG) && cnf.size && cnf.size < sizeof(data) &&
	         NativeDiscImage_ReadDataSector(&image, cnf.lba, data);
	SDL_CloseIO(image.file);
	if (!ok) { return 0; }
	data[cnf.size] = 0;
	char *line = (char *)data;
	while (*line)
	{
		line += strspn(line, " \t\r\n");
		if (SDL_strncasecmp(line, "BOOT", sizeof("BOOT") - 1) == 0) { break; }
		line += strcspn(line, "\r\n");
	}
	if (!*line) { return 0; }
	line += sizeof("BOOT") - 1;
	line += strspn(line, " \t");
	if (*line++ != '=') { return 0; }
	line += strspn(line, " \t");
	if (SDL_strncasecmp(line, "cdrom:", sizeof("cdrom:") - 1)) { return 0; }
	line += sizeof("cdrom:") - 1;
	line += strspn(line, "/\\");
	size_t length = strcspn(line, "; \t\r\n");
	if (!length || length >= capacity) { return 0; }
	memcpy(boot, line, length);
	boot[length] = 0;
	return 1;
}

u32 NativeDiscImage_Generation(void)
{
	return s_nativeDiscImageGeneration;
}

internal struct NativeDiscImage *NativeDiscImage_Get(enum NativeDiscImageId id)
{
	if ((unsigned int)id >= NATIVE_DISC_IMAGE_COUNT || !s_nativeDiscImages[id].available)
	{
		return NULL;
	}
	return &s_nativeDiscImages[id];
}

int NativeDiscImage_FindFileOn(enum NativeDiscImageId id, const char *path, struct NativeDiscImageFile *fileOut)
{
	struct NativeDiscImage *image = NativeDiscImage_Get(id);
	struct NativeDiscImageFile current;
	u8 flags = NATIVE_DISC_IMAGE_DIRECTORY_FLAG;

	if ((image == NULL) || (path == NULL) || (fileOut == NULL))
	{
		return 0;
	}
	NativeStr8 remaining = NativePath_SkipLeadingSeparators(NativeStr8_FromCString(path));
	current = image->root;

	while (remaining.len != 0)
	{
		NativeStr8 component = NativeDiscImage_NextPathComponent(&remaining);

		if (component.len == 0)
		{
			continue;
		}

		if ((flags & NATIVE_DISC_IMAGE_DIRECTORY_FLAG) == 0)
		{
			return 0;
		}

		if (!NativeDiscImage_FindInDirectory(image, &current, component, &current, &flags))
		{
			return 0;
		}
	}

	if ((flags & NATIVE_DISC_IMAGE_DIRECTORY_FLAG) != 0)
	{
		return 0;
	}

	*fileOut = current;
	return 1;
}

internal int NativeDiscImage_ReadDataBytes(struct NativeDiscImage *image, const struct NativeDiscImageFile *file, u32 offset, void *dst, size_t size)
{
	u8 sector[NATIVE_DISC_IMAGE_FORM1_DATA_SIZE];
	u8 *out = (u8 *)dst;

	if ((file == NULL) || (dst == NULL) || ((u64)offset + size > file->size))
	{
		return 0;
	}

	while (size != 0)
	{
		u32 sectorIndex = offset / NATIVE_DISC_IMAGE_FORM1_DATA_SIZE;
		u32 sectorOffset = offset % NATIVE_DISC_IMAGE_FORM1_DATA_SIZE;
		size_t copySize = NATIVE_DISC_IMAGE_FORM1_DATA_SIZE - sectorOffset;

		if (copySize > size)
		{
			copySize = size;
		}

		if (!NativeDiscImage_ReadDataSector(image, file->lba + sectorIndex, sector))
		{
			return 0;
		}

		memcpy(out, &sector[sectorOffset], copySize);
		out += copySize;
		offset += (u32)copySize;
		size -= copySize;
	}

	return 1;
}

int NativeDiscImage_ReadDataSectorsOn(enum NativeDiscImageId id, const struct NativeDiscImageFile *file, u32 sector, u32 sectorCount, void *dst)
{
	struct NativeDiscImage *image = NativeDiscImage_Get(id);
	u8 *out = (u8 *)dst;

	if ((image == NULL) || (file == NULL) || (dst == NULL))
	{
		return 0;
	}

	u32 fileSectorCount = NativeDiscImage_DataSectorCount(file->size);
	if ((sector > fileSectorCount) || (sectorCount > fileSectorCount - sector))
	{
		return 0;
	}

	for (u32 i = 0; i < sectorCount; i++)
	{
		if (!NativeDiscImage_ReadDataSector(image, file->lba + sector + i, &out[i * NATIVE_DISC_IMAGE_FORM1_DATA_SIZE]))
		{
			return 0;
		}
	}

	return 1;
}

int NativeDiscImage_ReadRawSectorsOn(enum NativeDiscImageId id, const struct NativeDiscImageFile *file, u32 sector, u32 sectorCount, void *dst)
{
	struct NativeDiscImage *image = NativeDiscImage_Get(id);
	u8 *out = (u8 *)dst;

	if ((image == NULL) || (image->file == NULL) || (file == NULL) || (dst == NULL))
	{
		return 0;
	}

	u32 fileSectorCount = NativeDiscImage_RawSectorCount(file->size);
	if ((sector > fileSectorCount) || (sectorCount > fileSectorCount - sector))
	{
		return 0;
	}
	if (sectorCount == 0)
	{
		return 1;
	}
	if (sectorCount == 1)
	{
		// STR streams request one sector at a time.
		u8 raw[NATIVE_DISC_IMAGE_RAW_SECTOR_SIZE];
		if (!NativeDiscImage_ReadRawSector(image, file->lba + sector, raw))
		{
			return 0;
		}
		memcpy(out, &raw[NATIVE_DISC_IMAGE_MODE2_USER_OFFSET], NATIVE_DISC_IMAGE_MODE2_USER_SIZE);
		return 1;
	}

	// One host read per block: seeking to every sector costs a system call each,
	// which stalls a frame on the long music tracks.
	u32 blockSectors = sectorCount < NATIVE_DISC_IMAGE_READ_BLOCK_SECTORS ? sectorCount : NATIVE_DISC_IMAGE_READ_BLOCK_SECTORS;
	u8 *raw = (u8 *)malloc((size_t)blockSectors * NATIVE_DISC_IMAGE_RAW_SECTOR_SIZE);
	if (raw == NULL)
	{
		return 0;
	}

	for (u32 done = 0; done < sectorCount; done += blockSectors)
	{
		u32 count = sectorCount - done < blockSectors ? sectorCount - done : blockSectors;
		u64 offset = (u64)(file->lba + sector + done) * NATIVE_DISC_IMAGE_RAW_SECTOR_SIZE;
		if (SDL_SeekIO(image->file, (Sint64)offset, SDL_IO_SEEK_SET) < 0 ||
		    (SDL_ReadIO(image->file, raw, NATIVE_DISC_IMAGE_RAW_SECTOR_SIZE * count) != NATIVE_DISC_IMAGE_RAW_SECTOR_SIZE * count))
		{
			free(raw);
			return 0;
		}

		for (u32 i = 0; i < count; i++)
		{
			const u8 *current = &raw[(size_t)i * NATIVE_DISC_IMAGE_RAW_SECTOR_SIZE];
			if (!NativeDiscImage_CheckRawSectorHeader(current))
			{
				free(raw);
				return 0;
			}
			memcpy(&out[(size_t)(done + i) * NATIVE_DISC_IMAGE_MODE2_USER_SIZE], &current[NATIVE_DISC_IMAGE_MODE2_USER_OFFSET],
			       NATIVE_DISC_IMAGE_MODE2_USER_SIZE);
		}
	}

	free(raw);
	return 1;
}

int NativeDiscImage_ReadFileBytesOn(enum NativeDiscImageId id, const char *path, int rawSectors, u8 **dataOut, int *sizeOut)
{
	struct NativeDiscImage *image = NativeDiscImage_Get(id);
	struct NativeDiscImageFile file;
	u32 sectorCount;
	u32 size;

	*dataOut = NULL;
	*sizeOut = 0;

	if ((image == NULL) || !NativeDiscImage_FindFileOn(id, path, &file))
	{
		return 0;
	}

	if (rawSectors)
	{
		sectorCount = NativeDiscImage_RawSectorCount(file.size);
		size = sectorCount * NATIVE_DISC_IMAGE_MODE2_USER_SIZE;
	}
	else
	{
		sectorCount = NativeDiscImage_DataSectorCount(file.size);
		size = file.size;
	}

	if ((sectorCount == 0) || (size > 0x7fffffffu))
	{
		return 0;
	}

	u8 *data = (u8 *)malloc((size_t)size);
	if (data == NULL)
	{
		return 0;
	}

	if (rawSectors)
	{
		if (!NativeDiscImage_ReadRawSectorsOn(id, &file, 0, sectorCount, data))
		{
			free(data);
			return 0;
		}
	}
	else if (!NativeDiscImage_ReadDataBytes(image, &file, 0, data, size))
	{
		free(data);
		return 0;
	}

	*dataOut = data;
	*sizeOut = (int)size;
	return 1;
}

int NativeDiscImage_FindFile(const char *path, struct NativeDiscImageFile *fileOut)
{
	return NativeDiscImage_FindFileOn(NATIVE_DISC_IMAGE_BASE, path, fileOut);
}

int NativeDiscImage_ReadDataSectors(const struct NativeDiscImageFile *file, u32 sector, u32 sectorCount, void *dst)
{
	return NativeDiscImage_ReadDataSectorsOn(NATIVE_DISC_IMAGE_BASE, file, sector, sectorCount, dst);
}

int NativeDiscImage_ReadRawSectors(const struct NativeDiscImageFile *file, u32 sector, u32 sectorCount, void *dst)
{
	return NativeDiscImage_ReadRawSectorsOn(NATIVE_DISC_IMAGE_BASE, file, sector, sectorCount, dst);
}

int NativeDiscImage_ReadFileBytes(const char *path, int rawSectors, u8 **dataOut, int *sizeOut)
{
	return NativeDiscImage_ReadFileBytesOn(NATIVE_DISC_IMAGE_BASE, path, rawSectors, dataOut, sizeOut);
}
