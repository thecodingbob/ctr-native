#ifndef CTR_NATIVE_CHARACTER_PATCH_VOICES_C
#define CTR_NATIVE_CHARACTER_PATCH_VOICES_C
/* Short racer voices a patch changed in its HOWL banks. Included by
 * native_content_import.c after the patch audio parser. */

enum { CHARACTER_FX_HEADER_BYTES = 8 };

static const unsigned char *CharacterShortVoices_Effect(const struct PatchHowl *howl, unsigned int effect)
{
	if (effect >= NativeBytes_ReadLE32(howl->bytes.data + 20)) { return NULL; }
	size_t offset = 40 + (size_t)howl->samples * 4 + (size_t)effect * CHARACTER_FX_HEADER_BYTES;
	return PatchMusic_Range(howl->offsets, offset, CHARACTER_FX_HEADER_BYTES) ? howl->bytes.data + offset : NULL;
}

/* The source retail ID, not the user-selected fallback, determines the two
   OtherFX records. Resolve samples through HOWL banks rather than offsets from
   the patched file's unrelated sample sizes. */
static const unsigned char *CharacterShortVoices_Sample(const struct PatchHowl *howl, unsigned int effect,
    const unsigned char **header, size_t *size)
{
	*header = CharacterShortVoices_Effect(howl, effect);
	if (!*header) { return NULL; }
	unsigned int id = NativeBytes_ReadLE16(*header + 4);
	for (unsigned int i = 0; i < howl->banks; i++)
	{
		struct PatchBank bank;
		if (PatchMusic_Bank(howl, i, &bank) && PatchMusic_InBank(howl, &bank, id))
		{
			return PatchMusic_Sample(howl, &bank, id, size);
		}
	}
	return NULL;
}

struct CharacterVoiceRange
{
	unsigned int first, count;
};

/* The embedded player passes first + (event % count) to its effect player.
   Read the DIVU divisor and the ADDIU in the jump's delay slot. */
static bool CharacterShortVoices_Range(const unsigned char *image, size_t size, struct CharacterVoiceRange *range)
{
	enum { DIVU = 27, MFHI = 16, JUMP = 2, ARGUMENT = 4, WINDOW = 8 * sizeof(uint32_t) };
	for (size_t at = 0; at + WINDOW <= size; at += sizeof(uint32_t))
	{
		const unsigned char *code = image + at;
		uint32_t divide = NativeBytes_ReadLE32(code + 8);
		if (!PatchAdvc_Special(divide, DIVU) || PatchAdvc_Rs(divide) != ARGUMENT) { continue; }
		uint32_t load = NativeBytes_ReadLE32(code), remainder = NativeBytes_ReadLE32(code + 20);
		uint32_t jump = NativeBytes_ReadLE32(code + 24), add = NativeBytes_ReadLE32(code + 28);
		if (PatchAdvc_Op(load) != ADVC_MIPS_ADDIU || PatchAdvc_Rs(load) || !PatchAdvc_Rt(load) ||
		    PatchAdvc_Rt(load) != PatchAdvc_Rt(divide) || !PatchAdvc_Special(remainder, MFHI) ||
		    !PatchAdvc_Rd(remainder) || PatchAdvc_Op(jump) != JUMP || PatchAdvc_Op(add) != ADVC_MIPS_ADDIU ||
		    PatchAdvc_Rs(add) != PatchAdvc_Rd(remainder) || PatchAdvc_Rt(add) != ARGUMENT ||
		    (int16_t)load <= 0 || (int16_t)add < 0) { continue; }
		*range = (struct CharacterVoiceRange){(uint16_t)add, (uint16_t)load};
		return true;
	}
	return false;
}

/* Require the entire referenced range to resolve to new samples in a
   single added bank. It may also contain shared retail effects. */
static bool CharacterShortVoices_Match(const struct PatchHowl *original, const struct PatchHowl *howl,
    struct CharacterVoiceRange range, struct PatchBank *bank)
{
	unsigned int effects = NativeBytes_ReadLE32(howl->bytes.data + 20);
	if (!range.count || range.first < NativeBytes_ReadLE32(original->bytes.data + 20) ||
	    range.first >= effects || range.count > effects - range.first) { return false; }
	const unsigned char *first = CharacterShortVoices_Effect(howl, range.first);
	if (!first) { return false; }
	for (unsigned int i = original->banks; i < howl->banks; i++)
	{
		struct PatchBank candidate;
		if (!PatchMusic_Bank(howl, i, &candidate) || candidate.count < range.count) { continue; }
		unsigned int matched = 0;
		while (matched < range.count)
		{
			unsigned int sample = NativeBytes_ReadLE16(first + matched * CHARACTER_FX_HEADER_BYTES + 4);
			if (sample < original->samples || !PatchMusic_InBank(howl, &candidate, sample)) { break; }
			matched++;
		}
		if (matched == range.count)
		{
			*bank = candidate;
			return true;
		}
	}
	return false;
}

struct CharacterVoiceSearch
{
	SDL_AtomicInt *cancel;
	const struct PatchHowl *original;
	struct CharacterVoiceRange range;
	struct PatchHowl howl;
	struct PatchBank bank;
};

static bool CharacterShortVoices_Visit(void *context, FILE *file, const char *name, uint32_t lba, uint32_t length)
{
	struct CharacterVoiceSearch *search = context;
	if (SDL_GetAtomicInt(search->cancel)) { return false; }
	(void)name;
	unsigned char sector[PATCH_DISC_DATA_BYTES];
	if (length < 40 || length > PATCH_HWL_LIMIT || !PatchDisc_Sector(file, lba, sector) || memcmp(sector, "HOWL", 4)) { return true; }
	unsigned char *data = PatchDisc_LoadExtent(file, lba, length, search->cancel);
	if (!data) { return false; }
	struct PatchHowl howl = {.bytes = {data, length}};
	struct PatchBank bank;
	if (PatchMusic_Howl(&howl) && CharacterShortVoices_Match(search->original, &howl, search->range, &bank))
	{
		if (search->howl.bytes.data)
		{
			/* Two matching files leave the source ambiguous. */
			SDL_free(howl.bytes.data);
			return false;
		}
		search->howl = howl;
		search->bank = bank;
	}
	else { SDL_free(howl.bytes.data); }
	return true;
}

/* OtherFX gives us an ordered range but no retail event names. Prefer
   the same variants for immediate boost/hurt and their first queued calls.
   Cycle shorter ranges and use spare variants for additional samples. */
static void CharacterShortVoices_Roles(unsigned int count, unsigned int *roles)
{
	static const unsigned char preferred[NATIVE_CHARACTER_XA_VOICES] = {
	    1, 3,  2, 3,  4, 5,  5, 5,  1, 3,  4, 5,  1, 5,  0, 4};
	unsigned int uses[NATIVE_CHARACTER_XA_VOICES] = {0};
	for (unsigned int i = 0; i < NATIVE_CHARACTER_XA_VOICES; i++)
	{
		roles[i] = preferred[i] % count;
		uses[roles[i]]++;
	}
	unsigned int next = 0;
	for (unsigned int i = NATIVE_CHARACTER_XA_VOICES; i-- > 0;)
	{
		if (i < 2 * NATIVE_CHARACTER_SHORT_VOICES && i % 2 == 0) { continue; }
		if (uses[roles[i]] < 2) { continue; }
		while (next < count && uses[next]) { next++; }
		if (next == count) { break; }
		uses[roles[i]]--;
		roles[i] = next++;
	}
}

static bool CharacterShortVoices_Alternate(struct NativeCharacterMetadata *entry, const struct PatchHowl *howl,
    const struct PatchBank *bank, struct CharacterVoiceRange range)
{
	unsigned int roles[NATIVE_CHARACTER_XA_VOICES];
	CharacterShortVoices_Roles(range.count, roles);
	char directory[NATIVE_CHARACTER_PATH_BYTES];
	if (!CharacterImport_Path(directory, entry->directory, "audio") || !SDL_CreateDirectory(directory)) { return false; }
	for (unsigned int i = 0; i < range.count; i++)
	{
		size_t size = 0;
		const unsigned char *header = CharacterShortVoices_Effect(howl, range.first + i);
		if (!header) { return false; }
		const unsigned char *sample = PatchMusic_Sample(howl, bank, NativeBytes_ReadLE16(header + 4), &size);
		if (!sample) { return false; }
		char name[32], path[NATIVE_CHARACTER_PATH_BYTES];
		SDL_snprintf(name, sizeof(name), "voice-%u.sfx", i);
		for (int role = 0; role < NATIVE_CHARACTER_SHORT_VOICES; role++)
		{
			if (roles[2 * role] == i)
			{
				SDL_snprintf(name, sizeof(name), "%s.sfx", NativeCharacterLibrary_VoiceKey(role, false));
				break;
			}
		}
		if (!CharacterImport_Path(path, directory, name) || !CharacterImport_Write(path, header, CHARACTER_FX_HEADER_BYTES, sample, size)) { return false; }
		for (int role = 0; role < NATIVE_CHARACTER_SHORT_VOICES; role++)
		{
			if (roles[2 * role] == i) { SDL_strlcpy(entry->shortVoices[role], path, sizeof(entry->shortVoices[role])); }
		}
		for (int role = 0; role < NATIVE_CHARACTER_XA_VOICES; role++)
		{
			if (roles[role] == i) { SDL_strlcpy(entry->xaVoices[role], path, sizeof(entry->xaVoices[role])); }
		}
	}
	return true;
}

static enum ExpandedLngString CharacterShortVoices_Embedded(struct NativeCharacterImport *batch, size_t index,
    const unsigned char *image, size_t size, const struct PatchMusic *music, FILE *file, SDL_AtomicInt *cancel)
{
	struct CharacterVoiceSearch search = {.cancel = cancel, .original = &music->original};
	if (!music->available || !CharacterShortVoices_Range(image, size, &search.range) ||
	    search.range.count > NATIVE_CHARACTER_XA_VOICES) { return LNG_RESULT_OK; }
	bool complete = PatchDisc_Walk(file, "", NULL, NULL, CharacterShortVoices_Visit, &search);
	bool ok = !complete || !search.howl.bytes.data ||
	          (CharacterShortVoices_Alternate(&batch->items[index].candidate.metadata, &search.howl, &search.bank, search.range) &&
	           NativeCharacterImport_SetVoices(batch, index, NATIVE_CHARACTER_SOURCE_CUSTOM, true));
	SDL_free(search.howl.bytes.data);
	return ok ? LNG_RESULT_OK : LNG_EXPANDED_IMPORT_COPY_FAILED;
}

static enum ExpandedLngString CharacterShortVoices_Collect(struct NativeCharacterImport *characters,
    const struct PatchMusic *music, SDL_AtomicInt *cancel)
{
	enum { CHARACTER_FIRST_SHORT_FX = 28, CHARACTER_SECOND_SHORT_FX = 44 };
	if (!music->available) { return LNG_RESULT_OK; }
	for (size_t i = 0; i < NativeCharacterImport_Count(characters); i++)
	{
		const struct NativeCharacterImportCandidate *candidate = NativeCharacterImport_Get(characters, i);
		int id = candidate->sourceID;
		for (int voice = 0; voice < NATIVE_CHARACTER_SHORT_VOICES; voice++)
		{
			if (SDL_GetAtomicInt(cancel)) { return LNG_EXPANDED_PATCH_CANCELLED; }
			unsigned int effect = (unsigned int)(CHARACTER_FIRST_SHORT_FX + id + voice * (CHARACTER_SECOND_SHORT_FX - CHARACTER_FIRST_SHORT_FX));
			const unsigned char *oldHeader = NULL, *newHeader = NULL;
			size_t oldSize = 0, newSize = 0;
			const unsigned char *oldSample = CharacterShortVoices_Sample(&music->original, effect, &oldHeader, &oldSize);
			const unsigned char *newSample = CharacterShortVoices_Sample(&music->patched, effect, &newHeader, &newSize);
			if (oldSample == NULL || newSample == NULL) { continue; }
			if (oldSize == newSize && memcmp(oldHeader, newHeader, CHARACTER_FX_HEADER_BYTES) == 0 && memcmp(oldSample, newSample, oldSize) == 0) { continue; }
			if (!NativeCharacterImport_SetShortVoice(characters, i, voice, newHeader, newSample, newSize))
			{
				return LNG_EXPANDED_IMPORT_COPY_FAILED;
			}
		}
	}
	return LNG_RESULT_OK;
}

#endif
