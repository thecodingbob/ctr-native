#include "migration.h"
#include <platform/native_ini.h>
#include <SDL3/SDL.h>
#include <string.h>

struct FieldState
{
	char *value;
	bool destinationPresent;
};

static const struct Rename *Field(const struct Migration *step, size_t i)
{
	if (i < step->renameCount) { return &step->renames[i]; }
	return &step->remaps[i - step->renameCount].field;
}

// Read both names before deciding precedence. The last legacy assignment wins.
static bool ReadFields(FILE *file, const struct Migration *step, struct FieldState *fields)
{
	enum { LINE_BYTES = 2048 };
	char buffer[LINE_BYTES], section[LINE_BYTES] = "";
	struct NativeIniLine line;
	enum NativeIniReadResult result;
	while ((result = NativeIni_Read(file, buffer, sizeof(buffer), true, &line)) == NATIVE_INI_READ_RECORD)
	{
		if (line.type == NATIVE_INI_SECTION && line.section)
		{
			SDL_strlcpy(section, line.section, sizeof(section));
		}
		if (line.type != NATIVE_INI_VALUE) { continue; }
		for (size_t i = 0; i < step->renameCount + step->remapCount; i++)
		{
			const struct Rename *r = Field(step, i);
			if (!strcmp(section, r->section) && !strcmp(line.key, r->key))
			{
				SDL_free(fields[i].value);
				fields[i].value = SDL_strdup(line.value);
				if (!fields[i].value) { return false; }
			}
			else if (!strcmp(section, r->newSection) && !strcmp(line.key, r->newKey))
			{
				fields[i].destinationPresent = true;
			}
		}
	}
	return result == NATIVE_INI_READ_END;
}

static const char *RemapValue(const struct Remap *rule, const char *value)
{
	for (size_t i = 0; i < rule->count; i++)
	{
		if (!strcmp(value, rule->values[i].from)) { return rule->values[i].to; }
	}
	fprintf(stderr, "[Migration] Unknown value for [%s] %s, using profile default\n",
	        rule->field.section, rule->field.key);
	return NULL;
}

static bool WriteFields(const char *path, const struct Migration *step, const struct FieldState *fields)
{
	size_t total = step->renameCount + step->remapCount;
	struct NativeIniUpdate *updates = SDL_calloc(2 * total + 1, sizeof(*updates));
	if (!updates) { return false; }
	size_t count = 0;
	for (size_t i = 0; i < total; i++)
	{
		if (!fields[i].value) { continue; }
		const struct Rename *r = Field(step, i);
		if (strcmp(r->section, r->newSection) || strcmp(r->key, r->newKey))
		{
			updates[count++] = (struct NativeIniUpdate){r->section, r->key, NULL};
		}
		if (fields[i].destinationPresent) { continue; }
		const char *value = fields[i].value;
		if (i >= step->renameCount)
		{
			value = RemapValue(&step->remaps[i - step->renameCount], value);
		}
		updates[count++] = (struct NativeIniUpdate){r->newSection, r->newKey, value};
	}
	updates[count++] = (struct NativeIniUpdate){"Meta", "version", step->release};
	bool ok = NativeIni_Update(path, updates, count);
	SDL_free(updates);
	return ok;
}

bool Migration_Apply(const struct Migration *step, const char *path, const char *assets)
{
	size_t total = step->renameCount + step->remapCount;
	struct FieldState *fields = NULL;
	if (path && total)
	{
		fields = SDL_calloc(total, sizeof(*fields));
		if (!fields) { return false; }
	}
	bool ok = true;
	if (fields)
	{
		FILE *file = fopen(path, "rb");
		ok = file && ReadFields(file, step, fields);
		if (file && fclose(file) != 0) { ok = false; }
	}
	if (ok && step->moveFiles) { ok = step->moveFiles(assets); }
	if (ok && path) { ok = WriteFields(path, step, fields); }
	if (fields)
	{
		for (size_t i = 0; i < total; i++) { SDL_free(fields[i].value); }
		SDL_free(fields);
	}
	return ok;
}
