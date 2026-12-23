#pragma once

enum
{
	CREDIT_LOGO_MS = 4000,
	CREDIT_LOGO_WIDTH = 220,
	CREDIT_LOGO_HEIGHT = 130,
	CREDIT_HANDOFF_MS = 3000,
	CREDIT_FADE_MS = 500,
	CREDIT_ROW_MS = 500,
	CREDIT_ROW_HEIGHT = 20,
	CREDIT_SCREEN_HEIGHT = 216,
	CREDIT_CENTER_X = 256,
	CREDIT_VISIBLE_ROWS = (CREDIT_SCREEN_HEIGHT + CREDIT_ROW_HEIGHT - 1) / CREDIT_ROW_HEIGHT + 1,
};

static inline int ExpandedCredits_ScrollMS(int rows)
{
	return rows * CREDIT_ROW_MS + CREDIT_SCREEN_HEIGHT * CREDIT_ROW_MS / CREDIT_ROW_HEIGHT;
}

static inline int ExpandedCredits_Fade(int elapsed, int duration)
{
	int edge = elapsed < duration - elapsed ? elapsed : duration - elapsed;
	return edge < CREDIT_FADE_MS ? edge * 256 / CREDIT_FADE_MS : 256;
}
