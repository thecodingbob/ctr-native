/* A stand-alone loader queues the appended VRM and its preceding LEV
 * directly. Only associate global metadata with a single such track. */
static bool TrackSingle_Pair(const struct TrackOrigins *origins, const struct PatchMusicBytes *exe)
{
	if (origins->count != 1 || origins->items[0].vrmCount != 1 || !PatchMusic_ExeValid(exe)) { return false; }
	int vrm = origins->items[0].vrm[0];
	if (vrm <= UINT8_MAX || vrm > INT16_MAX) { return false; }
	const uint32_t fileArg = UINT32_C(0x24060000) | (uint32_t)vrm;
	const uint32_t queue = UINT32_C(0x0c00cb4c);
	for (size_t at = PATCH_MUSIC_EXE_HEADER; at + 40 <= exe->size; at += 4)
	{
		if (PatchAdvc_Word(exe, at) != fileArg || PatchAdvc_Word(exe, at + 4) != UINT32_C(0x24050003) ||
		    PatchAdvc_Word(exe, at + 8) != queue) { continue; }
		for (size_t next = at + 12; next <= at + 28; next += 4)
		{
			if (PatchAdvc_Word(exe, next) == fileArg - 1 && PatchAdvc_Word(exe, next + 4) == UINT32_C(0x24050002) &&
			    PatchAdvc_Word(exe, next + 8) == queue) { return true; }
		}
	}
	return false;
}

/* In standalone menus the circuit name and boss mode are adjacent
 * word-aligned labels. Keep the menu spelling only if the executable
 * also contains the name (its save screen can omit apostrophes). */
static void TrackSingle_Menu(struct TrackOrigins *origins, const struct PatchMusicBytes *code)
{
	static const char mode[] = "BOSS";
	if (!origins || origins->ambiguousTitle || code->size > PATCH_EXE_LIMIT) { return; }
	for (size_t at = 4; at + sizeof(mode) <= code->size; at += 4)
	{
		if (memcmp(code->data + at, mode, sizeof(mode))) { continue; }
		size_t end = at;
		while (end > at - 4 && !code->data[end - 1]) { end--; }
		size_t start = end;
		while (start && code->data[start - 1] >= 32 && code->data[start - 1] <= 126) { start--; }
		if (start % 4 || end <= start + 2 || end == at || end - start >= PATCH_NAME_BYTES ||
		    PatchMusic_TitleLength(code, start) != end - start) { continue; }
		if (origins->singleTitle[0] && strcmp(origins->singleTitle, (const char *)code->data + start))
		{
			origins->ambiguousTitle = true;
			return;
		}
		PatchMusic_CopyTitle(code, start, origins->singleTitle, sizeof(origins->singleTitle));
	}
}

static bool TrackSingle_Title(const struct TrackOrigins *origins, const struct PatchMusicBytes *exe, char *title, size_t capacity)
{
	const char *name = origins->singleTitle;
	if (!name[0] || origins->ambiguousTitle || strlen(name) >= capacity) { return false; }
	for (size_t at = PATCH_MUSIC_EXE_HEADER; at < exe->size; at += 4)
	{
		if (exe->data[at] != name[0]) { continue; }
		size_t pos = at;
		const char *p = name;
		while (*p && pos < exe->size)
		{
			if (*p == exe->data[pos]) { pos++; }
			else if (*p != '\'') { break; }
			p++;
		}
		if (!*p && pos < exe->size && !exe->data[pos])
		{
			SDL_strlcpy(title, name, capacity);
			return true;
		}
	}
	return false;
}

/* Ignore menu and boss songs. A single replaced circuit score is usable
 * only when both the sequence and the instrument bank changed together. */
static int TrackSingle_Music(const struct PatchMusic *music)
{
	if (!music->available || !PatchMusic_ExeValid(&music->exe) || !PatchMusic_ExeValid(&music->originalExe)) { return -1; }
	int match = -1;
	for (int i = 0; i < PATCH_TRACK_COUNT; i++)
	{
		unsigned bank = music->exe.data[PATCH_MUSIC_BANK_TABLE + i];
		unsigned song = music->exe.data[PATCH_MUSIC_SONG_TABLE + i];
		if (music->originalExe.data[PATCH_MUSIC_BANK_TABLE + i] != bank ||
		    music->originalExe.data[PATCH_MUSIC_SONG_TABLE + i] != song) { return -1; }
		const struct PatchHowl *a = &music->original, *b = &music->patched;
		size_t leftSize, rightSize;
		const unsigned char *left = PatchMusic_Song(a, song, &leftSize);
		const unsigned char *right = PatchMusic_Song(b, song, &rightSize);
		if (!left || !right) { return -1; }
		if ((leftSize == rightSize && !memcmp(left, right, leftSize)) ||
		    PatchMusic_SamePlayback(left, leftSize, right, rightSize)) { continue; }
		struct PatchBank original, patched;
		if (match >= 0 || !PatchMusic_Bank(a, bank, &original) || !PatchMusic_Bank(b, bank, &patched) ||
		    (original.size == patched.size && !memcmp(a->bytes.data + original.offset, b->bytes.data + patched.offset, original.size))) { return -1; }
		match = i;
	}
	return match;
}
