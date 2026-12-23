#include <common.h>
#include "Autosave.h"

enum
{
	AUTOSAVE_NOTICE_TICKS = 75,
	AUTOSAVE_FADE_FINISHED = 0x1000,
};

static struct
{
	bool enteredHub;
	bool writing;
	bool newArena;
	bool failed;
	int noticeTicks;
} s_autosave;

static void Autosave_Finish(bool failed)
{
	s_autosave.writing = false;
	s_autosave.failed = failed;
	s_autosave.noticeTicks = AUTOSAVE_NOTICE_TICKS;
}

static void Autosave_Begin(enum AutosaveStart start, bool newArena)
{
	if (start == AUTOSAVE_SKIPPED)
	{
		return;
	}
	s_autosave.newArena = newArena;
	s_autosave.noticeTicks = 0;
	s_autosave.writing = true;
	if (start == AUTOSAVE_REFUSED)
	{
		Autosave_Finish(true);
	}
}

void Autosave_EnterHub(void)
{
	s_autosave.enteredHub = true;
}

bool Autosave_CupProgress(bool newArena)
{
	if (!g_config.autosave || s_autosave.writing)
	{
		return false;
	}
	const enum AutosaveStart start = SelectProfile_AutosaveCupProgress();
	Autosave_Begin(start, newArena);
	return start != AUTOSAVE_SKIPPED;
}

bool Autosave_IsWriting(void)
{
	return s_autosave.writing;
}

void Autosave_Update(struct GameTracker *gGT)
{
	if (s_autosave.writing)
	{
		const enum CardWriteStatus status = RefreshCard_WriteStatus();
		if (status != CARD_WRITE_PENDING)
		{
			Autosave_Finish(status == CARD_WRITE_FAILED);
		}
		return;
	}
	if (!s_autosave.enteredHub || sdata->Loading.stage != LOAD_IDLE || sdata->ptrActiveMenu != NULL)
	{
		return;
	}
	s_autosave.enteredHub = false;
	// Arcade podiums also use the hub map.
	const u32 adventureHub = ADVENTURE_MODE | ADVENTURE_ARENA;
	if (g_config.autosave && (gGT->gameMode1 & adventureHub) == adventureHub)
	{
		Autosave_Begin(SelectProfile_AutosaveAdventure(), false);
	}
}

void Autosave_DrawNotice(struct GameTracker *gGT)
{
	if (s_autosave.noticeTicks == 0 || sdata->Loading.stage != LOAD_IDLE || !RaceFlag_IsFullyOffScreen() ||
	    gGT->pushBuffer_UI.fadeFromBlack_currentValue < AUTOSAVE_FADE_FINISHED)
	{
		return;
	}
	s_autosave.noticeTicks--;
	const int message = s_autosave.failed ? LNG_EXPANDED_AUTOSAVE_FAILED : LNG_EXPANDED_AUTOSAVE_DONE;
	UI_Feed_DrawRow(LANG_GetString(message), 0, s_autosave.failed ? RED : ORANGE);
	if (s_autosave.newArena)
	{
		UI_Feed_DrawRow(LANG_GetString(LNG_EXPANDED_NEW_BATTLE_ARENA), 1, ORANGE);
	}
}
