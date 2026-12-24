enum
{
	UI_RANK_PODIUM = 3,
	UI_RANK_WINDOW = UI_RANK_DRIVER_COUNT - UI_RANK_PODIUM,
	UI_RANK_HUD_GROUP = 4,
	UI_RANK_ARROW = 0x38,
};

internal int UI_Rank_WindowStart(int count, int playerRank)
{
	int start = playerRank - UI_RANK_WINDOW / 2;
	if (start > count - UI_RANK_WINDOW)
	{
		start = count - UI_RANK_WINDOW;
	}
	return start < UI_RANK_PODIUM ? UI_RANK_PODIUM : start;
}

internal void UI_Rank_Expanded(struct RankList *list, int count, int start)
{
	enum { LIST_HEIGHT = 116, SKIP_GAP = 4, DIGIT_ADVANCE = 10 };
	const int clockBottom = UI_RaceClock_HudBottom();
	const int rows = count < UI_RANK_DRIVER_COUNT ? count : UI_RANK_DRIVER_COUNT;
	const int gap = start > UI_RANK_PODIUM ? SKIP_GAP : 0;
	const int fit = FP(1) * (LIST_HEIGHT - rows * UI_RANK_ROW_GAP) / (rows * (NATIVE_CHARACTER_ICON_HEIGHT - 1));
	const int preferred = fit < UI_RANK_ICON_SCALE ? fit : UI_RANK_ICON_SCALE;
	// Reserve the possible break after the podium even when the window starts at fourth.
	list->scale = UI_Rank_FitScale(preferred, clockBottom, rows, false, count > rows ? SKIP_GAP : 0);
	const int height = FP_Mult(NATIVE_CHARACTER_ICON_HEIGHT - 1, list->scale);
	const int width = FP_Mult(NATIVE_CHARACTER_ICON_WIDTH - 1, list->scale);
	const int step = height + UI_RANK_ROW_GAP;
	const int firstY = UI_Rank_FirstY(clockBottom, rows * step - UI_RANK_ROW_GAP + gap, 0);
	const int larger = list->scale * 9 / 8;
	list->numberScale = larger > FP(1) ? FP(1) : larger;
	// Round once after applying both the font scale and the display aspect.
	const int unit = FP(1) * 1000;
	list->digitAdvance = (DIGIT_ADVANCE * list->numberScale * Widescreen_GetFactor() + unit / 2) / unit;
	list->numberOffset.x = width - Widescreen_CenteredEdgeShift(width);
	list->numberOffset.y = (height - FP_Mult(data.font_charPixHeight[FONT_SMALL], list->numberScale)) / 2;
	for (int row = 0; row < rows; row++)
	{
		const bool podium = row < UI_RANK_PODIUM;
		const int rank = podium ? row : start + row - UI_RANK_PODIUM;
		list->visible[rank] = true;
		list->slots[rank] = (SVec2){.x = UI_RANK_ICON_X, .y = firstY + row * step + (podium ? 0 : gap)};
	}
}

internal void UI_Rank_DrawPointer(struct GameTracker *gt, SVec2 pos, int scale)
{
	struct IconGroup *group = gt->iconGroup[UI_RANK_HUD_GROUP];
	if (!group || group->numIcons <= UI_RANK_ARROW)
	{
		return;
	}
	struct Icon *arrow = (ICONGROUP_GETICONS(group))[UI_RANK_ARROW];
	const int width = FP_Mult(NATIVE_CHARACTER_ICON_WIDTH - 1, scale);
	const int x = pos.x + Widescreen_CenteredEdgeShift(width) - Widescreen_ScaleWidth(8);
	const int y = pos.y + FP_Mult(NATIVE_CHARACTER_ICON_HEIGHT - 1, scale) / 2;
	const u32 *colors = data.ptrColor[ORANGE];
	DecalHUD_Arrow2D(arrow, x, y, &gt->backBuffer->primMem, gt->pushBuffer_UI.ptrOT,
	                 ColorCode_Load(&colors[0]), ColorCode_Load(&colors[1]),
	                 ColorCode_Load(&colors[2]), ColorCode_Load(&colors[3]), 0, FP(0.5), 0);
}
