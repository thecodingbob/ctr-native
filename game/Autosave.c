#include <common.h>
#include "Autosave.h"

enum
{
	AUTOSAVE_NOTICE_TICKS = 60,
	AUTOSAVE_FADE_FINISHED = 0x1000,
};

static void Autosave_Finish(bool failed)
{
	sdata->autosave.writing = false;
	sdata->autosave.failed = failed;
	sdata->autosave.noticeTicks = AUTOSAVE_NOTICE_TICKS;
}

static void Autosave_Begin(enum AutosaveStart start, bool newArena)
{
	if (start == AUTOSAVE_SKIPPED)
	{
		return;
	}
	sdata->autosave.newArena = newArena;
	sdata->autosave.noticeTicks = 0;
	sdata->autosave.writing = true;
	if (start == AUTOSAVE_REFUSED)
	{
		Autosave_Finish(true);
	}
}

void Autosave_EnterHub(void)
{
	sdata->autosave.enteredHub = true;
}

bool Autosave_CupProgress(bool newArena)
{
	if (!g_config.autosave || sdata->autosave.writing)
	{
		return false;
	}
	const enum AutosaveStart start = SelectProfile_AutosaveCupProgress();
	Autosave_Begin(start, newArena);
	return start != AUTOSAVE_SKIPPED;
}

bool Autosave_IsWriting(void)
{
	return sdata->autosave.writing;
}

void Autosave_Update(struct GameTracker *gGT)
{
	if (sdata->autosave.writing)
	{
		const enum CardWriteStatus status = RefreshCard_WriteStatus();
		if (status != CARD_WRITE_PENDING)
		{
			Autosave_Finish(status == CARD_WRITE_FAILED);
		}
		return;
	}
	if (!sdata->autosave.enteredHub || sdata->Loading.stage != LOAD_IDLE || sdata->ptrActiveMenu != NULL)
	{
		return;
	}
	sdata->autosave.enteredHub = false;
	// Arcade podiums also use the hub map.
	const u32 adventureHub = ADVENTURE_MODE | ADVENTURE_ARENA;
	if (g_config.autosave && (gGT->gameMode1 & adventureHub) == adventureHub)
	{
		Autosave_Begin(SelectProfile_AutosaveAdventure(), false);
	}
}

void Autosave_DrawNotice(struct GameTracker *gGT)
{
	// After a skipped podium the flag stays on screen as the title backdrop.
	const bool atTitle = gGT->levelID == MAIN_MENU_LEVEL;
	if (sdata->autosave.noticeTicks == 0 || sdata->Loading.stage != LOAD_IDLE || (gGT->gameMode1 & PAUSE_ALL) != 0 ||
	    (!atTitle && (sdata->ptrActiveMenu != NULL || !RaceFlag_IsFullyOffScreen() ||
	                  gGT->pushBuffer_UI.fadeFromBlack_currentValue < AUTOSAVE_FADE_FINISHED)))
	{
		return;
	}
	sdata->autosave.noticeTicks--;
	const s16 x = atTitle ? 0xe0 : 0x108;
	const s16 y = (gGT->gameMode1 & ADVENTURE_MODE) != 0 ? 0x64 : 0x04;
	if (sdata->autosave.failed)
	{
		DecalFont_DrawLine((char *)LANG_GetString(LNG_EXPANDED_AUTOSAVE_FAILED), x, y, FONT_SMALL, JUSTIFY_CENTER | RED);
	}
	else
	{
		SelectProfile_DrawSaveCompleted(x, y);
	}
	if (sdata->autosave.newArena)
	{
		DecalFont_DrawLine((char *)LANG_GetString(LNG_EXPANDED_NEW_BATTLE_ARENA), x, y + 0x1c, FONT_SMALL, JUSTIFY_CENTER | ORANGE);
	}
}
