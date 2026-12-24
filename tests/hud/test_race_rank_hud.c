#include <shared/ctr_test.h>
#include <common.h>

struct sData sdata_static;
NativeConfig g_config;
struct Data data;
static struct GameTracker s_tracker;
static struct DB s_buffer;
static struct Driver s_drivers[RACE_FIELD_CONFIG_MAX_RACERS];
static bool s_visible[RACE_FIELD_CONFIG_MAX_RACERS];
static bool s_custom;
static int s_playerRank;
static int s_drawRank;
static SVec2 s_positions[RACE_FIELD_CONFIG_MAX_RACERS];
static SVec2 s_number;
static int s_numberScale;
static char s_rankText[3];
static int s_rankFlags;
static int s_labels;
static int s_portraits;
static int s_arrows;

#include <game/widescreen.c>
#include <game/UI/rank/UI_Rank.c>

static int s_clockBottom = 44;
int UI_RaceClock_HudBottom(void) { return s_clockBottom; }

static struct { struct IconGroup group; struct Icon *icons[UI_RANK_ARROW + 1]; } s_hud;
static struct Icon s_arrow;
static SVec2 s_arrowPosition;

void DecalHUD_Arrow2D(struct Icon *icon, s32 x, s32 y, struct PrimMem *prim, u32 *ot,
                      Color c0, Color c1, Color c2, Color c3, u8 transparency, s16 scale, u16 rotation)
{
	(void)prim; (void)ot; (void)transparency; (void)scale;
	CTR_TEST_CHECK(icon == &s_arrow && rotation == 0, "HUD arrow points right");
	const Color vertices[] = {c0, c1, c2, c3};
	for (unsigned i = 0; i < len(vertices); i++)
	{
		const Color expected = ColorCode_Load(&data.ptrColor[ORANGE][i]);
		CTR_TEST_CHECK(vertices[i].r == expected.r && vertices[i].g == expected.g && vertices[i].b == expected.b,
		               "Expanded arrow follows the menu gradient in font vertex order");
	}
	CTR_TEST_CHECK(x > 0 && y > 44 && y < 171 && s_portraits == 0, "arrow marks the human driver");
	s_arrowPosition = (SVec2){.x = x, .y = y};
	s_arrows++;
}

void DecalFont_DrawLine(char *text, s16 x, s16 y, s16 font, s16 flags)
{
	(void)font;
	if (s_custom)
	{
		int rank = atoi(text) - 1;
		CTR_TEST_CHECK((unsigned)rank < len(s_visible), "rank number fits the field");
		if ((unsigned)rank < len(s_visible))
		{
			CTR_TEST_CHECK(!s_visible[rank], "each position appears once");
			s_visible[rank] = true;
			const bool expanded = g_config.rankList == RANK_LIST_EXPANDED;
			int color = !expanded && rank == s_playerRank ? ORANGE : PERIWINKLE;
			if (s_tracker.driversInRaceOrder[rank]->actionsFlagSet & ACTION_RACE_FINISHED)
			{
				color = RED;
			}
			CTR_TEST_CHECK_EQ(flags, color, "rank labels use the layout color and left alignment");
		}
		s_labels++;
		return;
	}
	CTR_TEST_CHECK_EQ(text[0], '1' + s_labels, "rank labels are consecutive");
	CTR_TEST_CHECK(x == 0x34 && y == 0x38 + s_labels * 0x1b, "labels retain retail placement");
	s_labels++;
}

void DecalFont_DrawLineScaledOT(char *text, s16 x, s16 y, s16 font, s16 flags, s32 scale, u32 *ot)
{
	CTR_TEST_CHECK(s_custom && font == FONT_SMALL, "custom lists use the small rank font");
	CTR_TEST_CHECK(ot == s_tracker.pushBuffer_UI.ptrOT, "numbers stay on the HUD layer");
	if (!s_rankText[0])
	{
		s_number = (SVec2){.x = x, .y = y};
		s_numberScale = scale;
		s_rankFlags = flags;
		s_rankText[0] = text[0];
		s_rankText[1] = text[1];
	}
	else
	{
		CTR_TEST_CHECK(x > s_number.x && x - s_number.x < 13.0 * scale / FP(1) * Widescreen_GetFactor() / 1000,
		               "Expanded digits are closer than the normal small font advance");
		CTR_TEST_CHECK(y == s_number.y && scale == s_numberScale && flags == s_rankFlags, "both digits share a baseline and style");
		s_rankText[1] = text[0];
	}
}

struct CharacterReference Character_FromDriver(int driver)
{
	return (struct CharacterReference){.baseID = driver};
}

struct Icon *LOAD_GetCharacterIcon(struct CharacterReference character)
{
	if (s_custom)
	{
		DecalFont_DrawLine(s_rankText, s_number.x, s_number.y, FONT_SMALL, s_rankFlags);
		s_rankText[0] = '\0';
		s_drawRank = s_drivers[character.baseID].driverRank;
		CTR_TEST_CHECK(s_visible[s_drawRank], "portrait belongs to a visible driver");
	}
	else
	{
		CTR_TEST_CHECK_EQ(character.baseID, s_portraits, "rank portraits resolve the actual driver's identity");
	}
	return NULL;
}

void UI_DrawDriverIcon(struct Icon *icon, s16 x, s16 y, struct PrimMem *prim, u32 *ot, char transparency, s16 scale, u32 color)
{
	(void)icon; (void)prim; (void)ot; (void)transparency; (void)color;
	if (s_custom)
	{
		s_positions[s_drawRank] = (SVec2){.x = x, .y = y};
		const int width = FP_Mult(43, scale);
		const int inset = Widescreen_CenteredEdgeShift(width);
		if (g_config.rankList == RANK_LIST_EXPANDED)
		{
			CTR_TEST_CHECK_EQ(s_number.x, x + width - inset, "all ranks start at the visible right edge of the portrait");
			CTR_TEST_CHECK(s_numberScale <= FP(1) && (scale == FP(1) || s_numberScale > scale),
			               "Expanded enlarges compact labels up to vanilla size");
			if (s_portraits == 0)
			{
				CTR_TEST_CHECK_EQ(s_arrowPosition.x + Widescreen_ScaleWidth(8), x + inset, "arrow follows the visible left edge");
				CTR_TEST_CHECK_EQ(s_arrowPosition.y, y + FP_Mult(25, scale) / 2, "arrow stays centered during a pass");
			}
		}
		else
		{
			CTR_TEST_CHECK_EQ(s_number.x - x, inset + (width - 2 * inset) * 3 / 4, "number moves horizontally with its portrait");
			CTR_TEST_CHECK_EQ(s_number.y - y, -FP_Mult(2, scale), "number moves vertically with its portrait");
			CTR_TEST_CHECK_EQ(s_numberScale, scale, "Saphi-like font and portrait share a single scale");
		}
		CTR_TEST_CHECK(s_number.y >= s_clockBottom && y >= s_clockBottom && y + FP_Mult(25, scale) <= UI_DRIVER_ICON_CLIP_MAX,
		               "every portrait clears the clock and fits above the renderer's clipping boundary");
	}
	else
	{
		CTR_TEST_CHECK(x == 0x14 && y == 0x39 + s_portraits * 0x1b && scale == FP(1), "portraits retain retail placement and size");
	}
	s_portraits++;
}

// Only the retail layout uses the angular transition.
void UI_Lerp2D_Angular(SVec2 *pos, s16 from, s16 to, s16 frame)
{
	(void)pos; (void)from; (void)to; (void)frame;
	CtrTest_Bail("fixture should not animate a rank transition");
}

void DecalHUD_DrawPolyGT4(struct Icon *icon, s32 x, s32 y, struct PrimMem *prim, u32 *ot,
                          Color c0, Color c1, Color c2, Color c3, u8 transparency, s16 scale)
{
	(void)icon; (void)x; (void)y; (void)prim; (void)ot; (void)c0; (void)c1; (void)c2; (void)c3; (void)transparency; (void)scale;
	CtrTest_Bail("fixture should not draw multiplayer progress");
}

void DecalHUD_DrawWeapon(struct Icon *icon, s32 x, s32 y, struct PrimMem *prim, u32 *ot, u8 transparency, s16 scale, s16 rotation)
{
	(void)icon; (void)x; (void)y; (void)prim; (void)ot; (void)transparency; (void)scale; (void)rotation;
	CtrTest_Bail("fixture should not draw a Warpball");
}

s32 MATH_VectorNormalize(SVec3 *v) { (void)v; return 0; }
void MTC2(u32 value, s32 reg) { (void)value; (void)reg; }
void CTC2(u32 value, s32 reg) { (void)value; (void)reg; }
u32 CFC2(s32 reg) { (void)reg; return 0; }
s32 MFC2_S(s32 reg) { (void)reg; return 0; }
int doCOP2(int op) { (void)op; return 0; }

static void CheckField(int racers, u32 mode, int expectedRows)
{
	s_tracker.gameMode1 = mode;
	s_tracker.numBotsNextGame = racers - 1;
	for (int i = 0; i < (int)len(s_drivers); i++)
	{
		s_drivers[i].driverRank = i;
		s_drivers[i].driverID = i;
		if (i < UI_RANK_DRIVER_COUNT)
		{
			data.rankIconsCurr[i] = i;
		}
		s_tracker.drivers[i] = i < racers ? &s_drivers[i] : NULL;
	}
	s_drivers[0].driverRank = s_playerRank;
	for (int i = 1; i <= s_playerRank; i++)
	{
		s_drivers[i].driverRank = i - 1;
	}
	for (int i = 0; i < racers; i++)
	{
		s_tracker.driversInRaceOrder[s_drivers[i].driverRank] = &s_drivers[i];
	}
	memset(s_visible, 0, sizeof(s_visible));
	s_labels = 0;
	s_portraits = 0;
	s_arrows = 0;
	UI_DrawRankedDrivers();
	CTR_TEST_CHECK_EQ(s_arrows, s_custom && g_config.rankList == RANK_LIST_EXPANDED, "only Expanded marks the player once");
	CTR_TEST_CHECK_EQ(s_labels, expectedRows, "only occupied visible positions get a label");
	CTR_TEST_CHECK_EQ(s_portraits, expectedRows, "the displayed ranks have matching portraits");
}

static void TestRankRestore(void)
{
	CTR_TEST_SECTION("restoring mid-race discards transient portrait positions");
	const int styles[] = {RANK_LIST_SAPHI, RANK_LIST_EXPANDED};
	s_custom = true;
	for (unsigned i = 0; i < len(styles); i++)
	{
		g_config.rankList = styles[i];
		s_tracker.elapsedEventTime = 100;
		s_playerRank = 0;
		CheckField(8, 0, 8);
		const SVec2 first = s_positions[0];
		const SVec2 second = s_positions[1];
		s_playerRank = 1;
		CheckField(8, 0, 8);
		CTR_TEST_CHECK(s_positions[1].x != second.x || s_positions[1].y != second.y, "ordinary passes still animate");
		s_playerRank = 0;
		UI_ResetRankMotion();
		CheckField(8, 0, 8);
		CTR_TEST_CHECK(s_positions[0].x == first.x && s_positions[0].y == first.y, "first restored frame uses saved standings");
	}
	s_tracker.elapsedEventTime = 0;
	s_custom = false;
}

static void TestExpanded(void)
{
	CTR_TEST_SECTION("Expanded podium and sliding window");
	s_hud.group.numIcons = len(s_hud.icons);
	s_hud.icons[UI_RANK_ARROW] = &s_arrow;
	s_tracker.iconGroup[UI_RANK_HUD_GROUP] = &s_hud.group;
	g_config.rankList = RANK_LIST_EXPANDED;
	s_custom = true;
	for (int count = 2; count <= RACE_FIELD_CONFIG_MAX_RACERS; count++)
	{
		for (s_playerRank = 0; s_playerRank < count; s_playerRank++)
		{
			CheckField(count, 0, count < 8 ? count : 8);
			CTR_TEST_CHECK(s_visible[s_playerRank], "the player never leaves the window");
			CTR_TEST_CHECK(s_visible[0] && s_visible[1] && (count < 3 || s_visible[2]), "the podium stays visible");
			if (count > 8)
			{
				int first = s_playerRank <= 5 ? 3 : s_playerRank - 2;
				if (first + 5 > count)
				{
					first = count - 5;
				}
				for (int rank = first; rank < first + 5; rank++)
				{
					CTR_TEST_CHECK(s_visible[rank], "five consecutive positions follow the player");
				}
			}
		}
	}
	s_playerRank = 15;
	s_drivers[6].damageColorTimer = 4;
	s_drivers[1].actionsFlagSet = ACTION_RACE_FINISHED;
	s_drivers[0].actionsFlagSet = ACTION_RACE_FINISHED;
	CheckField(16, 0, 8);
	s_drivers[0].actionsFlagSet = 0;
	CTR_TEST_CHECK_EQ(s_drivers[6].damageColorTimer, 3, "offscreen damage advances exactly once");
	s_drivers[1].actionsFlagSet = 0;
	s_drivers[6].damageColorTimer = 0;
	CTR_TEST_SECTION("Expanded across aspect ratios and window changes");
	for (int aspect = 0; aspect <= 3; aspect++)
	{
		g_config.aspectRatio = aspect;
		s_playerRank = 0;
		CheckField(4, 0, 4);
		s_playerRank = 5;
		CheckField(16, 0, 8);
		s_tracker.elapsedEventTime = 100;
		s_playerRank = 6;
		for (int frame = 0; frame < UI_RANK_TRANSITION_FRAMES; frame++)
		{
			CheckField(16, 0, 8);
			CTR_TEST_CHECK(!s_visible[3] && s_visible[8], "the first scroll exchanges fourth for ninth");
		}
		for (int pass = 0; pass < 2; pass++)
		{
			s_playerRank = pass == 0 ? 7 : 6;
			for (int frame = 0; frame < UI_RANK_TRANSITION_FRAMES; frame++)
			{
				CheckField(16, 0, 8);
				const int step = s_positions[1].y - s_positions[0].y;
				for (int rank = s_playerRank - 1; rank <= s_playerRank + 2; rank++)
				{
					CTR_TEST_CHECK_EQ(s_positions[rank].y - s_positions[rank - 1].y, step, "scroll keeps rows evenly spaced");
				}
			}
		}
		s_tracker.elapsedEventTime = 0;
	}
	g_config.aspectRatio = 0;
	s_playerRank = 0;
	s_custom = false;
}

int main(void)
{
	static u32 menuColors[] = {0x00112233, 0x00445566, 0x00778899, 0x00aabbcc};
	data.ptrColor[ORANGE] = menuColors;
	sdata->gGT = &s_tracker;
	s_tracker.numPlyrCurrGame = 1;
	s_tracker.backBuffer = &s_buffer;
	data.font_charPixWidth[FONT_SMALL] = 13;
	data.font_charPixHeight[FONT_SMALL] = 8;

	CTR_TEST_SECTION("small solo fields leave no orphaned rank labels");
	CheckField(2, 0, 2);
	CheckField(3, 0, 3);
	CTR_TEST_SECTION("full fields and boss races keep their retail rows");
	CheckField(4, 0, 4);
	CheckField(8, 0, 4);
	CheckField(2, ADVENTURE_BOSS, 2);
	g_config.rankList = RANK_LIST_EXPANDED;
	CheckField(2, ADVENTURE_BOSS, 2);
	TestExpanded();
	TestRankRestore();
	CTR_TEST_SECTION("Adventure standings with one through seven lap rows");
	s_custom = true;
	for (int laps = 1; laps <= 7; laps++)
	{
		s_clockBottom = 36 + laps * 8;
		for (int count = 2; count <= RACE_FIELD_CONFIG_MAX_RACERS; count++)
		{
			s_playerRank = count - 1;
			g_config.rankList = RANK_LIST_SAPHI;
			CheckField(count, ADVENTURE_MODE, count);
			g_config.rankList = RANK_LIST_EXPANDED;
			CheckField(count, ADVENTURE_MODE, count < 8 ? count : 8);
			const int lastScale = s_numberScale;
			s_playerRank = 0;
			CheckField(count, ADVENTURE_MODE, count < 8 ? count : 8);
			CTR_TEST_CHECK_EQ(s_numberScale, lastScale, "scrolling the standings never changes the scale");
		}
	}
	s_clockBottom = 44;
	s_custom = false;
	g_config.rankList = RANK_LIST_SAPHI;
	CheckField(2, ADVENTURE_BOSS, 2);
	s_custom = true;
	CTR_TEST_SECTION("Saphi-like menu gradient and finish colors");
	s_playerRank = 1;
	s_drivers[1].actionsFlagSet = ACTION_RACE_FINISHED;
	CheckField(8, 0, 8);
	s_drivers[0].actionsFlagSet = ACTION_RACE_FINISHED;
	CheckField(8, 0, 8);
	s_drivers[0].actionsFlagSet = 0;
	s_drivers[1].actionsFlagSet = 0;
	CTR_TEST_SECTION("Saphi staggered grid");
	int previousScale = FP(1);
	for (int count = 2; count <= RACE_FIELD_CONFIG_MAX_RACERS; count++)
	{
		struct RankList list = {0};
		UI_Rank_Saphi(&list, count);
		const int columns = count <= 4 ? 1 : 2;
		const int aboveList = list.slots[0].y + list.numberOffset.y - 44;
		const int belowList = 171 - list.slots[count - 1].y - FP_Mult(25, list.scale);
		CTR_TEST_CHECK(abs(belowList - aboveList - 6) <= 1, "the complete list sits three pixels above center");
		if (columns == 2)
		{
			CTR_TEST_CHECK(list.slots[0].x < list.slots[1].x && list.slots[0].y < list.slots[1].y,
			               "second position is right of and lower than first");
		}
		CTR_TEST_CHECK(count <= UI_RANK_DRIVER_COUNT ? list.scale == FP(1) : list.scale < previousScale,
		               "portraits and numbers never exceed Vanilla size and shrink beyond eight karts");
		for (int rank = columns; rank < count; rank++)
		{
			const SVec2 *above = &list.slots[rank - columns];
			const SVec2 *slot = &list.slots[rank];
			CTR_TEST_CHECK(slot->x == above->x && slot->y > above->y + FP_Mult(25, list.scale),
			               "each new row clears the portrait above it");
		}
		previousScale = list.scale;
		s_playerRank = count - 1;
		CheckField(count, 0, count);
	}
	CTR_TEST_SECTION("Saphi number and column spacing follow the aspect ratio");
	for (int aspect = 0; aspect <= 3; aspect++)
	{
		g_config.aspectRatio = aspect;
		for (int count = 2; count <= RACE_FIELD_CONFIG_MAX_RACERS; count++)
		{
			struct RankList list = {0};
			UI_Rank_Saphi(&list, count);
			if (count <= 4)
			{
				CTR_TEST_CHECK_EQ(list.slots[0].x, list.slots[count - 1].x, "small fields use one column");
			}
			else
			{
				const int width = FP_Mult(43, list.scale);
				const int inset = Widescreen_CenteredEdgeShift(width);
				const int lastLeft = (count - 1) / 2 * 2;
				const int textWidth = Widescreen_ScaleWidth(FP_Mult(lastLeft >= 9 ? 26 : 13, list.scale));
				const int gap = list.slots[1].x + inset - list.slots[lastLeft].x - list.numberOffset.x - textWidth;
				CTR_TEST_CHECK(gap > 0 && abs(gap * 5 - (width - 2 * inset)) < 5,
				               "the widest left label clears the next portrait by a fifth of its visible width");
			}
			for (int rank = 0; rank < count; rank++)
			{
				const SVec2 *slot = &list.slots[rank];
				const int width = FP_Mult(43, list.scale);
				PolyFT4 portrait = {0};
				portrait.v[0].pos.x = slot->x;
				portrait.v[1].pos.x = slot->x + width;
				Widescreen_CompressNative(&portrait);
				CTR_TEST_CHECK_EQ(slot->x + list.numberOffset.x, portrait.v[0].pos.x + (portrait.v[1].pos.x - portrait.v[0].pos.x) * 3 / 4,
				                  "one- and two-digit labels follow the drawn portrait edge");
			}
		}
	}
	g_config.aspectRatio = 0;
	CTR_TEST_SECTION("portrait and rank move together during a pass");
	s_playerRank = 0;
	CheckField(8, 0, 8);
	s_tracker.elapsedEventTime = 100;
	s_playerRank = 3;
	for (int frame = 0; frame < UI_RANK_TRANSITION_FRAMES; frame++)
	{
		CheckField(8, 0, 8);
	}
	CTR_TEST_SECTION("returning to Vanilla during a race");
	s_custom = false;
	s_playerRank = 0;
	g_config.rankList = RANK_LIST_VANILLA;
	s_tracker.elapsedEventTime = 100;
	data.rankIconsTransitionTimer[0] = 2;
	data.rankIconsDesired[0] = 1;
	CheckField(8, 0, 4);
	CTR_TEST_CHECK_EQ(data.rankIconsTransitionTimer[0], 0, "returning from Saphi cancels old retail movement");
	CTR_TEST_SECTION("distance and transitions");
	struct Driver player = {.lapIndex = 1, .distanceToFinish_curr = 990};
	struct Driver rival = {.distanceToFinish_curr = 10};
	CTR_TEST_CHECK(UI_Rank_Tint(&rival, &player, 1000, 0x808080) > 0x707070, "finish line neighbors stay bright");
	CTR_TEST_CHECK_EQ(UI_Rank_Tint(&rival, &player, 1000, 0xff), 0xff, "damage flash overrides shading");
	player.lapIndex = 0;
	rival.actionsFlagSet = ACTION_BEHIND_START_LINE;
	const u32 near = UI_Rank_Tint(&rival, &player, 1000, 0x808080);
	CTR_TEST_CHECK(near > 0x707070, "a driver still on the starting grid stays bright");
	rival.actionsFlagSet = 0;
	CTR_TEST_CHECK(UI_Rank_Tint(&rival, &player, 1000, 0x808080) < near, "distant racers are dimmer");
	CTR_TEST_CHECK_EQ(UI_Rank_Tint(&player, &player, 1000, 0x808080), 0x808080, "player remains at full brightness");
	struct RankMotion motion = {0};
	UI_Rank_Move(&motion, (SVec2){0}, true);
	for (int frame = 1; frame <= UI_RANK_TRANSITION_FRAMES; frame++)
	{
		SVec2 point = UI_Rank_Move(&motion, (SVec2){.x = 40, .y = 20}, false);
		CTR_TEST_CHECK(point.x == frame * 8 && point.y == frame * 4, "a swap slides across both axes");
	}
	CTR_TEST_SECTION("damage colors wrap each channel independently");
	const s16 timers[] = {-100, -30, -1, 0, 1, 30, 100};
	for (u32 i = 0; i < len(timers); i++)
	{
		const int timer = timers[i];
		const int strength = (timer < 0 ? timer + 30 : 30 - timer) * 4;
		const u8 red = timer < 0 ? strength : 255 - strength;
		const u8 green = timer < 0 ? 255 - strength : strength;
		const u8 blue = strength;
		const u32 expected = timer == 0 ? 0x808080u : red | ((u32)green << 8) | ((u32)blue << 16);
		s_drivers[0].damageColorTimer = timer;
		CTR_TEST_CHECK_EQ((u32)UI_Rank_GetDamageColor(0), expected, "out-of-range timers cannot carry into adjacent color channels");
		CTR_TEST_CHECK_EQ(s_drivers[0].damageColorTimer, timer + (timer < 0) - (timer > 0), "damage timers advance once toward zero");
	}
	return CtrTest_Summary();
}

struct ScreenElementCapture screenElements;
