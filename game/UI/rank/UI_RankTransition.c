#include <common.h>

enum
{
	UI_LERP2D_RANK_ICON_RADIUS = 0x14,
	UI_LERP2D_RANK_ICON_BASE_Y = 0x39,
	UI_LERP2D_RANK_ICON_SLOT_H = 0x1b,
	UI_LERP2D_ANGULAR_FRAME_SHIFT = 0xb,
	UI_LERP2D_FIXED_SHIFT = 0xc,
	UI_LERP2D_TRANSITION_FRAMES = 5,
};

void UI_Lerp2D_Angular(SVec2 *pos, s16 drawnPosition, s16 absolutePosition, s16 frameCounter)
{
	s32 drawnPositionInt = drawnPosition;
	s32 absolutePositionInt = absolutePosition;

	// NOTE(aalhendi): Keep each direction's sine sample and position update together for retail scheduling.
	if (absolutePositionInt < drawnPositionInt)
	{
		pos->x = UI_LERP2D_RANK_ICON_RADIUS +
		         (MATH_Sin((frameCounter * (1 << UI_LERP2D_ANGULAR_FRAME_SHIFT)) / UI_LERP2D_TRANSITION_FRAMES) * UI_LERP2D_RANK_ICON_RADIUS >>
		          UI_LERP2D_FIXED_SHIFT);
		pos->y = drawnPositionInt * UI_LERP2D_RANK_ICON_SLOT_H + UI_LERP2D_RANK_ICON_BASE_Y +
		         (frameCounter * (UI_LERP2D_RANK_ICON_SLOT_H * (absolutePositionInt - drawnPositionInt))) / UI_LERP2D_TRANSITION_FRAMES;
	}
	else
	{
		pos->x = UI_LERP2D_RANK_ICON_RADIUS -
		         (MATH_Sin((frameCounter * (1 << UI_LERP2D_ANGULAR_FRAME_SHIFT)) / UI_LERP2D_TRANSITION_FRAMES) * UI_LERP2D_RANK_ICON_RADIUS >>
		          UI_LERP2D_FIXED_SHIFT);
		pos->y = drawnPositionInt * UI_LERP2D_RANK_ICON_SLOT_H + UI_LERP2D_RANK_ICON_BASE_Y +
		         (frameCounter * (UI_LERP2D_RANK_ICON_SLOT_H * (absolutePositionInt - drawnPositionInt))) / UI_LERP2D_TRANSITION_FRAMES;
	}
}
