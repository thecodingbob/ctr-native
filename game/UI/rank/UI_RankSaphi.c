// Project Saphi's Rank List reads across each row, with the right column slightly lower.
internal void UI_Rank_Saphi(struct RankList *list, int count)
{
	enum { GAP_DIVISOR = 5, NUMBER_LIFT = 2 };
	const int columns = count <= UI_RANK_VISIBLE_ARCADE_COUNT ? 1 : 2;
	const int last = count - 1;
	const int clockBottom = UI_RaceClock_HudBottom();
	const int fittedScale = FP(1.05) * UI_RANK_DRIVER_COUNT / count;
	const int preferred = fittedScale > UI_RANK_ICON_SCALE ? UI_RANK_ICON_SCALE : fittedScale;
	list->scale = UI_Rank_FitScale(preferred, clockBottom, last / columns + 1, last % columns != 0, NUMBER_LIFT);
	list->numberScale = list->scale;
	const int height = FP_Mult(NATIVE_CHARACTER_ICON_HEIGHT - 1, list->scale);
	const int step = height + UI_RANK_ROW_GAP;

	// Anchor the number inside the padded icon, after the renderer compresses both edges.
	const int width = FP_Mult(NATIVE_CHARACTER_ICON_WIDTH - 1, list->scale);
	const int inset = Widescreen_CenteredEdgeShift(width);
	const int visibleWidth = width - 2 * inset;
	list->numberOffset.x = inset + visibleWidth * 3 / 4;
	list->numberOffset.y = -FP_Mult(NUMBER_LIFT, list->scale);
	// Leave a fifth of a portrait clear after the widest label in the left column.
	const int digits = count >= 11 ? 2 : 1;
	const int labelWidth = Widescreen_ScaleWidth(FP_Mult(digits * data.font_charPixWidth[FONT_SMALL], list->scale));
	const int gap = (visibleWidth + GAP_DIVISOR - 1) / GAP_DIVISOR;
	const int columnStep = list->numberOffset.x + labelWidth + gap - inset;
	const int stagger = step / UI_RANK_STAGGER_DIVISOR;
	const int lastY = last / columns * step + last % columns * stagger;
	const int bottom = lastY + height;
	const int firstY = UI_Rank_FirstY(clockBottom, bottom, list->numberOffset.y);
	for (int rank = 0; rank < count; rank++)
	{
		const int column = rank % columns;
		const int x = UI_RANK_ICON_X + column * columnStep;
		list->visible[rank] = true;
		list->slots[rank] = (SVec2){.x = x, .y = firstY + rank / columns * step + column * stagger};
	}
}
