#include <platform/migrations/native_migrator.h>
#include <platform/native_external_file.h>
#include <platform/native_ini.h>
#include <SDL3/SDL.h>
#include <platform/native_path.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "migration.h"

#define CURRENT_RELEASE "4.0.0"

static const struct Migration *const migrations[] = {
	&Migration400,
};

static bool future;
static char pendingConfig[1024];

bool NativeMigrator_IsFuture(void)
{
	return future;
}

static bool WriteMetadata(FILE *file, const void *release)
{
	return NativeIni_WriteSection(file, "Meta") && NativeIni_WriteValue(file, "version", release);
}

bool NativeMigrator_WriteVersion(FILE *file)
{
	return WriteMetadata(file, CURRENT_RELEASE);
}

static bool CreateConfig(const char *path, const char *release)
{
	return NativeExternalFile_PublishNew(NativeExternalFile_Stage(path, WriteMetadata, release), path);
}

// A secondary INI may be the first file saved on a fresh install.
bool NativeMigrator_EnsureVersion(void)
{
	if (!pendingConfig[0]) { return true; }
	SDL_PathInfo info;
	if (!SDL_GetPathInfo(pendingConfig, &info) && !CreateConfig(pendingConfig, CURRENT_RELEASE))
	{
		return false;
	}
	pendingConfig[0] = '\0';
	return true;
}

struct Version { unsigned long part[3]; };

static bool ParseVersion(const char *text, struct Version *version)
{
	for (size_t i = 0; i < SDL_arraysize(version->part); i++)
	{
		if (i == 2 && !*text) { version->part[i] = 0; return true; }
		if (i && *text++ != '.') { return false; }
		if (*text < '0' || *text > '9') { return false; }
		char *end;
		errno = 0;
		version->part[i] = strtoul(text, &end, 10);
		if (errno) { return false; }
		text = end;
	}
	return !*text;
}

static bool Earlier(struct Version a, struct Version b)
{
	for (size_t i = 0; i < SDL_arraysize(a.part); i++)
	{
		if (a.part[i] != b.part[i]) { return a.part[i] < b.part[i]; }
	}
	return false;
}

static bool ReadVersion(FILE *file, struct Version *version, struct Version latest)
{
	char buffer[2048];
	struct NativeIniLine line;
	enum NativeIniReadResult result;
	bool meta = false, found = false;
	while ((result = NativeIni_Read(file, buffer, sizeof(buffer), true, &line)) == NATIVE_INI_READ_RECORD)
	{
		if (line.type == NATIVE_INI_SECTION)
		{
			meta = line.section && !strcmp(line.section, "Meta");
		}
		else if (meta && line.type == NATIVE_INI_VALUE && !strcmp(line.key, "version"))
		{
			if (found || !ParseVersion(line.value, version)) { return false; }
			// Only a pending migration needs to rule out duplicate markers before writing.
			if (!Earlier(*version, latest)) { return true; }
			found = true;
		}
	}
	return result == NATIVE_INI_READ_END;
}

static bool CopyConfig(FILE *output, const void *context)
{
	FILE *source = fopen(context, "rb");
	if (!source) { return false; }
	char buffer[4096];
	size_t count;
	while ((count = fread(buffer, 1, sizeof(buffer), source)) != 0)
	{
		if (fwrite(buffer, 1, count, output) != count) { fclose(source); return false; }
	}
	bool ok = !ferror(source);
	return fclose(source) == 0 && ok;
}

static bool BackupConfig(const char *base, const char *config)
{
	char backup[sizeof(pendingConfig)];
	return NativeExternalFile_FreePath(backup, sizeof(backup), base, "config.ini.bak") &&
	       NativeExternalFile_PublishNew(NativeExternalFile_Stage(backup, CopyConfig, config), backup);
}

static bool DetectInstall(const char *base, const char *path, struct Version latest, struct Version *saved, bool *exists)
{
	FILE *file = fopen(path, "rb");
	*exists = file != NULL;
	if (file)
	{
		bool valid = ReadVersion(file, saved, latest);
		return fclose(file) == 0 && valid;
	}
	if (errno != ENOENT) { return false; }
	const char *secondary[] = {"profile.ini", "controls.ini", "camera.ini"};
	for (size_t i = 0; i < SDL_arraysize(secondary); i++)
	{
		char other[sizeof(pendingConfig)];
		if (!NativePath_Join(other, sizeof(other), NativeStr8_FromCString(base), NativeStr8_FromCString(secondary[i]))) { return false; }
		FILE *ini = fopen(other, "rb");
		if (ini) { return fclose(ini) == 0; }
		if (errno != ENOENT) { return false; }
	}
	SDL_strlcpy(pendingConfig, path, sizeof(pendingConfig));
	return true;
}

bool Migration_RunSteps(const char *base, const char *assets, const char *release,
                        const struct Migration *const *steps, size_t count)
{
	future = false;
	pendingConfig[0] = '\0';
	struct Version saved = {0}, current, latest = {0};
	char path[sizeof(pendingConfig)];
	bool exists;
	if (!ParseVersion(release, &current)) { return false; }
	// Steps are ordered. Releases without a step share the previous migration threshold.
	while (count)
	{
		if (!ParseVersion(steps[count - 1]->release, &latest)) { return false; }
		if (!Earlier(current, latest)) { break; }
		count--;
	}
	if (!count) { latest = (struct Version){0}; }
	if (!NativePath_Join(path, sizeof(path), NativeStr8_FromCString(base), NATIVE_STR8_LIT("config.ini")) ||
	    !DetectInstall(base, path, latest, &saved, &exists)) { return false; }
	if (pendingConfig[0]) { return true; }

	future = Earlier(current, saved);
	if (!Earlier(saved, latest)) { return true; }
	for (size_t i = 0; i < count; i++)
	{
		struct Version target;
		const struct Migration *step = steps[i];
		if (!ParseVersion(step->release, &target)) { return false; }
		if (!Earlier(saved, target)) { continue; }
		if (exists && !BackupConfig(base, path)) { return false; }
		if (!Migration_Apply(step, exists ? path : NULL, assets)) { return false; }
		if (!exists && !CreateConfig(path, step->release)) { return false; }
		exists = true;
		saved = target;
	}
	return true;
}

bool NativeMigrator_Run(const char *base, const char *assets)
{
	if (Migration_RunSteps(base, assets, CURRENT_RELEASE, migrations, SDL_arraysize(migrations))) { return true; }
	fprintf(stderr, "[Migration] Cannot read version or migrate %s/config.ini and %s\n", base, assets);
	return false;
}
