// Included by native_rom_catalog.c. The cache stores observations, never a
// verification decision or a slot number, so catalog changes apply on every scan.
#include <platform/native_external_file.h>

#define ROM_CACHE_NAME ".expanded-rom-cache"
#define ROM_CACHE_VERSION "CTRROM01"

struct RomCacheRecord
{
	Uint64 size;
	SDL_Time modified;
	SDL_Time created;
	char name[NATIVE_DISC_IMAGE_PATH_MAX];
	char boot[ROM_BOOT_BYTES];
	u32 hasChecksum;
	u32 crc32;
	u32 digest;
};

struct RomCache
{
	struct RomCacheRecord *records;
	size_t count;
};

static bool RomCache_Write(FILE *stream, const void *context)
{
	const struct RomCache *cache = context;
	return fwrite(ROM_CACHE_VERSION, 1, sizeof(ROM_CACHE_VERSION), stream) == sizeof(ROM_CACHE_VERSION) &&
	       fwrite(cache->records, sizeof(*cache->records), cache->count, stream) == cache->count;
}

static u32 RomCache_Digest(const struct RomCacheRecord *record)
{
	return SDL_crc32(0, record, offsetof(struct RomCacheRecord, digest));
}

// Merge the sorted directory listing and the previous records by exact filename.
// Removed entries are skipped; a corrupt entry cannot invalidate its neighbors.
static bool RomCache_Load(const char *path, char **names, int count, struct RomCacheRecord *records)
{
	SDL_IOStream *stream = SDL_IOFromFile(path, "rb");
	if (!stream) { return false; }
	bool clean = false;
	char version[sizeof(ROM_CACHE_VERSION)];
	if (SDL_ReadIO(stream, version, sizeof(version)) == sizeof(version) && !memcmp(version, ROM_CACHE_VERSION, sizeof(version)))
	{
		clean = true;
		int index = 0;
		struct RomCacheRecord entry;
		size_t bytes;
		while ((bytes = SDL_ReadIO(stream, &entry, sizeof(entry))) == sizeof(entry))
		{
			if (entry.digest != RomCache_Digest(&entry) || !memchr(entry.name, 0, sizeof(entry.name)) ||
			    !memchr(entry.boot, 0, sizeof(entry.boot))) { clean = false; continue; }
			while (index < count && strcmp(names[index], entry.name) < 0) { index++; }
			if (index < count && !strcmp(names[index], entry.name)) { records[index++] = entry; }
			else { clean = false; }
		}
		if (bytes || SDL_GetIOStatus(stream) != SDL_IO_STATUS_EOF) { clean = false; }
	}
	SDL_CloseIO(stream);
	return clean;
}

static bool RomCache_Matches(const struct RomCacheRecord *entry, const SDL_PathInfo *info)
{
	return info->modify_time != 0 && entry->size == info->size &&
	       entry->modified == info->modify_time && entry->created == info->create_time;
}

static int RomCache_CompareNames(const void *a, const void *b)
{
	return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static bool RomCache_ScanFile(struct NativeRomCatalog *catalog, const char *dir, const char *name,
                              struct RomCacheRecord *entry, bool *dirty)
{
	struct NativeRomFile file = {0};
	SDL_PathInfo info;
	if (!NativePath_Join(file.path, sizeof(file.path), NativeStr8_FromCString(dir), NativeStr8_FromCString(name)) ||
	    !SDL_GetPathInfo(file.path, &info)) { return false; }
	if (info.type != SDL_PATHTYPE_FILE)
	{
		if (entry && entry->name[0]) { entry->name[0] = 0; *dirty = true; }
		return true;
	}

	if (entry && entry->name[0] && RomCache_Matches(entry, &info))
	{
		file.id = NativeRom_FindBoot(entry->boot);
		if (file.id == NATIVE_DISC_IMAGE_COUNT) { return true; }
		if (entry->hasChecksum)
		{
			file.crc32 = entry->crc32;
			file.status = NativeRom_Verify(file.id, file.crc32);
			NativeRom_Consider(catalog, &file);
			return true;
		}
	}

	char boot[ROM_BOOT_BYTES] = {0};
	file.status = NativeRom_Inspect(file.path, &file, boot);
	if (file.status == NATIVE_ROM_IO_ERROR) { return false; }
	NativeRom_Consider(catalog, &file);
	*dirty = true;
	if (entry)
	{
		memset(entry, 0, sizeof(*entry));
		if (info.modify_time)
		{
			entry->size = info.size;
			entry->modified = info.modify_time;
			entry->created = info.create_time;
			entry->hasChecksum = file.status != NATIVE_ROM_UNKNOWN;
			entry->crc32 = file.crc32;
			SDL_strlcpy(entry->name, name, sizeof(entry->name));
			SDL_strlcpy(entry->boot, boot, sizeof(entry->boot));
			entry->digest = RomCache_Digest(entry);
		}
	}
	return true;
}

static bool RomCache_ScanDirectory(struct NativeRomCatalog *catalog, const char *dir)
{
	int count;
	char **names = SDL_GlobDirectory(dir, "*.bin", SDL_GLOB_CASEINSENSITIVE, &count);
	if (!names) { return false; }
	SDL_qsort(names, count, sizeof(*names), RomCache_CompareNames);

	char path[NATIVE_DISC_IMAGE_PATH_MAX];
	SDL_PathInfo info;
	bool hasPath = NativePath_Join(path, sizeof(path), NativeStr8_FromCString(dir), NATIVE_STR8_LIT(ROM_CACHE_NAME)) &&
	               (!SDL_GetPathInfo(path, &info) || info.type == SDL_PATHTYPE_FILE);
	struct RomCache cache = {0};
	bool dirty = true;
	if (count && hasPath)
	{
		cache.records = SDL_calloc(count, sizeof(*cache.records));
		if (cache.records) { dirty = !RomCache_Load(path, names, count, cache.records); }
	}

	bool ok = true;
	for (int i = 0; i < count; i++)
	{
		struct RomCacheRecord *entry = cache.records ? &cache.records[i] : NULL;
		if (!RomCache_ScanFile(catalog, dir, names[i], entry, &dirty))
		{
			ok = false;
			break;
		}
		if (entry && entry->name[0]) { cache.records[cache.count++] = *entry; }
	}
	if (ok && dirty && hasPath && (!count || cache.records))
	{
		if (cache.count) { NativeExternalFile_SaveAtomic(path, RomCache_Write, &cache); }
		else { SDL_RemovePath(path); }
	}
	SDL_free(cache.records);
	SDL_free(names);
	return ok;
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
	    (info.type != SDL_PATHTYPE_DIRECTORY || !RomCache_ScanDirectory(&next, dir))) { return false; }
	*catalog = next;
	return true;
}
