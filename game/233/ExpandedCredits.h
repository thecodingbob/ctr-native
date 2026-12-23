#pragma once

#include "CreditsScroll.h"

void CS_ExpandedCredits_RestoreResources(void);

enum
{
	CREDIT_LOGO_MS = 4000,
	CREDIT_LOGO_WIDTH = 220,
	CREDIT_LOGO_HEIGHT = 130,
	CREDIT_HANDOFF_MS = 3000,
	CREDIT_FADE_MS = 500,
	CREDIT_SCREEN_HEIGHT = 216,
	CREDIT_CENTER_X = 256,
};

struct ExpandedCreditsScroll
{
	int first;
	int16_t top;
	int handoffStart;
};
