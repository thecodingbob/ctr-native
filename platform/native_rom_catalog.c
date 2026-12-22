#include <platform/native_rom_catalog.h>
#include <platform/native_path.h>
#include <SDL3/SDL.h>
#include <string.h>

// Redump, Sony PlayStation: CRC32 of the entire raw BIN, including sector headers.
static const u32 s_romUsChecksums[] = {0x9a742438u};
static const u32 s_romEuChecksums[] = {0x2a98762fu, 0xf21229a3u};

static const struct
{
	const char *title;
	const char *boot;
	const u32 *checksums;
	size_t count;
} s_romDefinitions[NATIVE_DISC_IMAGE_COUNT] = {
	[NATIVE_DISC_IMAGE_BASE] = {"Crash Team Racing (NTSC-U)", "SCUS_944.26", s_romUsChecksums, SDL_arraysize(s_romUsChecksums)},
	[NATIVE_DISC_IMAGE_EUROPE] = {"Crash Team Racing (PAL-EU)", "SCES_021.05", s_romEuChecksums, SDL_arraysize(s_romEuChecksums)},
};

const char *NativeRom_Title(enum NativeDiscImageId id)
{
	return (unsigned)id < NATIVE_DISC_IMAGE_COUNT ? s_romDefinitions[id].title : "";
}

const char *NativeRom_Filename(const struct NativeRomFile *file)
{
	const char *name = file->path;
	for (const char *p = name; *p; p++)
	{
		if (NativePath_IsSeparator((u8)*p)) { name = p + 1; }
	}
	return name;
}

static bool NativeRom_IsBin(const char *name)
{
	const char *extension = strrchr(name, '.');
	return extension && SDL_strcasecmp(extension, ".bin") == 0;
}

static bool NativeRom_Checksum(SDL_IOStream *stream, u32 *out)
{
	if (SDL_SeekIO(stream, 0, SDL_IO_SEEK_SET) < 0) { return false; }

	// Slicing-by-8 keeps the full-disc scan off the byte-at-a-time dependency chain.
	// SDL complements both input and output, so undo that for the raw lookup table.
	u32 table[8][256];
	for (unsigned i = 0; i < SDL_arraysize(table[0]); i++)
	{
		u8 byte = (u8)i;
		table[0][i] = ~SDL_crc32(UINT32_MAX, &byte, 1);
	}
	for (size_t slice = 1; slice < SDL_arraysize(table); slice++)
	{
		for (unsigned i = 0; i < SDL_arraysize(table[0]); i++)
		{
			u32 previous = table[slice - 1][i];
			table[slice][i] = table[0][(u8)previous] ^ (previous >> 8);
		}
	}

	u8 buffer[64 * 1024];
	u32 crc = UINT32_MAX;
	size_t count;
	while ((count = SDL_ReadIO(stream, buffer, sizeof(buffer))) != 0)
	{
		const u8 *p = buffer;
		while (count >= 8)
		{
			u32 word;
			memcpy(&word, p, sizeof(word));
			crc ^= SDL_Swap32LE(word);
			crc = table[7][(u8)crc] ^ table[6][(u8)(crc >> 8)] ^ table[5][(u8)(crc >> 16)] ^ table[4][crc >> 24] ^
			      table[3][p[4]] ^ table[2][p[5]] ^ table[1][p[6]] ^ table[0][p[7]];
			p += 8;
			count -= 8;
		}
		for (size_t i = 0; i < count; i++) { crc = table[0][(u8)crc ^ p[i]] ^ (crc >> 8); }
	}
	if (SDL_GetIOStatus(stream) != SDL_IO_STATUS_EOF) { return false; }
	*out = ~crc;
	return true;
}

static enum NativeRomStatus NativeRom_Verify(enum NativeDiscImageId id, u32 crc)
{
	for (size_t i = 0; i < s_romDefinitions[id].count; i++)
	{
		if (s_romDefinitions[id].checksums[i] == crc) { return NATIVE_ROM_VERIFIED; }
	}
	return NATIVE_ROM_MISMATCH;
}

static enum NativeRomStatus NativeRom_Inspect(SDL_IOStream *stream, struct NativeRomFile *file)
{
	char boot[64];
	if (!NativeDiscImage_ReadBoot(stream, boot, sizeof(boot)))
	{
		return SDL_GetIOStatus(stream) == SDL_IO_STATUS_ERROR ? NATIVE_ROM_IO_ERROR : NATIVE_ROM_UNKNOWN;
	}
	for (int id = 0; id < NATIVE_DISC_IMAGE_COUNT; id++)
	{
		if (SDL_strcasecmp(boot, s_romDefinitions[id].boot) != 0) { continue; }
		if (!NativeRom_Checksum(stream, &file->crc32)) { return NATIVE_ROM_IO_ERROR; }
		file->id = id;
		return NativeRom_Verify(id, file->crc32);
	}
	return NATIVE_ROM_UNKNOWN;
}

enum NativeRomStatus NativeRom_Identify(const char *path, struct NativeRomFile *file)
{
	*file = (struct NativeRomFile){.id = NATIVE_DISC_IMAGE_COUNT, .status = NATIVE_ROM_UNKNOWN};
	if (!path || !NativeRom_IsBin(path)) { return file->status; }
	SDL_PathInfo info;
	if (strlen(path) >= sizeof(file->path) || !SDL_GetPathInfo(path, &info))
	{
		file->status = NATIVE_ROM_IO_ERROR;
		return file->status;
	}
	if (info.type != SDL_PATHTYPE_FILE) { return file->status; }
	SDL_IOStream *stream = SDL_IOFromFile(path, "rb");
	file->status = stream ? NativeRom_Inspect(stream, file) : NATIVE_ROM_IO_ERROR;
	if (stream && !SDL_CloseIO(stream)) { file->status = NATIVE_ROM_IO_ERROR; }
	if (file->status == NATIVE_ROM_VERIFIED || file->status == NATIVE_ROM_MISMATCH)
	{
		SDL_strlcpy(file->path, path, sizeof(file->path));
	}
	return file->status;
}

bool NativeRom_Consider(struct NativeRomCatalog *catalog, const struct NativeRomFile *file)
{
	if ((unsigned)file->id >= NATIVE_DISC_IMAGE_COUNT ||
	    (file->status != NATIVE_ROM_VERIFIED && file->status != NATIVE_ROM_MISMATCH)) { return false; }

	struct NativeRomFile *current = &catalog->files[file->id];
	if (current->status == file->status)
	{
		int order = SDL_strcasecmp(NativeRom_Filename(file), NativeRom_Filename(current));
		if (order > 0 || (order == 0 && strcmp(file->path, current->path) >= 0)) { return false; }
	}
	else if (current->status == NATIVE_ROM_VERIFIED) { return false; }
	*current = *file;
	return true;
}

static SDL_EnumerationResult SDLCALL NativeRom_ScanEntry(void *context, const char *dir, const char *name)
{
	if (!NativeRom_IsBin(name)) { return SDL_ENUM_CONTINUE; }
	char path[NATIVE_DISC_IMAGE_PATH_MAX];
	if (!NativePath_Join(path, sizeof(path), NativeStr8_FromCString(dir), NativeStr8_FromCString(name))) { return SDL_ENUM_FAILURE; }
	struct NativeRomFile candidate;
	if (NativeRom_Identify(path, &candidate) == NATIVE_ROM_IO_ERROR) { return SDL_ENUM_FAILURE; }
	NativeRom_Consider(context, &candidate);
	return SDL_ENUM_CONTINUE;
}

bool NativeRom_Scan(struct NativeRomCatalog *catalog, const char *assetsDir)
{
	if (!assetsDir || !*assetsDir) { return false; }
	char dir[NATIVE_DISC_IMAGE_PATH_MAX];
	if (!NativePath_Join(dir, sizeof(dir), NativeStr8_FromCString(assetsDir), NATIVE_STR8_LIT("ROMS"))) { return false; }

	struct NativeRomCatalog next = {0};
	for (int id = 0; id < NATIVE_DISC_IMAGE_COUNT; id++) { next.files[id].id = id; }
	SDL_PathInfo info;
	if (SDL_GetPathInfo(dir, &info) &&
	    (info.type != SDL_PATHTYPE_DIRECTORY || !SDL_EnumerateDirectory(dir, NativeRom_ScanEntry, &next))) { return false; }
	*catalog = next;
	return true;
}
