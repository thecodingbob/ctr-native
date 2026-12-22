// Included by native_rom_catalog.c. The cache stores observations, never a
// verification decision or a slot number, so catalog changes apply on every scan.
#include <platform/native_external_file.h>
#include <platform/native_log.h>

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
	char path[NATIVE_DISC_IMAGE_PATH_MAX];
	bool dirty;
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

static void RomCache_Set(struct RomCacheRecord *entry, const SDL_PathInfo *info, const char *name,
                         const char *boot, const struct NativeRomFile *file)
{
	memset(entry, 0, sizeof(*entry));
	if (!info->modify_time) { return; }
	entry->size = info->size;
	entry->modified = info->modify_time;
	entry->created = info->create_time;
	entry->hasChecksum = file->status != NATIVE_ROM_UNKNOWN;
	entry->crc32 = file->crc32;
	SDL_strlcpy(entry->name, name, sizeof(entry->name));
	SDL_strlcpy(entry->boot, boot, sizeof(entry->boot));
	entry->digest = RomCache_Digest(entry);
}

enum RomDuplicate
{
	ROM_DUPLICATE_NONE,
	ROM_DUPLICATE_OTHER_NAME,
	ROM_DUPLICATE_SAME_NAME,
};

struct RomScan
{
	struct NativeRomCatalog *catalog;
	SDL_AtomicInt *cancel;
	const struct NativeRomFile *source;
	enum RomDuplicate duplicate;
};

static bool RomScan_Cancelled(const struct RomScan *scan)
{
	return scan->cancel && SDL_GetAtomicInt(scan->cancel);
}

static void RomScan_Consider(struct RomScan *scan, const struct NativeRomFile *file)
{
	// An installed copy can match the import even when another BIN wins the slot.
	const struct NativeRomFile *source = scan->source;
	if (source && file->id == source->id && file->crc32 == source->crc32 &&
	    scan->duplicate != ROM_DUPLICATE_SAME_NAME)
	{
		scan->duplicate = !strcmp(NativeRom_Filename(file), NativeRom_Filename(source))
		    ? ROM_DUPLICATE_SAME_NAME : ROM_DUPLICATE_OTHER_NAME;
	}
	NativeRom_Consider(scan->catalog, file);
}

static bool RomCache_ScanFile(struct RomScan *scan, const char *dir, const char *name,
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
			RomScan_Consider(scan, &file);
			return true;
		}
	}

	char boot[ROM_BOOT_BYTES] = {0};
	file.status = NativeRom_Inspect(file.path, &file, boot, scan->cancel);
	if (file.status == NATIVE_ROM_IO_ERROR) { return false; }
	if (file.status != NATIVE_ROM_UNKNOWN) { RomScan_Consider(scan, &file); }
	*dirty = true;
	if (entry) { RomCache_Set(entry, &info, name, boot, &file); }
	return true;
}

static void NativeRom_Clear(struct NativeRomCatalog *catalog)
{
	*catalog = (struct NativeRomCatalog){0};
	for (int id = 0; id < NATIVE_DISC_IMAGE_COUNT; id++) { catalog->files[id].id = id; }
}

static bool RomCache_Prepare(struct RomCache *cache, struct RomScan *scan, const char *dir)
{
	NativeRom_Clear(scan->catalog);
	int count;
	char **names = SDL_GlobDirectory(dir, "*.bin", SDL_GLOB_CASEINSENSITIVE, &count);
	if (!names) { return false; }
	SDL_qsort(names, count, sizeof(*names), RomCache_CompareNames);

	SDL_PathInfo info;
	if (NativePath_Join(cache->path, sizeof(cache->path), NativeStr8_FromCString(dir), NATIVE_STR8_LIT(ROM_CACHE_NAME)) &&
	    (!SDL_GetPathInfo(cache->path, &info) || info.type == SDL_PATHTYPE_FILE))
	{
		// Reserve one additional record so an import can reuse this scan.
		cache->records = SDL_calloc((size_t)count + 1, sizeof(*cache->records));
		if (cache->records) { cache->dirty = !RomCache_Load(cache->path, names, count, cache->records); }
	}

	for (int i = 0; i < count; i++)
	{
		if (RomScan_Cancelled(scan)) { break; }
		struct RomCacheRecord *entry = cache->records ? &cache->records[i] : NULL;
		if (!RomCache_ScanFile(scan, dir, names[i], entry, &cache->dirty))
		{
			if (RomScan_Cancelled(scan)) { break; }
			fprintf(stderr, NATIVE_LOG_PREFIX "Warning: skipping unreadable ROM: %s/%s\n", dir, names[i]);
			if (entry && entry->name[0]) { cache->dirty = true; }
			continue;
		}
		if (entry && entry->name[0]) { cache->records[cache->count++] = *entry; }
	}
	SDL_free(names);
	return !RomScan_Cancelled(scan);
}

static void RomCache_Commit(const struct RomCache *cache)
{
	if (!cache->dirty || !cache->records) { return; }
	if (cache->count) { NativeExternalFile_SaveAtomic(cache->path, RomCache_Write, cache); }
	else { SDL_RemovePath(cache->path); }
}

static void RomCache_Add(struct RomCache *cache, const struct NativeRomFile *file)
{
	SDL_PathInfo info;
	if (!cache->records || !SDL_GetPathInfo(file->path, &info) || !info.modify_time) { return; }
	const char *name = NativeRom_Filename(file);
	size_t index = 0;
	while (index < cache->count && strcmp(cache->records[index].name, name) < 0) { index++; }
	struct RomCacheRecord *entry = &cache->records[index];
	memmove(entry + 1, entry, (cache->count - index) * sizeof(*entry));
	RomCache_Set(entry, &info, name, s_romDefinitions[file->id].boot, file);
	cache->count++;
	cache->dirty = true;
}

static bool NativeRom_Directory(char *dir, const char *assetsDir)
{
	return assetsDir && *assetsDir && NativePath_Join(dir, NATIVE_DISC_IMAGE_PATH_MAX, NativeStr8_FromCString(assetsDir), NATIVE_STR8_LIT(NATIVE_ROM_DIRECTORY));
}

bool NativeRom_Scan(struct NativeRomCatalog *catalog, const char *assetsDir)
{
	char dir[NATIVE_DISC_IMAGE_PATH_MAX];
	if (!NativeRom_Directory(dir, assetsDir)) { return false; }
	struct NativeRomCatalog next;
	SDL_PathInfo info;
	if (!SDL_GetPathInfo(dir, &info))
	{
		NativeRom_Clear(&next);
	}
	else
	{
		struct RomCache cache = {0};
		struct RomScan scan = {.catalog = &next};
		bool ok = info.type == SDL_PATHTYPE_DIRECTORY && RomCache_Prepare(&cache, &scan, dir);
		if (ok) { RomCache_Commit(&cache); }
		SDL_free(cache.records);
		if (!ok) { return false; }
	}
	*catalog = next;
	return true;
}
