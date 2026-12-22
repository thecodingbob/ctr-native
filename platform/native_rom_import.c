// Included by native_rom_catalog.c. Only the worker touches the pending snapshot.
#include <platform/native_rom_import.h>

static struct
{
	SDL_Thread *thread;
	SDL_Semaphore *decision;
	SDL_AtomicInt cancel;
	SDL_AtomicInt result;
	enum NativeRomImportScope scope;
	char source[NATIVE_DISC_IMAGE_PATH_MAX];
	char directory[NATIVE_DISC_IMAGE_PATH_MAX];
	struct NativeRomCatalog next;
} s_romImport;

struct RomImportCue
{
	char expected[NATIVE_DISC_IMAGE_PATH_MAX];
	char source[NATIVE_DISC_IMAGE_PATH_MAX];
	char target[NATIVE_DISC_IMAGE_PATH_MAX];
};

static SDL_EnumerationResult SDLCALL RomImport_FindCue(void *context, const char *dir, const char *name)
{
	struct RomImportCue *cue = context;
	if (SDL_strcasecmp(name, cue->expected)) { return SDL_ENUM_CONTINUE; }
	if (!NativePath_Join(cue->source, sizeof(cue->source), NativeStr8_FromCString(dir), NativeStr8_FromCString(name)) ||
	    !NativePath_Join(cue->target, sizeof(cue->target), NativeStr8_FromCString(s_romImport.directory), NativeStr8_FromCString(name)))
	{
		return SDL_ENUM_FAILURE;
	}
	return SDL_ENUM_SUCCESS;
}

static bool RomImport_CopyBin(FILE *output, const void *context)
{
	const struct NativeRomFile *file = context;
	SDL_IOStream *input = SDL_IOFromFile(file->path, "rb");
	if (!input) { return false; }
	// The source can change while the confirmation prompt is open.
	u32 crc;
	bool ok = NativeRom_Checksum(input, &crc, output, &s_romImport.cancel) && crc == file->crc32;
	return SDL_CloseIO(input) && ok;
}

static bool RomImport_CopyCue(FILE *output, const void *context)
{
	SDL_IOStream *input = SDL_IOFromFile(context, "rb");
	if (!input) { return false; }
	u8 buffer[4096];
	size_t count;
	bool ok = true;
	while ((count = SDL_ReadIO(input, buffer, sizeof(buffer))) != 0)
	{
		if (SDL_GetAtomicInt(&s_romImport.cancel) || fwrite(buffer, 1, count, output) != count)
		{
			ok = false;
			break;
		}
	}
	ok = ok && SDL_GetIOStatus(input) == SDL_IO_STATUS_EOF;
	return SDL_CloseIO(input) && ok;
}

static enum NativeRomImportResult RomImport_Publish(const struct NativeRomFile *file, const char *target,
                                                     const struct RomImportCue *cue)
{
	char *bin = NativeExternalFile_Stage(target, RomImport_CopyBin, file);
	if (!bin) { return ROM_IMPORT_IO_ERROR; }
	char *partner = cue->source[0] ? NativeExternalFile_Stage(cue->target, RomImport_CopyCue, cue->source) : NULL;
	if ((cue->source[0] && !partner) || SDL_GetAtomicInt(&s_romImport.cancel))
	{
		NativeExternalFile_Discard(bin);
		NativeExternalFile_Discard(partner);
		return ROM_IMPORT_IO_ERROR;
	}

	// Publish the BIN last. A directory scan never sees a half-installed BIN.
	if (partner && !NativeExternalFile_PublishNew(partner, cue->target))
	{
		NativeExternalFile_Discard(bin);
		return ROM_IMPORT_IO_ERROR;
	}
	if (!NativeExternalFile_PublishNew(bin, target))
	{
		if (cue->source[0]) { SDL_RemovePath(cue->target); }
		return ROM_IMPORT_IO_ERROR;
	}
	return ROM_IMPORT_ADDED;
}

static const char *RomImport_Duplicate(const struct RomCache *cache, const struct NativeRomFile *file)
{
	const char *duplicate = NULL;
	for (size_t i = 0; i < cache->count; i++)
	{
		const struct RomCacheRecord *record = &cache->records[i];
		if (record->hasChecksum && record->crc32 == file->crc32 && NativeRom_FindBoot(record->boot) == file->id)
		{
			duplicate = record->name;
			if (!strcmp(duplicate, NativeRom_Filename(file))) { return duplicate; }
		}
	}
	const struct NativeRomFile *chosen = &s_romImport.next.files[file->id];
	if (chosen->status != NATIVE_ROM_MISSING && chosen->crc32 == file->crc32) { return NativeRom_Filename(chosen); }
	return duplicate;
}

static enum NativeRomImportResult RomImport_Install(struct RomCache *cache, struct NativeRomFile *file)
{
	const char *name = NativeRom_Filename(file);
	const char *duplicate = RomImport_Duplicate(cache, file);
	if (duplicate && strcmp(duplicate, name)) { return ROM_IMPORT_ALREADY_PRESENT; }
	char target[NATIVE_DISC_IMAGE_PATH_MAX], parent[NATIVE_DISC_IMAGE_PATH_MAX];
	if (!NativePath_Join(target, sizeof(target), NativeStr8_FromCString(s_romImport.directory), NativeStr8_FromCString(name)))
	{
		return ROM_IMPORT_IO_ERROR;
	}
	if (!NativePath_Parent(parent, sizeof(parent), NativeStr8_FromCString(file->path))) { strcpy(parent, "."); }
	struct RomImportCue cue = {0};
	SDL_strlcpy(cue.expected, name, sizeof(cue.expected));
	strcpy(strrchr(cue.expected, '.'), ".cue");
	if (!SDL_EnumerateDirectory(parent, RomImport_FindCue, &cue)) { return ROM_IMPORT_IO_ERROR; }
	SDL_PathInfo info;
	if (duplicate)
	{
		if (!cue.source[0] || SDL_GetPathInfo(cue.target, &info)) { return ROM_IMPORT_ALREADY_PRESENT; }
		char *partner = NativeExternalFile_Stage(cue.target, RomImport_CopyCue, cue.source);
		return NativeExternalFile_PublishNew(partner, cue.target) ? ROM_IMPORT_ADDED : ROM_IMPORT_IO_ERROR;
	}
	if (SDL_GetPathInfo(target, &info) || (cue.source[0] && SDL_GetPathInfo(cue.target, &info)))
	{
		return ROM_IMPORT_COLLISION;
	}
	if (SDL_GetAtomicInt(&s_romImport.cancel)) { return ROM_IMPORT_CANCELLED; }
	enum NativeRomImportResult result = RomImport_Publish(file, target, &cue);
	if (result == ROM_IMPORT_ADDED)
	{
		SDL_strlcpy(file->path, target, sizeof(file->path));
		NativeRom_Consider(&s_romImport.next, file);
		RomCache_Add(cache, file);
	}
	return result;
}

static enum NativeRomImportResult RomImport_Run(void)
{
	struct NativeRomFile file;
	enum NativeRomStatus status = NativeRom_CheckSource(s_romImport.source, &file, &s_romImport.cancel);
	if (status == NATIVE_ROM_IO_ERROR) { return ROM_IMPORT_IO_ERROR; }
	if (status == NATIVE_ROM_UNKNOWN) { return ROM_IMPORT_UNKNOWN; }
	if (s_romImport.scope == ROM_IMPORT_BASE_ONLY && file.id != NATIVE_DISC_IMAGE_BASE) { return ROM_IMPORT_WRONG_REGION; }
	if (status == NATIVE_ROM_MISMATCH)
	{
		SDL_SetAtomicInt(&s_romImport.result, ROM_IMPORT_CONFIRM_MISMATCH);
		SDL_WaitSemaphore(s_romImport.decision);
	}
	if (SDL_GetAtomicInt(&s_romImport.cancel)) { return ROM_IMPORT_CANCELLED; }
	if (!SDL_CreateDirectory(s_romImport.directory)) { return ROM_IMPORT_IO_ERROR; }

	struct RomCache cache = {0};
	enum NativeRomImportResult result = ROM_IMPORT_IO_ERROR;
	if (RomCache_Prepare(&cache, &s_romImport.next, s_romImport.directory))
	{
		result = RomImport_Install(&cache, &file);
		if (result == ROM_IMPORT_ADDED || result == ROM_IMPORT_ALREADY_PRESENT) { RomCache_Commit(&cache); }
	}
	SDL_free(cache.records);
	return result;
}

static int SDLCALL RomImport_Worker(void *unused)
{
	(void)unused;
	enum NativeRomImportResult result = RomImport_Run();
	if (result != ROM_IMPORT_ADDED && SDL_GetAtomicInt(&s_romImport.cancel)) { result = ROM_IMPORT_CANCELLED; }
	SDL_SetAtomicInt(&s_romImport.result, result);
	return 0;
}

bool NativeRomImport_Begin(const char *assetsDir, const char *source, enum NativeRomImportScope scope)
{
	if (s_romImport.thread || !source || !*source || !NativeRom_Directory(s_romImport.directory, assetsDir) ||
	    SDL_strlcpy(s_romImport.source, source, sizeof(s_romImport.source)) >= sizeof(s_romImport.source)) { return false; }
	s_romImport.scope = scope;
	s_romImport.decision = SDL_CreateSemaphore(0);
	if (!s_romImport.decision) { return false; }
	SDL_SetAtomicInt(&s_romImport.cancel, 0);
	SDL_SetAtomicInt(&s_romImport.result, ROM_IMPORT_WORKING);
	s_romImport.thread = SDL_CreateThread(RomImport_Worker, "rom-import", NULL);
	if (!s_romImport.thread) { SDL_DestroySemaphore(s_romImport.decision); }
	return s_romImport.thread != NULL;
}

static void RomImport_Join(void)
{
	SDL_WaitThread(s_romImport.thread, NULL);
	SDL_DestroySemaphore(s_romImport.decision);
	s_romImport.thread = NULL;
}

enum NativeRomImportResult NativeRomImport_Poll(struct NativeRomCatalog *catalog)
{
	if (!s_romImport.thread) { return ROM_IMPORT_IDLE; }
	enum NativeRomImportResult result = SDL_GetAtomicInt(&s_romImport.result);
	if (result == ROM_IMPORT_CONFIRM_MISMATCH && SDL_GetAtomicInt(&s_romImport.cancel)) { return ROM_IMPORT_WORKING; }
	if (result == ROM_IMPORT_WORKING || result == ROM_IMPORT_CONFIRM_MISMATCH) { return result; }
	RomImport_Join();
	if (result == ROM_IMPORT_ADDED || result == ROM_IMPORT_ALREADY_PRESENT) { *catalog = s_romImport.next; }
	return result;
}

void NativeRomImport_Confirm(void)
{
	if (s_romImport.thread && SDL_CompareAndSwapAtomicInt(&s_romImport.result, ROM_IMPORT_CONFIRM_MISMATCH, ROM_IMPORT_WORKING))
	{
		SDL_SignalSemaphore(s_romImport.decision);
	}
}

void NativeRomImport_Cancel(void)
{
	if (!s_romImport.thread) { return; }
	SDL_SetAtomicInt(&s_romImport.cancel, 1);
	SDL_SignalSemaphore(s_romImport.decision);
}

void NativeRomImport_Shutdown(void)
{
	if (!s_romImport.thread) { return; }
	NativeRomImport_Cancel();
	RomImport_Join();
}
