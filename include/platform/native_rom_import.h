#ifndef NATIVE_ROM_IMPORT_H
#define NATIVE_ROM_IMPORT_H

#include <platform/native_rom_catalog.h>

enum NativeRomImportScope
{
	ROM_IMPORT_ANY,
	ROM_IMPORT_BASE_ONLY,
};

enum NativeRomImportResult
{
	ROM_IMPORT_IDLE,
	ROM_IMPORT_WORKING,
	ROM_IMPORT_CONFIRM_MISMATCH,
	ROM_IMPORT_ADDED,
	ROM_IMPORT_ALREADY_PRESENT,
	ROM_IMPORT_UNKNOWN,
	ROM_IMPORT_WRONG_REGION,
	ROM_IMPORT_COLLISION,
	ROM_IMPORT_CANCELLED,
	ROM_IMPORT_IO_ERROR,
	ROM_IMPORT_MOUNT_FAILED,
	ROM_IMPORT_RESTART_REQUIRED,
};

// One import at a time. Poll on the main thread until a terminal result.
// Only successful completion replaces the caller's catalog snapshot.
bool NativeRomImport_Begin(const char *assetsDir, const char *source, enum NativeRomImportScope scope);
enum NativeRomImportResult NativeRomImport_Poll(struct NativeRomCatalog *catalog);
void NativeRomImport_Confirm(void);
void NativeRomImport_Cancel(void);
void NativeRomImport_Shutdown(void);

#endif
