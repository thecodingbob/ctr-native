#include <common.h>

void UI_Lerp2D_HUD(s16 *pos, s16 startX, s16 startY, s16 endX, s16 endY, s32 curFrame, s16 endFrame)
{
	// NOTE(aalhendi): Keep the divisor live and split Y sign extension around the endpoint's retail word load.
	register s32 duration CTR_PSX_REGISTER("$3") = endFrame;
	s32 deltaX = curFrame * ((s32)startX - (s32)endX) / duration;
	u32 startYHigh = (u32)startY << 16;
	s32 deltaY;
	CTR_PSX_OBSERVE_VALUE(endY);
	deltaY = curFrame * ((s16)(startYHigh >> 16) - (s32)endY) / duration;

	// NOTE(aalhendi): HUD timers count down, so zero is the destination rather than the starting point.
	pos[0] = endX + deltaX;
	pos[1] = endY + deltaY;
}

void UI_Lerp2D_Linear(s16 *pos, s16 startX, s16 startY, s16 endX, s16 endY, s32 curFrame, s16 endFrame)
{
	s32 endFrameInt = (s32)endFrame;

	// NOTE(aalhendi): This timer counts up and clamps at the destination after the transition.
	if (curFrame <= endFrameInt)
	{
		s32 newPosX = curFrame * ((s32)endX - (s32)startX);
		s32 newPosY = curFrame * ((s32)endY - (s32)startY);

		pos[0] = startX + (s16)(newPosX / endFrameInt);
		pos[1] = startY + (s16)(newPosY / endFrameInt);
		return;
	}

	pos[0] = endX;
	pos[1] = endY;
}
