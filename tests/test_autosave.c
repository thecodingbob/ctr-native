#include <shared/ctr_test.h>
#include <game/Autosave.c>

struct sData sdata_static;
NativeConfig g_config;
static struct GameTracker game;
static enum AutosaveStart start;
static enum CardWriteStatus status;
static int adventureSaves;
static int cupSaves;
static int lines;
static int lastMessage;
static int arenaX;
static bool flagOffScreen = true;

enum AutosaveStart SelectProfile_AutosaveAdventure(void) { adventureSaves++; return start; }
enum AutosaveStart SelectProfile_AutosaveCupProgress(void) { cupSaves++; return start; }
enum CardWriteStatus RefreshCard_WriteStatus(void) { return status; }
b32 RaceFlag_IsFullyOffScreen(void) { return flagOffScreen; }
const char *LANG_GetString(int id)
{
	if (lines == 0)
	{
		lastMessage = id;
	}
	return "";
}
void SelectProfile_DrawSaveCompleted(s16 x, s16 y)
{
	(void)x;
	(void)y;
	lastMessage = LNG_SAVE_COMPLETED;
	lines++;
}
void DecalFont_DrawLine(char *text, s16 x, s16 y, s16 font, s16 flags)
{
	(void)text;
	arenaX = x;
	(void)y;
	(void)font;
	(void)flags;
	lines++;
}

static int Draw(void)
{
	lines = 0;
	Autosave_DrawNotice(&game);
	return lines;
}

static void ClearNotice(void)
{
	while (Draw() != 0) {}
}

int main(void)
{
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	game.pushBuffer_UI.fadeFromBlack_currentValue = AUTOSAVE_FADE_FINISHED;
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_ARENA;
	start = AUTOSAVE_STARTED;

	CTR_TEST_SECTION("The option is off");
	Autosave_EnterHub();
	Autosave_Update(&game);
	CTR_TEST_CHECK(adventureSaves == 0, "entering a hub saves nothing");
	CTR_TEST_CHECK(!Autosave_CupProgress(false) && cupSaves == 0, "a won cup still asks the player");

	g_config.autosave = true;
	CTR_TEST_SECTION("Entering a hub");
	Autosave_Update(&game);
	CTR_TEST_CHECK(adventureSaves == 0, "turning the option on in a hub waits for the next one");
	Autosave_EnterHub();
	sdata->Loading.stage = LOAD_REQUESTED;
	Autosave_Update(&game);
	CTR_TEST_CHECK(adventureSaves == 0, "the save waits for loading to end");
	sdata->Loading.stage = LOAD_IDLE;
	struct RectMenu menu = {0};
	sdata->ptrActiveMenu = &menu;
	Autosave_Update(&game);
	CTR_TEST_CHECK(adventureSaves == 0, "and for an open menu to close");
	sdata->ptrActiveMenu = NULL;
	status = CARD_WRITE_PENDING;
	Autosave_Update(&game);
	Autosave_Update(&game);
	CTR_TEST_CHECK(adventureSaves == 1 && Draw() == 0, "it saves once, and says nothing before the card is written");
	CTR_TEST_CHECK(!Autosave_CupProgress(false) && cupSaves == 0, "a second write does not start over the first");
	status = CARD_WRITE_DONE;
	Autosave_Update(&game);
	flagOffScreen = false;
	CTR_TEST_CHECK(Draw() == 0, "the notice waits until the flag is gone");
	flagOffScreen = true;
	sdata->ptrActiveMenu = &menu;
	CTR_TEST_CHECK(Draw() == 0, "the notice waits behind a menu");
	sdata->ptrActiveMenu = NULL;
	int shown = 0;
	while (Draw() != 0) { shown++; }
	CTR_TEST_CHECK(shown == AUTOSAVE_NOTICE_TICKS && adventureSaves == 1 && lastMessage == LNG_SAVE_COMPLETED, "and then shows for its full time");

	CTR_TEST_SECTION("Nothing to save, and failures");
	start = AUTOSAVE_SKIPPED;
	Autosave_EnterHub();
	Autosave_Update(&game);
	Autosave_Update(&game);
	CTR_TEST_CHECK(adventureSaves == 2 && Draw() == 0, "an unchanged adventure shows no notice");
	start = AUTOSAVE_REFUSED;
	Autosave_EnterHub();
	Autosave_Update(&game);
	CTR_TEST_CHECK(Draw() == 1 && lastMessage == LNG_EXPANDED_AUTOSAVE_FAILED, "a rules file that cannot be written is reported");
	ClearNotice();
	start = AUTOSAVE_STARTED;
	status = CARD_WRITE_FAILED;
	Autosave_EnterHub();
	Autosave_Update(&game);
	Autosave_Update(&game);
	CTR_TEST_CHECK(Draw() == 1 && lastMessage == LNG_EXPANDED_AUTOSAVE_FAILED, "so is a failed card write");
	ClearNotice();

	CTR_TEST_SECTION("Arcade cups");
	game.gameMode1 = ADVENTURE_ARENA;
	const int before = adventureSaves;
	Autosave_EnterHub();
	Autosave_Update(&game);
	CTR_TEST_CHECK(adventureSaves == before, "the podium of an arcade cup does not save an adventure");
	status = CARD_WRITE_DONE;
	CTR_TEST_CHECK(Autosave_CupProgress(true) && cupSaves == 1, "a won cup saves without asking");
	Autosave_Update(&game);
	CTR_TEST_CHECK(Draw() == 2 && lastMessage == LNG_SAVE_COMPLETED, "and still announces a new battle arena");
	game.levelID = MAIN_MENU_LEVEL;
	sdata->ptrActiveMenu = &menu;
	flagOffScreen = false;
	// The longest arena translations use 33 small glyphs at 13 pixels each.
	CTR_TEST_CHECK(Draw() == 2 && 2 * arenaX >= 33 * 13, "the title leaves room for both lines at 4:3");
	ClearNotice();
	flagOffScreen = true;
	sdata->ptrActiveMenu = NULL;
	CTR_TEST_CHECK(Draw() == 0, "the notice expires before the next race");
	start = AUTOSAVE_SKIPPED;
	CTR_TEST_CHECK(!Autosave_CupProgress(true) && Draw() == 0, "without a usable card the player is asked");
	return CtrTest_Summary();
}
