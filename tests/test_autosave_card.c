// Exercise the real card code with disposable saves and simulated I/O failures.
#include <shared/ctr_test.h>
#include <shared/ctr_test_scratch.h>
#include <common.h>
#include <errno.h>
#include <platform/native_external_file.h>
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

static bool s_interruptCreation;
static bool s_restoreAfterStage;
static void RestoreCard(void);

static bool InterruptedWrite(FILE *file, const void *context)
{
	(void)context;
	CTR_TEST_CHECK(fputc(1, file) != EOF && fflush(file) == 0, "part of the file reached disk");
	CTR_TEST_CHECK(!NativeMemcard_FileExists("bu00:BASCUS-94426-SLOTS"), "the incomplete card is not visible");
	return false;
}

static char *TestStage(const char *path, NativeExternalFileWriter writer, const void *context)
{
	if (s_writeFails) { return NULL; }
	char *temporary = NativeExternalFile_Stage(path, s_interruptCreation ? InterruptedWrite : writer, context);
	if (temporary && s_restoreAfterStage)
	{
		s_restoreAfterStage = false;
		RestoreCard();
	}
	return temporary;
}

#define fopen          TestOpen
#define NativeExternalFile_Stage TestStage
#include <platform/native_memcard.c>
#undef fopen
#undef NativeExternalFile_Stage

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

// These tests use retail adventures.
bool AdventureSession_IsCustom(void) { return false; }
void AdventureSession_ExportCustom(struct AdventureSaveRecord *record) { (void)record; }
void AdventureSession_EndCustom(void) {}
const struct AdventureRules *AdventureSession_Rules(void) { return NULL; }
void AdventureSession_Summary(const u32 *rewards, struct AdventureSummary *summary) { (void)rewards; memset(summary, 0, sizeof(*summary)); }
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

// Stubs for menu transitions.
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

// Read the file directly so a stale card buffer cannot hide a failed write.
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

// Reset game state and reload the existing file.
static void Boot(void)
{
	memset(&sdata->autosave, 0, sizeof(sdata->autosave));
	memset(NativeMemcard_State(), 0, NativeMemcard_StateSize());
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
	sdata->autosave.noticeTicks = 0;
	Autosave_EnterHub();
	Run();
}

static bool Saved(void)
{
	return sdata->autosave.noticeTicks != 0 && !sdata->autosave.failed;
}

static bool Failed(void)
{
	return sdata->autosave.noticeTicks != 0 && sdata->autosave.failed;
}

static bool WinCup(void)
{
	sdata->autosave.noticeTicks = 0;
	sdata->gameSave.progress.unlocks[MEMCARD_BIT_WORD(CUP)] |= MEMCARD_BIT_MASK(CUP);
	const bool handled = Autosave_CupProgress(false);
	Run();
	return handled;
}

// Seed the first two Adventure slots.
static void NewCard(void)
{
	GAMEPROG_InitFullMemcard(Card());
	Card()->profile.advProgress[PLAYED_SLOT].characterID = 3;
	Card()->profile.advProgress[OTHER_SLOT].characterID = 5;
	char *name = data.s_BASCUS_94426_SLOTS;
	if (MEMCARD_Save(0, name, NULL, (u8 *)Card(), MEMCARD_FILE_DATA_SIZE, 0) != MC_RETURN_IOE)
	{
		CtrTest_Bail("cannot write the card file");
	}
}

static u8 s_backup[MEMCARD_PROFILE_BYTES];

static void BackupCard(void)
{
	FILE *file = fopen(NativeMemcard_PathFromDeviceName("bu00:BASCUS-94426-SLOTS", 0), "rb");
	if (!file) { CtrTest_Bail("cannot open the card for backup"); }
	const size_t size = fread(s_backup, 1, sizeof(s_backup), file);
	if (fclose(file) != 0 || size != sizeof(s_backup)) { CtrTest_Bail("cannot back up the card"); }
}

// Simulate restoring a backup outside the game.
static void RestoreCard(void)
{
	const char *path = NativeMemcard_PathFromDeviceName("bu00:BASCUS-94426-SLOTS", 1);
	FILE *file = fopen(path, "wb");
	if (!file) { CtrTest_Bail("cannot open the card for restore"); }
	const size_t size = fwrite(s_backup, 1, sizeof(s_backup), file);
	if (fclose(file) != 0 || size != sizeof(s_backup))
	{
		CtrTest_Bail("cannot put the card file back");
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

static union
{
	struct GhostHeader header;
	u8 bytes[0x3e00];
} s_ghost;
static char s_ghostName[] = "BASCUS-94426G000000";

// Follow the Time Trial menu's start and stop sequence.
static bool SaveGhost(void)
{
	sdata->GhostRecording.ptrGhost = &s_ghost.header;
	strcpy(data.s_BASCUS_94426G_Question, s_ghostName);
	sdata->memcard.ghostProfile_rowSelect = -1;
	sdata->memcard.ghostProfile_indexSave = 0;
	RefreshCard_StartMemcardAction(6);
	Run();
	const bool done = sdata->unk8008d964 != 0;
	RefreshCard_StopMemcardAction();
	Run();
	return done;
}

static bool LoadGhost(void)
{
	sdata->ptrGhostTapePlaying = &s_ghost.header;
	sdata->memcard.ghostProfile_indexLoad = 0;
	strcpy(sdata->memcard.ghostProfile_memcard[0].profile_name, s_ghostName);
	RefreshCard_StartMemcardAction(5);
	Run();
	const bool done = sdata->unk8008d964 != 0;
	RefreshCard_StopMemcardAction();
	Run();
	return done;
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
	s_interruptCreation = true;
	CTR_TEST_CHECK(WinCup() && Failed(), "an interrupted first save is reported");
	CTR_TEST_CHECK(!NativeMemcard_FileExists("bu00:BASCUS-94426-SLOTS"), "the destination stays absent");
	s_interruptCreation = false;
	CTR_TEST_CHECK(WinCup() && Saved(), "a won cup makes the file without asking");
	CTR_TEST_CHECK(Bit(OnDisk().profile.gameSave.progress.unlocks, CUP_SAVED), "and the file has the cup");

	NewCard();
	BackupCard();
	CTR_TEST_SECTION("A card appears while its first save is staged");
	NativeMemcard_RemoveFile("bu00:BASCUS-94426-SLOTS");
	Boot();
	s_restoreAfterStage = true;
	CTR_TEST_CHECK(WinCup() && Failed() && !s_restoreAfterStage, "publication refuses the new destination");
	CTR_TEST_CHECK(BothAdventuresOnDisk(), "the other card survives");

	CTR_TEST_SECTION("A card file that cannot be opened");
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

	CTR_TEST_SECTION("Ghosts and a card file that could not be opened");
	bool (*const ghosts[])(void) = {SaveGhost, LoadGhost};
	for (int i = 0; i < (int)len(ghosts); i++)
	{
		NewCard();
		s_openFails = true;
		Boot();
		s_openFails = false;
		CTR_TEST_CHECK(ghosts[i](), "the ghost is saved or loaded");
		CTR_TEST_CHECK(!WinCup() && BothAdventuresOnDisk(), "a won cup still asks, and the adventures stay in the file");
	}

	CTR_TEST_SECTION("Leaving the menu before the ghost is loaded or saved");
	for (int action = 5; action <= 6; action++)
	{
		NewCard();
		s_openFails = true;
		Boot();
		s_openFails = false;
		strcpy(sdata->memcard.ghostProfile_memcard[0].profile_name, s_ghostName);
		RefreshCard_StartMemcardAction(action);
		while (sdata->mcScreenText != MC_SCREEN_LOADING && sdata->mcScreenText != MC_SCREEN_SAVING) { RefreshCard_Entry(); }
		RefreshCard_StopMemcardAction();
		Run();
		CTR_TEST_CHECK(!WinCup() && BothAdventuresOnDisk(), "a won cup still asks, and the adventures stay in the file");
	}

	CTR_TEST_SECTION("Ghosts that fail, with the profiles loaded");
	NewCard();
	Boot();
	s_writeFails = true;
	CTR_TEST_CHECK(!SaveGhost(), "the ghost is not saved");
	s_writeFails = false;
	s_openFails = true;
	CTR_TEST_CHECK(!LoadGhost(), "nor loaded");
	s_openFails = false;
	CTR_TEST_CHECK(WinCup() && Saved() && BothAdventuresOnDisk(), "a won cup saves, with both adventures");

	CTR_TEST_SECTION("Deleting adventures while playing one");
	Boot();
	Play(PLAYED_SLOT);
	EnterHub();
	Delete(OTHER_SLOT);
	CTR_TEST_CHECK_EQ(sdata->advProfileIndex, PLAYED_SLOT, "deleting another one keeps the slot in play");
	sdata->advProgress.rewards[0] |= 0x80;
	EnterHub();
	CTR_TEST_CHECK(Saved() && (OnDisk().profile.advProgress[PLAYED_SLOT].rewards[0] & 0x80) != 0, "which still saves");
	Delete(PLAYED_SLOT);
	sdata->advProgress.rewards[0] |= 0x100;
	EnterHub();
	CTR_TEST_CHECK(!Saved() && !Failed() && OnDisk().profile.advProgress[PLAYED_SLOT].characterID < 0, "deleting the one in play does not bring it back");

	CTR_TEST_SECTION("A backup restored after the game loaded the card");
	for (int cup = 0; cup <= 1; cup++)
	{
		RestoreCard();
		Boot();
		Play(PLAYED_SLOT);
		Delete(OTHER_SLOT);
		Boot();
		Play(PLAYED_SLOT);
		CTR_TEST_CHECK(!SelectProfile_AdvProfileOccupied(OTHER_SLOT), "the loaded card has an empty second slot");
		RestoreCard();
		if (cup)
		{
			CTR_TEST_CHECK(WinCup() && Failed(), "a cup autosave reports the conflict");
			CTR_TEST_CHECK(!Bit(sdata->gameSave.progress.unlocks, CUP_SAVED), "the win can be saved later");
		}
		else
		{
			sdata->advProgress.rewards[0] |= 0x40;
			EnterHub();
			CTR_TEST_CHECK(Failed(), "a hub autosave reports the conflict");
			EnterHub();
			CTR_TEST_CHECK(Failed(), "a retry cannot overwrite the restored card either");
		}
		CTR_TEST_CHECK(BothAdventuresOnDisk(), "both restored adventures survive");
		Boot();
		CTR_TEST_CHECK_EQ(Card()->profile.advProgress[OTHER_SLOT].characterID, 5, "the restored slot loads after restart");
	}

	CTR_TEST_SECTION("Restoring a quick state after an autosave");
	for (int cup = 0; cup <= 1; cup++)
	{
		RestoreCard();
		Boot();
		Play(PLAYED_SLOT);
		if (cup)
		{
			sdata->gameSave.progress.unlocks[MEMCARD_BIT_WORD(CUP)] |= MEMCARD_BIT_MASK(CUP);
			CTR_TEST_CHECK(Autosave_CupProgress(false), "a cup save is pending at capture");
		}

		// Copy the same two regions as the checkpoint, leaving the disk alone.
		static struct sData gameState;
		static u8 cardState[sizeof(s_nativeCard)];
		gameState = *sdata;
		memcpy(cardState, NativeMemcard_State(), NativeMemcard_StateSize());
		Run();
		sdata->advProgress.rewards[0] |= 0x40;
		EnterHub();
		CTR_TEST_CHECK(Saved(), "the newer Adventure is saved");

		*sdata = gameState;
		memcpy(NativeMemcard_State(), cardState, NativeMemcard_StateSize());
		if (cup)
		{
			Run();
			CTR_TEST_CHECK(Failed() && !Bit(sdata->gameSave.progress.unlocks, CUP_SAVED), "the restored cup write is guarded and rolled back");
		}
		sdata->advProgress.rewards[0] |= 0x80;
		EnterHub();
		CTR_TEST_CHECK(Failed(), "a hub after restoring the old Adventure reports a conflict");
		CTR_TEST_CHECK((OnDisk().profile.advProgress[PLAYED_SLOT].rewards[0] & 0xc0) == 0x40, "the newer progress survives");
	}
	RestoreCard();
	Boot();

	CTR_TEST_SECTION("Successive saves refresh the comparison");
	Play(PLAYED_SLOT);
	sdata->advProgress.rewards[0] |= 0x40;
	EnterHub();
	CTR_TEST_CHECK(Saved(), "the loaded card can be saved");
	CTR_TEST_CHECK(WinCup() && Saved(), "the cup sees the last successful hub write");
	Delete(OTHER_SLOT);
	sdata->advProgress.rewards[0] |= 0x80;
	EnterHub();
	CTR_TEST_CHECK(Saved() && !BothAdventuresOnDisk(), "a manual deletion updates the card for the next autosave");

	CTR_TEST_SECTION("A restore between staging and replacement");
	s_restoreAfterStage = true;
	CTR_TEST_CHECK(WinCup() && Failed() && !s_restoreAfterStage, "a late restore stops the write");
	CTR_TEST_CHECK(BothAdventuresOnDisk(), "the late restore survives");
	SelectProfile_StartCardSave();
	Run();
	CTR_TEST_CHECK(sdata->unk8008d964 && !BothAdventuresOnDisk(), "an explicit manual write can still replace the card");
	CTR_TEST_CHECK(WinCup() && Saved(), "autosave follows the manual write");
	RestoreCard();

	CTR_TEST_SECTION("Only the native trailer changes");
	Boot();
	s_backup[sizeof(s_backup) - 1] ^= 1;
	RestoreCard();
	CTR_TEST_CHECK(WinCup() && Failed(), "matching retail data cannot hide a changed trailer");
	s_backup[sizeof(s_backup) - 1] ^= 1;
	RestoreCard();
	CTR_TEST_CHECK(WinCup() && Saved(), "the original bytes allow a retry");

	CTR_TEST_SECTION("The card grows without changing its prefix");
	FILE *extra = fopen(NativeMemcard_PathFromDeviceName("bu00:BASCUS-94426-SLOTS", 0), "ab");
	if (!extra) { CtrTest_Bail("cannot extend the card"); }
	const int added = fputc(1, extra);
	if (fclose(extra) != 0 || added == EOF) { CtrTest_Bail("cannot extend the card"); }
	CTR_TEST_CHECK(WinCup() && Failed(), "an extra byte prevents replacement");
	Boot();
	CTR_TEST_CHECK(WinCup() && Failed(), "autosave preserves an unsupported longer card after reload");
	RestoreCard();
	Boot();

	CTR_TEST_SECTION("The loaded card becomes unreadable");
	s_openFails = true;
	CTR_TEST_CHECK(WinCup() && Failed(), "a failed comparison blocks the save");
	s_openFails = false;
	CTR_TEST_CHECK(WinCup() && Saved(), "the comparison can be retried");

	CTR_TEST_SECTION("The loaded card disappears");
	NativeMemcard_RemoveFile("bu00:BASCUS-94426-SLOTS");
	CTR_TEST_CHECK(WinCup() && Failed(), "autosave refuses to recreate a loaded file");
	CTR_TEST_CHECK(!NativeMemcard_FileExists("bu00:BASCUS-94426-SLOTS"), "the file remains absent");
	RestoreCard();
	Boot();

	CTR_TEST_SECTION("A folder that cannot be made");
	char parent[300];
	char folder[320];
	snprintf(parent, sizeof(parent), "%sparent", root);
	snprintf(folder, sizeof(folder), "%s/cards", parent);
	NativeMemcard_SetRoot(folder);
	Boot();
	CTR_TEST_CHECK(WinCup() && Failed() && !Bit(sdata->gameSave.progress.unlocks, CUP_SAVED), "a won cup is reported as not saved");
	SDL_CreateDirectory(parent);
	CTR_TEST_CHECK(WinCup() && Saved() && Bit(OnDisk().profile.gameSave.progress.unlocks, CUP_SAVED), "once it can, the next win saves it");

	CTR_TEST_SECTION("A card file that comes back while playing");
	NativeMemcard_SetRoot(root);
	char slots[] = "bu00:BASCUS-94426-SLOTS";
	NativeMemcard_RemoveFile(slots);
	Boot();
	NewCard();
	CTR_TEST_CHECK(!WinCup() && BothAdventuresOnDisk(), "is not replaced");

	NativeMemcard_RemoveFile(slots);
	Boot();
	sdata->autosave.noticeTicks = 0;
	sdata->gameSave.progress.unlocks[MEMCARD_BIT_WORD(CUP)] |= MEMCARD_BIT_MASK(CUP);
	CTR_TEST_CHECK(Autosave_CupProgress(false), "a won cup starts a new file");
	RestoreCard();
	Run();
	CTR_TEST_CHECK(Failed() && BothAdventuresOnDisk(), "one that is back before the write is not replaced either");
	CTR_TEST_CHECK(!Bit(sdata->gameSave.progress.unlocks, CUP_SAVED) && !WinCup(), "and the next win asks the player");
	SelectProfile_StartCardSave();
	Run();
	CTR_TEST_CHECK(sdata->unk8008d964 != 0 && !BothAdventuresOnDisk(), "who can still choose to replace it");

	NativeMemcard_RemoveRoot(root);
	return CtrTest_Summary();
}
