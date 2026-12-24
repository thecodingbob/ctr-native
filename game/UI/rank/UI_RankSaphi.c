#include <platform/custom-characters/native_character_library.h>

// Project Saphi's Rank List reads across each row, with the right column slightly lower.
internal void UI_Rank_Saphi(struct RankList *list, int count)
{
	enum { GAP_DIVISOR = 5, CLOCK_BOTTOM = 44, POSITION_TOP = 171, LIFT = 3, ROW_GAP = 1 };
	const int columns = count <= UI_RANK_VISIBLE_ARCADE_COUNT ? 1 : 2;
	const int fittedScale = FP(1.05) * UI_RANK_DRIVER_COUNT / count;
	list->scale = fittedScale > UI_RANK_ICON_SCALE ? UI_RANK_ICON_SCALE : fittedScale;
	const int height = FP_Mult(NATIVE_CHARACTER_ICON_HEIGHT - 1, list->scale);
	const int step = height + ROW_GAP;

	// Anchor the number inside the padded icon, after the renderer compresses both edges.
	const int width = FP_Mult(NATIVE_CHARACTER_ICON_WIDTH - 1, list->scale);
	const int inset = Widescreen_CenteredEdgeShift(width);
	const int visibleWidth = width - 2 * inset;
	list->numberOffset.x = inset + visibleWidth * 3 / 4;
	list->numberOffset.y = -FP_Mult(2, list->scale);
	// Leave a fifth of a portrait clear after the widest label in the left column.
	const int digits = count >= 11 ? 2 : 1;
	const int labelWidth = Widescreen_ScaleWidth(FP_Mult(digits * data.font_charPixWidth[FONT_SMALL], list->scale));
	const int gap = (visibleWidth + GAP_DIVISOR - 1) / GAP_DIVISOR;
	const int columnStep = list->numberOffset.x + labelWidth + gap - inset;
	const int last = count - 1;
	const int stagger = step / 3;
	const int lastY = last / columns * step + last % columns * stagger;
	const int bottom = lastY + height;
	const int firstY = (CLOCK_BOTTOM + POSITION_TOP - bottom - list->numberOffset.y) / 2 - LIFT;
	for (int rank = 0; rank < count; rank++)
	{
		const int column = rank % columns;
		const int x = UI_RANK_ICON_X + column * columnStep;
		list->slots[rank] = (SVec2){.x = x, .y = firstY + rank / columns * step + column * stagger};
	}
}
