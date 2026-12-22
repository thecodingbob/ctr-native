#include <platform/native_folder_dialog.h>
#include <platform/native_rom_library.h>
#include <platform/native_log.h>
#include <SDL3/SDL.h>
#include <stdio.h>

static struct NativeRomCatalog s_romCatalog;
static u32 s_mountedBaseCrc;

const struct NativeRomFile *NativeRomLibrary_Get(enum NativeDiscImageId id)
{
	return &s_romCatalog.files[id];
}

bool NativeRomLibrary_RestartRequired(void)
{
	const struct NativeRomFile *base = NativeRomLibrary_Get(NATIVE_DISC_IMAGE_BASE);
	const char *active = NativeDiscImage_Path(NATIVE_DISC_IMAGE_BASE);
	return active && (base->crc32 != s_mountedBaseCrc || strcmp(active, base->path) != 0);
}

static bool RomLibrary_MountPal(void)
{
	const struct NativeRomFile *pal = NativeRomLibrary_Get(NATIVE_DISC_IMAGE_EUROPE);
	return pal->status == NATIVE_ROM_MISSING || NativeDiscImage_Mount(NATIVE_DISC_IMAGE_EUROPE, pal->path);
}

enum NativeRomImportResult NativeRomLibrary_Poll(void)
{
	const struct NativeRomFile *pal = NativeRomLibrary_Get(NATIVE_DISC_IMAGE_EUROPE);
	u32 previousCrc = pal->crc32;
	enum NativeRomImportResult result = NativeRomImport_Poll(&s_romCatalog);
	if (result == ROM_IMPORT_ADDED || result == ROM_IMPORT_ALREADY_PRESENT)
	{
		const char *active = NativeDiscImage_Path(NATIVE_DISC_IMAGE_EUROPE);
		if ((!active || previousCrc != pal->crc32 || strcmp(active, pal->path) != 0) && !RomLibrary_MountPal())
		{
			return ROM_IMPORT_MOUNT_FAILED;
		}
	}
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
		if (NativeDiscImage_Path(id)) { NativeDiscImage_Mount(id, NULL); }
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

	if (!NativeDiscImage_Mount(NATIVE_DISC_IMAGE_BASE, base->path))
	{
		fprintf(output, NATIVE_LOG_PREFIX "Cannot mount NTSC-U image: %s\n", base->path);
		return false;
	}
	const struct NativeRomFile *pal = &s_romCatalog.files[NATIVE_DISC_IMAGE_EUROPE];
	s_mountedBaseCrc = base->crc32;
	if (!RomLibrary_MountPal())
	{
		fprintf(output, NATIVE_LOG_PREFIX "Warning: cannot mount PAL-EU image: %s\n", pal->path);
	}
	return true;
}
