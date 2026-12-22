#include <platform/native_assets.h>
#include <platform/native_folder_dialog.h>
#include <platform/native_rom_library.h>

enum RomMenuPage { ROM_CLOSED, ROM_LIST, ROM_PICKER, ROM_WORKING, ROM_CONFIRM };
enum { ROM_ADD_ROW = NATIVE_DISC_IMAGE_COUNT, ROM_ROWS_PER_ITEM = 2 };

static struct
{
	enum RomMenuPage page;
	s16 row;
	s16 choice;
	struct FullScreenMenu_Scroll scroll;
	int message;
	char names[NATIVE_DISC_IMAGE_COUNT][NATIVE_DISC_IMAGE_PATH_MAX];
} s_romMenu;

static void RomMenu_Refresh(void)
{
	for (int id = 0; id < NATIVE_DISC_IMAGE_COUNT; id++)
	{
		const char *name = NativeRom_Filename(NativeRomLibrary_Get(id));
		char *label = s_romMenu.names[id];
		// Filenames are data, never font commands or controller glyphs.
		int n = 0;
		for (; *name; name++)
		{
			unsigned char c = *name;
			if ((c & 0xc0) == 0x80) { continue; }
			label[n++] = c >= ' ' && c <= '~' && !strchr("~@[^*", c) ? c : '?';
		}
		label[n] = '\0';
		while (n > 4 && DecalFont_GetLineWidth(label, FONT_SMALL) > FULLSCREEN_MENU_CONTENT_W - 3 * FULLSCREEN_MENU_ROW_PADDING)
		{
			memmove(label + 3, label + 4, n - 3);
			memcpy(label, "...", 3);
			n--;
		}
	}
}

static void RomMenu_DrawRow(const void *context, int row, int y, bool selected, uint32_t *ot)
{
	(void)context;
	(void)selected;
	int id = row / ROM_ROWS_PER_ITEM;
	if (row % ROM_ROWS_PER_ITEM == 0)
	{
		FullScreenMenu_DrawRowLabel(id == ROM_ADD_ROW ? LANG_GetString(LNG_EXPANDED_ROM_ADD) : NativeRom_Title(id), y, ot);
	}
	else if (id != ROM_ADD_ROW)
	{
		enum NativeRomStatus status = NativeRomLibrary_Get(id)->status;
		int color = status == NATIVE_ROM_MISSING ? GRAY : status == NATIVE_ROM_MISMATCH ? RED : WHITE;
		const char *name = status == NATIVE_ROM_MISSING ? LANG_GetString(LNG_EXPANDED_ROM_MISSING) : s_romMenu.names[id];
		DecalFont_DrawLineOT((char *)name, FULLSCREEN_MENU_LABEL_X + FULLSCREEN_MENU_ROW_PADDING, y, FONT_SMALL, color, ot);
	}
}

static void RomMenu_Draw(struct GameTracker *gGT, uint32_t *ot)
{
	const char *title = LANG_GetString(LNG_EXPANDED_CONFIG_ROMS);
	int message = s_romMenu.message;
	const char *above = NULL;
	if (s_romMenu.page == ROM_CONFIRM)
	{
		const char *labels[] = {LANG_GetString(LNG_CANCEL), LANG_GetString(LNG_EXPANDED_TRACKS_CONFIRM_IMPORT)};
		FullScreenMenu_DrawPrompt(LANG_GetString(LNG_EXPANDED_ROM_MISMATCH), ot);
		FullScreenMenu_DrawScreen(title, 0, &s_romMenu.scroll, len(labels), s_romMenu.choice,
		                          FullScreenMenu_DrawTextListRow, labels, gGT, ot);
		return;
	}
	if (s_romMenu.page == ROM_WORKING) { message = LNG_EXPANDED_ROM_WORKING; }
	else if (s_romMenu.row != ROM_ADD_ROW)
	{
		if (NativeRomLibrary_Get(s_romMenu.row)->status == NATIVE_ROM_MISMATCH) { message = LNG_EXPANDED_ROM_MISMATCH; }
		if (s_romMenu.row == NATIVE_DISC_IMAGE_BASE && NativeRomLibrary_RestartRequired())
		{
			if (message) { above = LANG_GetString(LNG_EXPANDED_ROM_RESTART); }
			else { message = LNG_EXPANDED_ROM_RESTART; }
		}
	}
	if (message) { FullScreenMenu_DrawPromptLines(LANG_GetString(message), above, ot); }
	FullScreenMenu_DrawGroupedScreen(title, ROM_ROWS_PER_ITEM, ROM_ADD_ROW + 1, s_romMenu.row, RomMenu_DrawRow, NULL, gGT, ot);
}

static void RomMenu_Poll(void)
{
	enum NativeRomImportResult result = NativeRomLibrary_Poll();
	s_romMenu.page = ROM_LIST;
	switch (result)
	{
	case ROM_IMPORT_WORKING:
		s_romMenu.page = ROM_WORKING;
		break;
	case ROM_IMPORT_CONFIRM_MISMATCH:
		s_romMenu.page = ROM_CONFIRM;
		s_romMenu.choice = 0;
		break;
	case ROM_IMPORT_ADDED:
	case ROM_IMPORT_ALREADY_PRESENT:
	case ROM_IMPORT_RESTART_REQUIRED:
	case ROM_IMPORT_MOUNT_FAILED:
		RomMenu_Refresh();
		if (result == ROM_IMPORT_MOUNT_FAILED) { s_romMenu.message = LNG_EXPANDED_ROM_MOUNT_FAILED; }
		else if (result == ROM_IMPORT_RESTART_REQUIRED) { s_romMenu.message = LNG_EXPANDED_ROM_RESTART; }
		else { s_romMenu.message = result == ROM_IMPORT_ADDED ? LNG_EXPANDED_ROM_ADDED : LNG_EXPANDED_ROM_EXISTS; }
		break;
	case ROM_IMPORT_UNKNOWN: s_romMenu.message = LNG_EXPANDED_ROM_UNKNOWN; break;
	case ROM_IMPORT_COLLISION: s_romMenu.message = LNG_EXPANDED_ROM_COLLISION; break;
	case ROM_IMPORT_CANCELLED: break;
	case ROM_IMPORT_IDLE:
	case ROM_IMPORT_WRONG_REGION:
	case ROM_IMPORT_IO_ERROR: s_romMenu.message = LNG_EXPANDED_ROM_ERROR; break;
	}
}

static void RomMenu_Update(struct GamepadBuffer *pad, struct GameTracker *gGT, uint32_t *ot)
{
	bool back = s_romMenu.page != ROM_PICKER && FullScreenMenu_Back(pad->buttonsTapped);
	switch (s_romMenu.page)
	{
	case ROM_LIST:
		if (back)
		{
			s_romMenu.page = ROM_CLOSED;
			return;
		}
		FullScreenMenu_NavScroll(pad, &s_romMenu.scroll, &s_romMenu.row, ROM_ADD_ROW + 1);
		if (s_romMenu.row != ROM_ADD_ROW) { s_romMenu.message = 0; }
		else if (FullScreenMenu_Confirm(pad->buttonsTapped))
		{
			s_romMenu.message = 0;
			if (NativeFileDialog_OpenRom()) { s_romMenu.page = ROM_PICKER; }
			else { s_romMenu.message = LNG_EXPANDED_ADVENTURE_DIALOG_FAILED; }
		}
		break;
	case ROM_PICKER:
	{
		enum NativeFolderDialogResult dialog = NativeFolderDialog_Result();
		if (dialog == NATIVE_FOLDER_DIALOG_PENDING) { break; }
		s_romMenu.page = ROM_LIST;
		if (dialog == NATIVE_FOLDER_DIALOG_SELECTED)
		{
			if (NativeRomImport_Begin(NativeAssets_GetAssetDir(), NativeFolderDialog_Path(), ROM_IMPORT_ANY))
			{
				s_romMenu.page = ROM_WORKING;
			}
			else { s_romMenu.message = LNG_EXPANDED_ROM_ERROR; }
		}
		else if (dialog == NATIVE_FOLDER_DIALOG_ERROR) { s_romMenu.message = LNG_EXPANDED_ADVENTURE_DIALOG_FAILED; }
		break;
	}
	case ROM_CONFIRM:
		FullScreenMenu_NavScroll(pad, &s_romMenu.scroll, &s_romMenu.choice, 2);
		if (back || FullScreenMenu_Confirm(pad->buttonsTapped))
		{
			if (!back && s_romMenu.choice) { NativeRomImport_Confirm(); }
			else { NativeRomImport_Cancel(); }
			s_romMenu.page = ROM_WORKING;
		}
		break;
	case ROM_WORKING:
		if (back) { NativeRomImport_Cancel(); }
		RomMenu_Poll();
		break;
	case ROM_CLOSED: return;
	}
	RomMenu_Draw(gGT, ot);
}
