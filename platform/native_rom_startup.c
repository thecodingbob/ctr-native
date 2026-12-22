#include <platform/native_folder_dialog.h>
#include <platform/native_rom_library.h>
#include <platform/native_log.h>
#include <SDL3/SDL.h>
#include <stdio.h>

static struct NativeRomCatalog s_romCatalog;
static u32 s_mountedCrc[NATIVE_DISC_IMAGE_COUNT];

const struct NativeRomFile *NativeRomLibrary_Get(enum NativeDiscImageId id)
{
	return &s_romCatalog.files[id];
}

static bool RomLibrary_IsMounted(enum NativeDiscImageId id, const struct NativeRomFile *file)
{
	const char *active = NativeDiscImage_Path(id);
	if (file->status == NATIVE_ROM_MISSING) { return !active; }
	return active && s_mountedCrc[id] == file->crc32 && !strcmp(active, file->path);
}

bool NativeRomLibrary_RestartRequired(void)
{
	const struct NativeRomFile *base = NativeRomLibrary_Get(NATIVE_DISC_IMAGE_BASE);
	return base->status != NATIVE_ROM_MISSING && !RomLibrary_IsMounted(NATIVE_DISC_IMAGE_BASE, base);
}

static bool RomLibrary_Mount(enum NativeDiscImageId id, const struct NativeRomFile *file)
{
	const char *path = file && file->status != NATIVE_ROM_MISSING ? file->path : NULL;
	if (!NativeDiscImage_Mount(id, path)) { return false; }
	s_mountedCrc[id] = path ? file->crc32 : 0;
	return true;
}

static bool RomLibrary_SyncOptional(FILE *output)
{
	bool ok = true;
	for (int id = 0; id < NATIVE_DISC_IMAGE_COUNT; id++)
	{
		if (id == NATIVE_DISC_IMAGE_BASE) { continue; }
		const struct NativeRomFile *file = NativeRomLibrary_Get(id);
		if (!RomLibrary_IsMounted(id, file) && !RomLibrary_Mount(id, file))
		{
			fprintf(output, NATIVE_LOG_PREFIX "Warning: cannot mount %s: %s\n", NativeRom_Title(id), file->path);
			ok = false;
		}
	}
	return ok;
}

enum NativeRomImportResult NativeRomLibrary_Poll(void)
{
	struct NativeRomCatalog next;
	enum NativeRomImportResult result = NativeRomImport_Poll(&next);
	if (result != ROM_IMPORT_ADDED && result != ROM_IMPORT_ALREADY_PRESENT) { return result; }

	const struct NativeRomFile *previous = NativeRomLibrary_Get(NATIVE_DISC_IMAGE_BASE);
	const struct NativeRomFile *base = &next.files[NATIVE_DISC_IMAGE_BASE];
	bool changed = previous->crc32 != base->crc32 || strcmp(previous->path, base->path) != 0;
	s_romCatalog = next;
	if (!RomLibrary_SyncOptional(stderr)) { return ROM_IMPORT_MOUNT_FAILED; }
	if (changed && NativeRomLibrary_RestartRequired()) { return ROM_IMPORT_RESTART_REQUIRED; }
	return result;
}

static bool RomStartup_Enter(FILE *input, FILE *output, const char *prompt)
{
	fprintf(output, NATIVE_LOG_PREFIX "%s\n", prompt);
	fflush(output);
	char line[4];
	return fgets(line, sizeof(line), input) && (!strcmp(line, "\n") || !strcmp(line, "\r\n"));
}

static bool RomStartup_Confirm(FILE *input, FILE *output, const char *path)
{
	fprintf(output, NATIVE_LOG_PREFIX "Warning: NTSC-U checksum mismatch: %s\n", path);
	return RomStartup_Enter(input, output, "Press ENTER to try loading this image anyway. Any other input exits.");
}

static enum NativeRomImportResult RomStartup_Import(const char *assets, FILE *input, FILE *output)
{
	const char *source = NativeFolderDialog_Path();
	if (!NativeRomImport_Begin(assets, source, ROM_IMPORT_BASE_ONLY)) { return ROM_IMPORT_IO_ERROR; }
	for (;;)
	{
		enum NativeRomImportResult result = NativeRomImport_Poll(&s_romCatalog);
		if (result == ROM_IMPORT_CONFIRM_MISMATCH)
		{
			if (RomStartup_Confirm(input, output, source)) { NativeRomImport_Confirm(); }
			else { NativeRomImport_Cancel(); }
		}
		else if (result != ROM_IMPORT_WORKING) { return result; }
		SDL_Delay(10);
	}
}

static bool RomStartup_SelectBase(const char *assets, FILE *input, FILE *output)
{
	fprintf(output, NATIVE_LOG_PREFIX "Required NTSC-U image missing in %s/" NATIVE_ROM_DIRECTORY ".\n", assets);
	while (RomStartup_Enter(input, output, "Press ENTER to select the NTSC-U BIN file."))
	{
		enum NativeFolderDialogResult dialog = NativeFileDialog_SelectStartupRom();
		if (dialog != NATIVE_FOLDER_DIALOG_SELECTED)
		{
			if (dialog == NATIVE_FOLDER_DIALOG_ERROR)
			{
				fprintf(output, NATIVE_LOG_PREFIX "Cannot select a BIN file: %s\n", SDL_GetError());
			}
			return false;
		}
		enum NativeRomImportResult result = RomStartup_Import(assets, input, output);
		if (result == ROM_IMPORT_ADDED || result == ROM_IMPORT_ALREADY_PRESENT) { return true; }
		if (result == ROM_IMPORT_CANCELLED) { return false; }
		if (result == ROM_IMPORT_WRONG_REGION || result == ROM_IMPORT_UNKNOWN)
		{
			fprintf(output, NATIVE_LOG_PREFIX "The selected file is not a Crash Team Racing NTSC-U image.\n");
		}
		else if (result == ROM_IMPORT_COLLISION)
		{
			fprintf(output, NATIVE_LOG_PREFIX "A different BIN or CUE already has this name. No file was replaced.\n");
		}
		else { fprintf(output, NATIVE_LOG_PREFIX "Cannot import the image. Check permissions and available space.\n"); }
	}
	return false;
}

static void NativeRom_UnmountAll(void)
{
	for (int id = 0; id < NATIVE_DISC_IMAGE_COUNT; id++)
	{
		if (NativeDiscImage_Path(id)) { RomLibrary_Mount(id, NULL); }
	}
}

static bool NativeRom_Startup(const char *assets, FILE *input, FILE *output)
{
	if (!NativeRom_Scan(&s_romCatalog, assets))
	{
		fprintf(output, NATIVE_LOG_PREFIX "Cannot scan %s/" NATIVE_ROM_DIRECTORY ".\n", assets);
		return false;
	}

	const struct NativeRomFile *base = &s_romCatalog.files[NATIVE_DISC_IMAGE_BASE];
	if (base->status == NATIVE_ROM_MISSING)
	{
		// The importer already asks for consent before installing a modified image.
		if (!RomStartup_SelectBase(assets, input, output)) { return false; }
	}
	else if (base->status == NATIVE_ROM_MISMATCH && !RomStartup_Confirm(input, output, base->path)) { return false; }

	if (!RomLibrary_Mount(NATIVE_DISC_IMAGE_BASE, base))
	{
		fprintf(output, NATIVE_LOG_PREFIX "Cannot mount NTSC-U image: %s\n", base->path);
		return false;
	}
	RomLibrary_SyncOptional(output);
	return true;
}
