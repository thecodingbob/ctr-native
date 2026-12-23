#ifndef CTR_NATIVE_EXTERNAL_FILE_H
#define CTR_NATIVE_EXTERNAL_FILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

struct NativeExternalFile;
enum NativePathKind
{
	NATIVE_PATH_ERROR,
	NATIVE_PATH_MISSING,
	NATIVE_PATH_LINK,
	NATIVE_PATH_REGULAR,
	NATIVE_PATH_OTHER
};

// Inspect the entry itself so moving a relative link cannot silently change its target.
enum NativePathKind NativeExternalFile_Inspect(const char *path);
struct NativeExternalFile *NativeExternalFile_Open(const char *path);
size_t NativeExternalFile_Size(const struct NativeExternalFile *file);
size_t NativeExternalFile_SectorBytes(const struct NativeExternalFile *file);
int NativeExternalFile_Read(struct NativeExternalFile *file, void *destination, size_t capacity);
void NativeExternalFile_Close(struct NativeExternalFile *file);

// Creates a binary stream only if the path is absent; the caller closes it.
FILE *NativeExternalFile_CreateExclusive(const char *path);

// The writer borrows the temporary stream. Only a complete, closed file replaces the destination.
typedef bool (*NativeExternalFileWriter)(FILE *file, const void *context);
// Returns an owned temporary path, or NULL. Finish with PublishNew, Replace or Discard.
char *NativeExternalFile_Stage(const char *path, NativeExternalFileWriter write, const void *context);
void NativeExternalFile_Discard(char *temporary);
// Move an existing file without replacing a destination or discarding the source on failure.
bool NativeExternalFile_MoveNew(const char *source, const char *path);
// Consumes the temporary even on failure. Never replaces an existing destination.
bool NativeExternalFile_PublishNew(char *temporary, const char *path);
// Consumes the temporary even if the rename fails.
bool NativeExternalFile_Replace(char *temporary, const char *path);
bool NativeExternalFile_SaveAtomic(const char *path, NativeExternalFileWriter write, const void *context);

// Normalizes separators and trailing slashes before comparing; rejects "." and "..".
int NativeExternalFile_IsImmediateChild(const char *root, const char *path);
// Removes a file or a directory and its contents. A missing path succeeds.
int NativeExternalFile_RemoveTree(const char *path);
// The path of name in a directory, or of name-2, name-3... when taken. False when it does not fit.
int NativeExternalFile_FreePath(char *out, size_t size, const char *directory, const char *name);

#endif
