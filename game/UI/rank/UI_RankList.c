#include <platform/custom-characters/native_character_library.h>
#include "../UI_Clock.h"
#include "../UI_Icon.h"

struct RankList
{
	SVec2 slots[RACE_FIELD_CONFIG_MAX_RACERS];
	bool visible[RACE_FIELD_CONFIG_MAX_RACERS];
	SVec2 numberOffset;
	int scale;
	int numberScale;
	int digitAdvance;
};

enum
{
	UI_RANK_ROW_GAP = 1,
	UI_RANK_STAGGER_DIVISOR = 3,
};

internal int UI_Rank_FitScale(int preferred, int top, int rows, bool stagger, int extra)
{
	// The last row has no trailing gap.
	const int available = UI_DRIVER_ICON_CLIP_MAX - top - extra + UI_RANK_ROW_GAP;
	// A staggered final portrait uses an additional third of a row.
	const int step = available * UI_RANK_STAGGER_DIVISOR / (rows * UI_RANK_STAGGER_DIVISOR + stagger);
	const int maxHeight = step - UI_RANK_ROW_GAP;
	const int height = NATIVE_CHARACTER_ICON_HEIGHT - 1;
	if (FP_Mult(height, preferred) <= maxHeight)
	{
		return preferred;
	}
	return (maxHeight * FP(1) + height - 1) / height;
}

internal int UI_Rank_FirstY(int clockBottom, int bottom, int top)
{
	return (clockBottom + UI_DRIVER_ICON_CLIP_MAX - bottom - top) / 2;
}

#include "UI_RankSaphi.c"
#include "UI_RankExpanded.c"

enum
{
	UI_RANK_FADE_LAP_DIVISOR = 5,
	UI_RANK_MIN_LIGHT = 56,
	UI_RANK_FULL_LIGHT = 128,
};

struct RankMotion
{
	SVec2 position;
	int remaining;
	bool visible;
};

internal int64_t UI_Rank_Progress(const struct Driver *driver, int length)
{
	int lap = driver->lapIndex;
	if (driver->actionsFlagSet & ACTION_BEHIND_START_LINE)
	{
		lap--;
	}
	return (int64_t)(lap + 1) * length - driver->distanceToFinish_curr;
}

internal u32 UI_Rank_Tint(const struct Driver *driver, const struct Driver *player, int length, u32 damage)
{
	if (driver == player || length <= 0 || damage != UI_RANK_DAMAGE_COLOR_NEUTRAL)
	{
		return damage;
	}

	// Compare race progress across the finish line. Fade to a readable floor over a fifth of a lap.
	int64_t gap = UI_Rank_Progress(driver, length) - UI_Rank_Progress(player, length);
	if (gap < 0)
	{
		gap = -gap;
	}
	const int range = UI_RANK_FULL_LIGHT - UI_RANK_MIN_LIGHT;
	int light = gap * UI_RANK_FADE_LAP_DIVISOR >= length ? UI_RANK_MIN_LIGHT :
	            UI_RANK_FULL_LIGHT - (int)(gap * UI_RANK_FADE_LAP_DIVISOR * range / length);
	return light * 0x010101;
}

internal SVec2 UI_Rank_Move(struct RankMotion *motion, SVec2 target, bool reset)
{
	if (reset || !motion->visible || (motion->position.x == target.x && motion->position.y == target.y))
	{
		motion->position = target;
		motion->remaining = 0;
		motion->visible = true;
	}
	else
	{
		if (motion->remaining == 0)
		{
			motion->remaining = UI_RANK_TRANSITION_FRAMES;
		}
		motion->position.x += (target.x - motion->position.x) / motion->remaining;
		motion->position.y += (target.y - motion->position.y) / motion->remaining;
		motion->remaining--;
	}
	return motion->position;
}

internal void UI_Rank_DrawList(struct GameTracker *gt, int style, bool reset)
{
	static struct RankMotion rankMotion[RACE_FIELD_CONFIG_MAX_RACERS];
	struct Driver *player = gt->drivers[0];
	int count = 0;
	for (int i = 0; i < RACE_FIELD_CONFIG_MAX_RACERS; i++)
	{
		count += gt->drivers[i] != NULL;
	}
	if (!player || count < 2)
	{
		return;
	}

	struct RankList list = {0};
	const bool expanded = style == RANK_LIST_EXPANDED;
	if (expanded)
	{
		static int previousStart;
		const int start = UI_Rank_WindowStart(count, player->driverRank);
		// Move the entire window together so a new row never covers a departing portrait.
		reset = reset || start != previousStart;
		previousStart = start;
		UI_Rank_Expanded(&list, count, start);
	}
	else
	{
		UI_Rank_Saphi(&list, count);
	}
	const int length = gt->level1 && gt->level1->ptr_restart_points ?
	                   gt->level1->ptr_restart_points[0].distToFinish * UI_RANK_TRACK_DISTANCE_SCALE : 0;
	for (int id = 0; id < RACE_FIELD_CONFIG_MAX_RACERS; id++)
	{
		struct Driver *driver = gt->drivers[id];
		struct RankMotion *motion = &rankMotion[id];
		if (!driver)
		{
			motion->visible = false;
			continue;
		}
		const u32 damage = UI_Rank_GetDamageColor(id);
		const int rank = driver->driverRank;
		if ((unsigned)rank >= (unsigned)count || !list.visible[rank])
		{
			motion->visible = false;
			continue;
		}

		SVec2 pos = UI_Rank_Move(motion, list.slots[rank], reset);
		const bool own = driver == player;
		char label[] = {'0' + (rank + 1) / 10, '0' + (rank + 1) % 10, '\0'};
		int color = !expanded && own ? ORANGE : PERIWINKLE;
		if (driver->actionsFlagSet & ACTION_RACE_FINISHED)
		{
			color = RED;
		}
		uint64_t parent = screenElements.scope;
		screenElements.scope = ScreenKey(parent, id);
		int x = pos.x + list.numberOffset.x;
		const int y = pos.y + list.numberOffset.y;
		char *number = label + (label[0] == '0');
		if (list.digitAdvance && number[1])
		{
			char tens[] = {number[0], '\0'};
			// Give the two identical glyphs in 11 distinct interpolation keys.
			const uint64_t driverScope = screenElements.scope;
			screenElements.scope = ScreenKey(driverScope, 10);
			DecalFont_DrawLineScaledOT(tens, x, y, FONT_SMALL, color, list.numberScale, gt->pushBuffer_UI.ptrOT);
			screenElements.scope = driverScope;
			x += list.digitAdvance;
			number++;
		}
		DecalFont_DrawLineScaledOT(number, x, y, FONT_SMALL, color, list.numberScale, gt->pushBuffer_UI.ptrOT);
		if (expanded && own)
		{
			UI_Rank_DrawPointer(gt, pos, list.scale);
		}
		UI_DrawDriverIcon(LOAD_GetCharacterIcon(Character_FromDriver(id)), pos.x, pos.y,
		                  &gt->backBuffer->primMem, gt->pushBuffer_UI.ptrOT, 1, list.scale,
		                  UI_Rank_Tint(driver, player, length, damage));
		screenElements.scope = parent;
	}
}
