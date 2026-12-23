#pragma once

#include <stdbool.h>
#include <stdint.h>

struct NativeCreditLine
{
	const char *text;
	bool heading;
};

struct NativeCredits
{
	struct NativeCreditLine *lines;
	int count;
	uint32_t logo;
};

// The lines and logo remain valid until the credits thread releases them.
const struct NativeCredits *NativeCredits_Load(void);
void NativeCredits_Release(void);
