struct RankList
{
	SVec2 slots[RACE_FIELD_CONFIG_MAX_RACERS];
	SVec2 numberOffset;
	int scale;
};

#include "UI_RankSaphi.c"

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

internal void UI_Rank_DrawList(struct GameTracker *gt, bool reset)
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
	UI_Rank_Saphi(&list, count);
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
		if ((unsigned)rank >= (unsigned)count)
		{
			motion->visible = false;
			continue;
		}

		SVec2 pos = UI_Rank_Move(motion, list.slots[rank], reset);
		const bool own = driver == player;
		char label[] = {'0' + (rank + 1) / 10, '0' + (rank + 1) % 10, '\0'};
		const int color = own ? ORANGE_RED : PERIWINKLE;
		uint64_t parent = screenElements.scope;
		screenElements.scope = ScreenKey(parent, id);
		DecalFont_DrawLineScaledOT(label + (label[0] == '0'), pos.x + list.numberOffset.x, pos.y + list.numberOffset.y,
		                           FONT_SMALL, color, list.scale, gt->pushBuffer_UI.ptrOT);
		UI_DrawDriverIcon(LOAD_GetCharacterIcon(Character_FromDriver(id)), pos.x, pos.y,
		                  &gt->backBuffer->primMem, gt->pushBuffer_UI.ptrOT, 1, list.scale,
		                  UI_Rank_Tint(driver, player, length, damage));
		screenElements.scope = parent;
	}
}
