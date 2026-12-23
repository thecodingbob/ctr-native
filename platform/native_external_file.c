#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <platform/native_external_file.h>
#include <SDL3/SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <platform/native_win32.h>
#include <io.h>
#include <wchar.h>
#include <sys/stat.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

enum { NATIVE_EXTERNAL_FILE_SECTOR_SIZE = 2048 };

struct NativeExternalFile
{
	FILE *stream;
	size_t size;
	size_t sectorBytes;
};

struct NativeExternalFile *NativeExternalFile_Open(const char *path)
{
	if (path == NULL)
	{
		return NULL;
	}
	FILE *stream = fopen(path, "rb");
	if (stream == NULL)
	{
		return NULL;
	}
	if (fseek(stream, 0, SEEK_END) != 0)
	{
		fclose(stream);
		return NULL;
	}
	long length = ftell(stream);
	if (length <= 0 || length > INT_MAX - (NATIVE_EXTERNAL_FILE_SECTOR_SIZE - 1) || fseek(stream, 0, SEEK_SET) != 0)
	{
		fclose(stream);
		return NULL;
	}
	struct NativeExternalFile *file = malloc(sizeof(*file));
	if (file == NULL)
	{
		fclose(stream);
		return NULL;
	}
	file->stream = stream;
	file->size = (size_t)length;
	file->sectorBytes = (file->size + NATIVE_EXTERNAL_FILE_SECTOR_SIZE - 1) / NATIVE_EXTERNAL_FILE_SECTOR_SIZE * NATIVE_EXTERNAL_FILE_SECTOR_SIZE;
	return file;
}

size_t NativeExternalFile_Size(const struct NativeExternalFile *file)
{
	return file != NULL ? file->size : 0;
}

size_t NativeExternalFile_SectorBytes(const struct NativeExternalFile *file)
{
	return file != NULL ? file->sectorBytes : 0;
}

int NativeExternalFile_Read(struct NativeExternalFile *file, void *destination, size_t capacity)
{
	if (file == NULL || destination == NULL || capacity < file->sectorBytes || fseek(file->stream, 0, SEEK_SET) != 0)
	{
		return 0;
	}
	if (fread(destination, 1, file->size, file->stream) != file->size || fgetc(file->stream) != EOF || ferror(file->stream))
	{
		return 0;
	}
	memset((unsigned char *)destination + file->size, 0, file->sectorBytes - file->size);
	return 1;
}

void NativeExternalFile_Close(struct NativeExternalFile *file)
{
	if (file != NULL)
	{
		fclose(file->stream);
		free(file);
	}
}

#if defined(_WIN32)
static wchar_t *NativeExternalFile_WidePath(const char *path)
{
	return (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", path, strlen(path) + 1);
}
#endif

enum NativePathKind NativeExternalFile_Inspect(const char *path)
{
#if defined(_WIN32)
	wchar_t *wide = NativeExternalFile_WidePath(path);
	if (!wide) { return NATIVE_PATH_ERROR; }
	DWORD attributes = GetFileAttributesW(wide);
	DWORD error = GetLastError();
	SDL_free(wide);
	if (attributes == INVALID_FILE_ATTRIBUTES)
	{
		return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? NATIVE_PATH_MISSING : NATIVE_PATH_ERROR;
	}
	if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) { return NATIVE_PATH_LINK; }
	return attributes & FILE_ATTRIBUTE_DIRECTORY ? NATIVE_PATH_OTHER : NATIVE_PATH_REGULAR;
#else
	struct stat info;
	if (lstat(path, &info) != 0) { return errno == ENOENT ? NATIVE_PATH_MISSING : NATIVE_PATH_ERROR; }
	if (S_ISLNK(info.st_mode)) { return NATIVE_PATH_LINK; }
	return S_ISREG(info.st_mode) ? NATIVE_PATH_REGULAR : NATIVE_PATH_OTHER;
#endif
}

FILE *NativeExternalFile_CreateExclusive(const char *path)
{
	// Windows' C runtime does not implement fopen's C11 "x" mode.
#if defined(_WIN32)
	wchar_t *wide = NativeExternalFile_WidePath(path);
	if (!wide) { return NULL; }
	int descriptor = _wopen(wide, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
	SDL_free(wide);
	FILE *file = descriptor < 0 ? NULL : _fdopen(descriptor, "wb");
#else
	int descriptor = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
	FILE *file = descriptor < 0 ? NULL : fdopen(descriptor, "wb");
#endif
	if (descriptor >= 0 && file == NULL)
	{
		int error = errno;
#if defined(_WIN32)
		_close(descriptor);
#else
		close(descriptor);
#endif
		SDL_RemovePath(path);
		errno = error;
	}
	return file;
}

char *NativeExternalFile_Stage(const char *path, NativeExternalFileWriter write, const void *context)
{
	enum { TEMPORARY_SUFFIX_BYTES = 64, TEMPORARY_ATTEMPTS = 16 };
	if (path == NULL || path[0] == '\0' || write == NULL || strlen(path) > SIZE_MAX - TEMPORARY_SUFFIX_BYTES)
	{
		return NULL;
	}
	size_t capacity = strlen(path) + TEMPORARY_SUFFIX_BYTES;
	char *temporary = malloc(capacity);
	if (temporary == NULL)
	{
		return NULL;
	}
	FILE *file = NULL;
	unsigned long long stamp = (unsigned long long)SDL_GetTicksNS();
	for (int attempt = 0; attempt < TEMPORARY_ATTEMPTS; attempt++)
	{
		int length = snprintf(temporary, capacity, "%s.%llu.%d.tmp", path, stamp, attempt);
		if (length < 0 || (size_t)length >= capacity)
		{
			break;
		}
		file = NativeExternalFile_CreateExclusive(temporary);
		if (file != NULL || errno != EEXIST)
		{
			break;
		}
	}
	if (file == NULL)
	{
		free(temporary);
		return NULL;
	}

	bool ok = write(file, context);
	if (ferror(file))
	{
		ok = false;
	}
	if (fflush(file) != 0)
	{
		ok = false;
	}
	if (fclose(file) != 0)
	{
		ok = false;
	}
	if (!ok)
	{
		NativeExternalFile_Discard(temporary);
		return NULL;
	}
	return temporary;
}

void NativeExternalFile_Discard(char *temporary)
{
	if (!temporary) { return; }
	SDL_RemovePath(temporary);
	free(temporary);
}

bool NativeExternalFile_MoveNew(const char *source, const char *path)
{
#if defined(_WIN32)
	// Unlike POSIX rename, the Windows CRT refuses an existing destination.
	wchar_t *from = NativeExternalFile_WidePath(source);
	wchar_t *to = NativeExternalFile_WidePath(path);
	bool ok = from && to && _wrename(from, to) == 0;
	SDL_free(from);
	SDL_free(to);
	return ok;
#else
#if defined(__linux__) && defined(RENAME_NOREPLACE)
	// Removable drives may support exclusive rename but not hard links.
	if (renameat2(AT_FDCWD, source, AT_FDCWD, path, RENAME_NOREPLACE) == 0)
	{
		return true;
	}
#endif
	return link(source, path) == 0 && unlink(source) == 0;
#endif
}

bool NativeExternalFile_PublishNew(char *temporary, const char *path)
{
	if (!temporary) { return false; }
	bool ok = NativeExternalFile_MoveNew(temporary, path);
	if (ok) { free(temporary); }
	else { NativeExternalFile_Discard(temporary); }
	return ok;
}

bool NativeExternalFile_Replace(char *temporary, const char *path)
{
	if (!temporary) { return false; }
	if (!SDL_RenamePath(temporary, path))
	{
		NativeExternalFile_Discard(temporary);
		return false;
	}
	free(temporary);
	return true;
}

bool NativeExternalFile_SaveAtomic(const char *path, NativeExternalFileWriter write, const void *context)
{
	return NativeExternalFile_Replace(NativeExternalFile_Stage(path, write, context), path);
}

enum { NATIVE_EXTERNAL_FILE_PATH_BYTES = 1024 };

static int NativeExternalFile_Normalize(const char *path, char *out, size_t capacity)
{
	size_t written = 0;
	for (size_t i = 0; path[i] != '\0'; i++)
	{
		char c = path[i] == '\\' ? '/' : path[i];
		if (c == '/' && written > 0 && out[written - 1] == '/') { continue; }
		if (written + 1 >= capacity) { return 0; }
		out[written++] = c;
	}
	while (written > 1 && out[written - 1] == '/') { written--; }
	out[written] = '\0';
	return written > 0;
}

int NativeExternalFile_IsImmediateChild(const char *root, const char *path)
{
	char normalizedRoot[NATIVE_EXTERNAL_FILE_PATH_BYTES], normalizedPath[NATIVE_EXTERNAL_FILE_PATH_BYTES];
	if (root == NULL || path == NULL || !NativeExternalFile_Normalize(root, normalizedRoot, sizeof(normalizedRoot)) ||
	    !NativeExternalFile_Normalize(path, normalizedPath, sizeof(normalizedPath)))
	{
		return 0;
	}
	size_t rootLength = strlen(normalizedRoot);
	if (strncmp(normalizedPath, normalizedRoot, rootLength) != 0 || normalizedPath[rootLength] != '/')
	{
		return 0;
	}
	const char *name = normalizedPath + rootLength + 1;
	return name[0] != '\0' && strchr(name, '/') == NULL && strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}

static SDL_EnumerationResult SDLCALL NativeExternalFile_RemoveEntry(void *userdata, const char *directory, const char *name)
{
	(void)userdata;
	char path[NATIVE_EXTERNAL_FILE_PATH_BYTES];
	int length = SDL_snprintf(path, sizeof(path), "%s/%s", directory, name);
	return length >= 0 && (size_t)length < sizeof(path) && NativeExternalFile_RemoveTree(path) ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
}

int NativeExternalFile_RemoveTree(const char *path)
{
	SDL_PathInfo info;
	if (path == NULL || !SDL_GetPathInfo(path, &info))
	{
		return path != NULL;
	}
	if (info.type == SDL_PATHTYPE_DIRECTORY && !SDL_EnumerateDirectory(path, NativeExternalFile_RemoveEntry, NULL))
	{
		return 0;
	}
	return SDL_RemovePath(path);
}

int NativeExternalFile_FreePath(char *out, size_t size, const char *directory, const char *name)
{
	SDL_PathInfo existing;
	int length = SDL_snprintf(out, size, "%s/%s", directory, name);
	for (int copy = 2; length >= 0 && (size_t)length < size; copy++)
	{
		if (!SDL_GetPathInfo(out, &existing)) { return 1; }
		length = SDL_snprintf(out, size, "%s/%s-%d", directory, name, copy);
	}
	return 0;
}
