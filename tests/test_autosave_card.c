// Autosave with the profile, card and file code behind it. Only opening and writing the
// host file are replaced, so a test can make them fail on every platform.
#include <shared/ctr_test.h>
#include <shared/ctr_test_scratch.h>
#include <common.h>
#include <errno.h>
#include <platform/native_ini.h>
#include <platform/native_memcard.h>

static bool s_openFails;
static bool s_writeFails;

static FILE *TestOpen(const char *path, const char *mode)
{
	if (s_openFails)
	{
		errno = EACCES;
		return NULL;
	}
	return fopen(path, mode);
}

static bool TestSave(const char *path, NativeIniWriter writer, const void *context)
{
	return !s_writeFails && NativeIni_Save(path, writer, context);
}

#define fopen          TestOpen
#define NativeIni_Save TestSave
#include <platform/native_memcard.c>
#undef fopen
#undef NativeIni_Save

struct sData sdata_static;
struct Data data;
NativeConfig g_config;

#include <game/GAMEPROG.c>
#include <game/RefreshCard.c>
#include <game/SelectProfile.c>
#include <game/MEMCARD/MEMCARD_Checksum.c>
#include <game/MEMCARD/MEMCARD_Icon.c>
#include <game/MEMCARD/MEMCARD_String.c>
#include <platform/native_memcard_adapter.c>
#include <game/adventure-rules/AdventureSave.c>
#include <game/adventure-rules/AdventureSlots.c>
#include <game/Autosave.c>

// The adventure in play is a retail one, so nothing asks these for more.
bool AdventureSession_IsCustom(void) { return false; }
void AdventureSession_ExportCustom(struct AdventureSaveRecord *record) { (void)record; }
void AdventureSession_EndCustom(void) {}
const struct AdventureRules *AdventureSession_Rules(void) { return NULL; }
void AdventureSession_Summary(const u32 *rewards, struct AdventureSummary *summary) { (void)rewards; (void)summary; }
enum NativeAdventureRulesStorageResult NativeAdventureRulesStorage_Save(int slot, const struct AdventureRules *rules, uint32_t *digest)
{
	(void)slot;
	(void)rules;
	(void)digest;
	return 0;
}
void NativeAdventureRulesStorage_Finish(int slot, const uint32_t *previous, const uint32_t *next, bool committed)
{
	(void)slot;
	(void)previous;
	(void)next;
	(void)committed;
}
const struct NativeCharacterMetadata *NativeCharacterLibrary_Find(const char *identity) { (void)identity; return NULL; }
const char *NativeCharacterLibrary_ModelPath(const struct NativeCharacterMetadata *entry, int detail) { (void)entry; (void)detail; return NULL; }
void LOAD_PrepareCharacterIcons(void) {}
void RaceConfig_LoadGameOptions(void) {}

// Leaving the profile menu for another one.
struct RectMenu *QueueLoadTrack_GetMenuPtr(void) { return NULL; }
struct RectMenu *MM_AdvNewLoad_GetMenuPtr(void) { return NULL; }
void MM_JumpTo_Title_Returning(void) {}
void SubmitName_RestoreName(s16 submitNameMode) { (void)submitNameMode; }
void RECTMENU_Hide(struct RectMenu *menu) { (void)menu; }
void Garage_Leave(void) {}
void INSTANCE_Death(struct Instance *instance) { (void)instance; }

static struct GameTracker game;
static char s_text[] = "";

enum
{
	PLAYED_SLOT = 0,
	OTHER_SLOT = 1,
	CUP = GAME_PROGRESS_CUP_CURRENT_WIN_FIRST_BIT,
	CUP_SAVED = CUP + GAME_PROGRESS_CUP_PREVIOUS_WIN_OFFSET,
};

static struct MemcardData *Card(void)
{
	return (struct MemcardData *)sdata->ptrToMemcardBuffer1;
}

static bool Bit(const u32 *unlocks, int bit)
{
	return (unlocks[MEMCARD_BIT_WORD(bit)] & MEMCARD_BIT_MASK(bit)) != 0;
}

// What the file holds, read past the game's own buffer.
static struct MemcardData OnDisk(void)
{
	struct MemcardData file;
	char name[] = "bu00:BASCUS-94426-SLOTS";
	if (NativeMemcard_ReadSaveData(name, (u8 *)&file, sizeof(file), 0x100) != NATIVE_MEMCARD_OK)
	{
		CtrTest_Bail("cannot read the card file back");
	}
	return file;
}

static void Run(void)
{
	for (int tick = 0; tick < 20; tick++)
	{
		Autosave_Update(&game);
		RefreshCard_Entry();
	}
}

// Starts the game over with the card file as it is.
static void Boot(void)
{
	memset(&s_autosave, 0, sizeof(s_autosave));
	memset(s_memcardNativeInfoSeen, 0, sizeof(s_memcardNativeInfoSeen));
	memset(&sdata->memcard, 0, sizeof(sdata->memcard));
	memset(&sdata->gameSave, 0, sizeof(sdata->gameSave));
	memset(&sdata->advProgress, 0, sizeof(sdata->advProgress));
	memset(Card(), 0, MEMCARD_FILE_DATA_SIZE);
	sdata->boolAdvProfilesChecked = 0;
	sdata->unk8008d95c = 0;
	sdata->unk_memcardRelated_8008d928 = 0;
	sdata->memcardAction = SELECT_PROFILE_ACTION_LOAD;
	sdata->mcStart = 2;
	sdata->mcScreenText = MC_SCREEN_CHECKING;
	RefreshCard_QueueGetInfo();
	Run();
}

static void Play(int slot)
{
	sdata->advProfileIndex = slot;
	sdata->advProgress = Card()->profile.advProgress[slot];
}

static void EnterHub(void)
{
	s_autosave.noticeTicks = 0;
	Autosave_EnterHub();
	Run();
}

static bool Saved(void)
{
	return s_autosave.noticeTicks != 0 && !s_autosave.failed;
}

static bool Failed(void)
{
	return s_autosave.noticeTicks != 0 && s_autosave.failed;
}

static bool WinCup(void)
{
	s_autosave.noticeTicks = 0;
	sdata->gameSave.progress.unlocks[MEMCARD_BIT_WORD(CUP)] |= MEMCARD_BIT_MASK(CUP);
	const bool handled = Autosave_CupProgress(false);
	Run();
	return handled;
}

// Writes a card with an adventure in each of the first two slots.
static void NewCard(void)
{
	GAMEPROG_InitFullMemcard((struct MemcardProfile *)Card());
	Card()->profile.advProgress[PLAYED_SLOT].characterID = 3;
	Card()->profile.advProgress[OTHER_SLOT].characterID = 5;
	char *name = data.s_BASCUS_94426_SLOTS;
	if (MEMCARD_Save(0, name, NULL, (u8 *)Card(), MEMCARD_FILE_DATA_SIZE, 0) != MC_RETURN_IOE)
	{
		CtrTest_Bail("cannot write the card file");
	}
}

static bool BothAdventuresOnDisk(void)
{
	const struct MemcardData file = OnDisk();
	return file.profile.advProgress[PLAYED_SLOT].characterID == 3 && file.profile.advProgress[OTHER_SLOT].characterID == 5;
}

static void Delete(int slot)
{
	struct RectMenu menu = {.rowSelected = (s16)slot};
	*SelectProfile_AllProfiles_Mode() = SELECT_PROFILE_SCREEN_GREEN_LOAD_SAVE;
	*SelectProfile_AllProfiles_ExitToPrevious() = 0;
	sdata->memcardAction = SELECT_PROFILE_ACTION_DELETE;
	GAMEPROG_NewProfile_InsideAdv(&Card()->profile.advProgress[slot]);
	SelectProfile_StartCardSave();
	Run();
	SelectProfile_FinalizeAdventure(&menu);
}

int main(void)
{
	char root[256];
	CtrTestScratch_Open(root, sizeof(root), "autosave_card", NULL);
	NativeMemcard_SetRoot(root);
	static char *strings[0x1000];
	for (int i = 0; i < (int)len(strings); i++) { strings[i] = s_text; }
	sdata->lngStrings = strings;
	sdata->ptrToMemcardBuffer1 = sdata->ptrToMemcardBuffer2 = sdata->memcardBytes;
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_ARENA;
	game.levelID = N_SANITY_BEACH;
	strcpy(data.s_BASCUS_94426_SLOTS, "BASCUS-94426-SLOTS");
	strcpy(data.s_BASCUS_94426G_Star, "BASCUS-94426G*");
	g_config.autosave = true;

	CTR_TEST_SECTION("No card file yet");
	Boot();
	CTR_TEST_CHECK(WinCup() && Saved(), "a won cup makes the file without asking");
	CTR_TEST_CHECK(Bit(OnDisk().profile.gameSave.progress.unlocks, CUP_SAVED), "and the file has the cup");

	CTR_TEST_SECTION("A card file that cannot be opened");
	NewCard();
	s_openFails = true;
	Boot();
	CTR_TEST_CHECK(!WinCup(), "a won cup asks the player");
	Play(PLAYED_SLOT);
	EnterHub();
	CTR_TEST_CHECK(!Saved() && !Failed(), "a hub saves nothing");
	s_openFails = false;
	CTR_TEST_CHECK(BothAdventuresOnDisk(), "and the adventures stay in the file");

	CTR_TEST_SECTION("A cup that cannot be saved");
	Boot();
	s_writeFails = true;
	CTR_TEST_CHECK(WinCup() && Failed(), "is reported");
	CTR_TEST_CHECK(!Bit(sdata->gameSave.progress.unlocks, CUP_SAVED) && !Bit(Card()->profile.gameSave.progress.unlocks, CUP_SAVED),
	               "it does not count as saved, so winning it again is new");
	s_writeFails = false;
	CTR_TEST_CHECK(WinCup() && Saved(), "the next win saves it");
	CTR_TEST_CHECK(Bit(sdata->gameSave.progress.unlocks, CUP_SAVED) && Bit(OnDisk().profile.gameSave.progress.unlocks, CUP_SAVED), "in the file too");
	CTR_TEST_CHECK(BothAdventuresOnDisk(), "and leaves the adventures alone");
	s_writeFails = true;
	CTR_TEST_CHECK(WinCup() && Failed() && Bit(sdata->gameSave.progress.unlocks, CUP_SAVED), "a later failure keeps a cup that is in the file");
	s_writeFails = false;

	CTR_TEST_SECTION("An adventure that cannot be saved");
	Boot();
	Play(PLAYED_SLOT);
	EnterHub();
	sdata->advProgress.rewards[0] |= 0x40;
	s_writeFails = true;
	EnterHub();
	CTR_TEST_CHECK(Failed(), "is reported");
	s_writeFails = false;
	EnterHub();
	CTR_TEST_CHECK(Saved() && (OnDisk().profile.advProgress[PLAYED_SLOT].rewards[0] & 0x40) != 0, "the next hub saves it, with nothing new since");
	CTR_TEST_CHECK(BothAdventuresOnDisk(), "and the other adventure is still there");
	EnterHub();
	CTR_TEST_CHECK(!Saved() && !Failed(), "after that there is nothing to save");

	CTR_TEST_SECTION("Deleting adventures while playing one");
	Delete(OTHER_SLOT);
	CTR_TEST_CHECK_EQ(sdata->advProfileIndex, PLAYED_SLOT, "deleting another one keeps the slot in play");
	sdata->advProgress.rewards[0] |= 0x80;
	EnterHub();
	CTR_TEST_CHECK(Saved() && (OnDisk().profile.advProgress[PLAYED_SLOT].rewards[0] & 0x80) != 0, "which still saves");
	Delete(PLAYED_SLOT);
	sdata->advProgress.rewards[0] |= 0x100;
	EnterHub();
	CTR_TEST_CHECK(!Saved() && !Failed() && OnDisk().profile.advProgress[PLAYED_SLOT].characterID < 0, "deleting the one in play does not bring it back");

	NativeMemcard_RemoveRoot(root);
	return CtrTest_Summary();
}
