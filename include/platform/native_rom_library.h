#ifndef NATIVE_ROM_LIBRARY_H
#define NATIVE_ROM_LIBRARY_H

#include <platform/native_rom_import.h>

// Borrowed until the next successful import.
const struct NativeRomFile *NativeRomLibrary_Get(enum NativeDiscImageId id);
bool NativeRomLibrary_RestartRequired(void);
enum NativeRomImportResult NativeRomLibrary_Poll(void);

#endif
