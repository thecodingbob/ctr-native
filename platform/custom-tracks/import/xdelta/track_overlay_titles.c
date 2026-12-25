/* Pair the two file selections of a supplemental level loader with the
   language overrides in its menu. The overlays can be separate files. */
struct TrackOverlaySearch
{
	struct TrackOrigins *origins;
	SDL_AtomicInt *cancel;
};

static bool TrackOverlay_HasVrm(const struct TrackOrigins *origins, int vrm)
{
	for (int i = 0; i < origins->count; i++)
	{
		const struct TrackOrigin *origin = &origins->items[i];
		for (int j = 0; j < origin->vrmCount; j++)
		{
			if (origin->vrm[j] == vrm) { return true; }
		}
	}
	return false;
}

/* bne selection,one,+2; li a2,first; li a2,second. The same branch
   selects the geometry just before the textures. */
static bool TrackOverlay_Choice(const struct PatchMusicBytes *code, size_t at, int files[TRACK_OVERLAY_CHOICES])
{
	enum { BNE = 5, FILE_ARG = 6 };
	uint32_t branch = PatchAdvc_Word(code, at);
	if (PatchAdvc_Op(branch) != BNE || (int16_t)branch != 2) { return false; }
	for (int i = 0; i < TRACK_OVERLAY_CHOICES; i++)
	{
		uint32_t load = PatchAdvc_Word(code, at + 4 + i * 4);
		if (PatchAdvc_Op(load) != ADVC_MIPS_ADDIU || PatchAdvc_Rs(load) || PatchAdvc_Rt(load) != FILE_ARG) { return false; }
		files[i] = (uint16_t)load;
	}
	return files[0] != files[1];
}

static void TrackOverlay_Files(struct TrackOrigins *origins, const struct PatchMusicBytes *code)
{
	enum { WINDOW = 64 };
	for (size_t at = 0; at + 12 <= code->size; at += 4)
	{
		int lev[TRACK_OVERLAY_CHOICES], vrm[TRACK_OVERLAY_CHOICES];
		if (!TrackOverlay_Choice(code, at, lev)) { continue; }
		for (size_t next = at + 12; next <= at + WINDOW && next + 12 <= code->size; next += 4)
		{
			if (PatchAdvc_Word(code, next) != PatchAdvc_Word(code, at) || !TrackOverlay_Choice(code, next, vrm)) { continue; }
			if (vrm[0] == lev[0] + 1 && vrm[1] == lev[1] + 1 &&
			    TrackOverlay_HasVrm(origins, vrm[0]) && TrackOverlay_HasVrm(origins, vrm[1]))
			{
				memcpy(origins->overlay.vrm, vrm, sizeof(vrm));
				return;
			}
		}
	}
}

/* NTSC-U level metadata: load the title key, then store a string
   pointer in the language table. Overlay bases are 64 KiB aligned. */
static void TrackOverlay_Labels(struct TrackOverlayTitles *menu, const struct PatchMusicBytes *code)
{
	enum { TITLE_KEY = 0x30e8, LEVEL_STRIDE = 0x18, STORE = 43, ALIGNMENT = 0x10000 };
	for (size_t at = 0; at + 4 <= code->size; at += 4)
	{
		uint32_t load = PatchAdvc_Word(code, at);
		if (PatchAdvc_Op(load) != ADVC_MIPS_LW) { continue; }
		int field = (int16_t)load - TITLE_KEY;
		if (field < 0 || field % LEVEL_STRIDE || field / LEVEL_STRIDE >= TRACK_OVERLAY_CHOICES) { continue; }
		for (size_t next = at + 4; next <= at + ADVC_WINDOW * 4 && next + 8 <= code->size; next += 4)
		{
			uint32_t address, store = PatchAdvc_Word(code, next + 4);
			if (PatchAdvc_Op(store) != STORE || (int16_t)store || PatchAdvc_Rt(store) != PatchAdvc_Rt(PatchAdvc_Word(code, next)) ||
			    !PatchAdvc_Split(code, next, next, &address) || address >> 24 != 0x80) { continue; }
			char *title = menu->title[field / LEVEL_STRIDE];
			for (size_t offset = address % ALIGNMENT; offset < code->size; offset += ALIGNMENT)
			{
				if ((!offset || !code->data[offset - 1]) && PatchMusic_TitleLength(code, offset) > 2 &&
				    PatchMusic_CopyTitle(code, offset, title, PATCH_NAME_BYTES)) { break; }
			}
			break;
		}
	}
}

static bool TrackOverlay_Visit(void *context, FILE *file, const char *name, uint32_t lba, uint32_t size)
{
	struct TrackOverlaySearch *search = context;
	if (SDL_GetAtomicInt(search->cancel)) { return false; }
	const char *extension = strrchr(name, '.');
	if (!extension || SDL_strcasecmp(extension, ".BIN;1") || !size || size > PATCH_EXE_LIMIT) { return true; }
	struct PatchMusicBytes code = {PatchDisc_LoadExtent(file, lba, size, search->cancel), size};
	if (code.data)
	{
		TrackOverlay_Files(search->origins, &code);
		TrackOverlay_Labels(&search->origins->overlay, &code);
		SDL_free(code.data);
	}
	return true;
}

static void TrackOverlay_Open(struct TrackOrigins *origins, const char *disc, SDL_AtomicInt *cancel)
{
	if (!origins->hasCompressed) { return; }
	FILE *file = fopen(disc, "rb");
	if (!file) { return; }
	struct TrackOverlaySearch search = {origins, cancel};
	PatchDisc_Walk(file, "", NULL, NULL, TrackOverlay_Visit, &search);
	fclose(file);
}

static int TrackOverlay_Slot(const struct TrackOverlayTitles *menu, int vrm)
{
	if (!menu || vrm <= 0) { return -1; }
	for (int slot = 0; slot < TRACK_OVERLAY_CHOICES; slot++)
	{
		if (menu->vrm[slot] == vrm && menu->title[slot][0]) { return slot; }
	}
	return -1;
}
