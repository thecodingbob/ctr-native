#pragma once

#include <stdbool.h>
#include <stdio.h>

bool NativeMigrator_Run(const char *base, const char *assets);
bool NativeMigrator_WriteVersion(FILE *file);
bool NativeMigrator_EnsureVersion(void);
bool NativeMigrator_IsFuture(void);
