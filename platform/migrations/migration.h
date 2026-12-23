#pragma once

#include <stdbool.h>
#include <stddef.h>

struct Rename
{
	const char *section, *key, *newSection, *newKey;
};

struct ValueMapping
{
	const char *from, *to;
};

struct Remap
{
	struct Rename field;
	const struct ValueMapping *values;
	size_t count;
};

struct Migration
{
	const char *release;
	const struct Rename *renames;
	size_t renameCount;
	const struct Remap *remaps;
	size_t remapCount;
	bool (*moveFiles)(const char *assets);
};

extern const struct Migration Migration400;

bool Migration_Apply(const struct Migration *step, const char *path, const char *assets);
bool Migration_RunSteps(const char *base, const char *assets, const char *release,
                        const struct Migration *const *steps, size_t count);
