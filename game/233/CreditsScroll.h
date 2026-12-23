#pragma once

#include <stdbool.h>
#include <stdint.h>

enum
{
	CS_CREDITS_LINE_HEIGHT = 20,
	CS_CREDITS_FULL_INTENSITY = 256,
};

static inline int CS_Credits_FadeAmount(int position, int width, int end)
{
	if (position <= 0 || position >= end)
	{
		return 0;
	}
	int edge = position < end - position ? position : end - position;
	return edge < width ? edge * CS_CREDITS_FULL_INTENSITY / width : CS_CREDITS_FULL_INTENSITY;
}

// Move one logical pixel per game tick. Retire a row only after it has
// cleared the top edge, keeping the next row at the same screen position.
static inline bool CreditsScroll_Advance(int16_t *top)
{
	(*top)--;
	if (*top < -CS_CREDITS_LINE_HEIGHT)
	{
		*top += CS_CREDITS_LINE_HEIGHT;
		return true;
	}
	return false;
}
