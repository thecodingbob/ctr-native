/* Relative model bundles in supplemental disc binaries. A run of VRAM
   uploads precedes the pixels, in reverse address order. Normalize it to
   the same CTV1 rectangles as the appended entry reader. */
enum { EMBEDDED_UPLOAD_BYTES = 12, EMBEDDED_MIN_UPLOADS = 2, EMBEDDED_HEADER = MEMORY_PACK_HEADERS + 4 };

static size_t Embedded_UploadBytes(const unsigned char *upload)
{
	unsigned int width = NativeBytes_ReadLE16(upload + 4), height = NativeBytes_ReadLE16(upload + 6);
	if (NativeBytes_ReadLE16(upload) + width > TEXTURE_VRAM_WIDTH ||
	    NativeBytes_ReadLE16(upload + 2) + height > TEXTURE_VRAM_HEIGHT) { return 0; }
	return width * height * 2;
}

static bool Embedded_Textures(const unsigned char *image, size_t limit, struct TextureSet *set)
{
	for (size_t end = EMBEDDED_MIN_UPLOADS * EMBEDDED_UPLOAD_BYTES; end <= limit; end += MEMORY_PACK_ALIGNMENT)
	{
		const unsigned char *last = image + end - EMBEDDED_UPLOAD_BYTES;
		uint32_t address = NativeBytes_ReadLE32(last + 8);
		/* The lowest upload points to the byte after the table in a
		   page-aligned RAM image. No particular load address is required. */
		if (address < end || (address - end) % PATCH_DISC_DATA_BYTES != 0) { continue; }
		size_t start = end, bytes = 0;
		while (start >= EMBEDDED_UPLOAD_BYTES)
		{
			const unsigned char *upload = image + start - EMBEDDED_UPLOAD_BYTES;
			size_t length = Embedded_UploadBytes(upload);
			if (!length || NativeBytes_ReadLE32(upload + 8) - address != bytes || length > limit - end - bytes) { break; }
			start -= EMBEDDED_UPLOAD_BYTES;
			bytes += length;
		}
		size_t count = (end - start) / EMBEDDED_UPLOAD_BYTES;
		if (count < EMBEDDED_MIN_UPLOADS) { continue; }
		size_t pixels = TEXTURE_SET_HEADER_BYTES + count * TEXTURE_SET_RECORD_BYTES;
		set->size = pixels + bytes;
		set->bytes = SDL_malloc(set->size);
		if (!set->bytes) { return false; }
		NativeBytes_WriteLE32(set->bytes, TEXTURE_SET_MAGIC);
		NativeBytes_WriteLE32(set->bytes + 4, (uint32_t)count);
		for (size_t i = 0; i < count; i++)
		{
			const unsigned char *upload = image + start + i * EMBEDDED_UPLOAD_BYTES;
			unsigned char *record = set->bytes + TEXTURE_SET_HEADER_BYTES + i * TEXTURE_SET_RECORD_BYTES;
			memcpy(record, upload, 8);
			NativeBytes_WriteLE32(record + 8, (uint32_t)pixels + NativeBytes_ReadLE32(upload + 8) - address);
			NativeBytes_WriteLE32(record + 12, (uint32_t)Embedded_UploadBytes(upload));
		}
		memcpy(set->bytes + pixels, image + end, bytes);
		return true;
	}
	return false;
}

static bool Embedded_Portrait(const struct TextureSet *set, const char *folder)
{
	for (size_t i = 1; i < TextureSet_Count(set); i++)
	{
		unsigned int tile[4], colors[4];
		const unsigned char *pixels, *palette;
		if (!TextureSet_Record(set, i - 1, tile, &pixels) || !TextureSet_Record(set, i, colors, &palette) ||
		    tile[3] != NATIVE_CHARACTER_ICON_HEIGHT || colors[3] != 1) { continue; }
		bool wide = colors[2] == NATIVE_VRAM_EXTENSION_WIDE_WORDS;
		if ((!wide && colors[2] != NATIVE_VRAM_EXTENSION_PALETTE_WORDS) ||
		    tile[2] * (wide ? 2 : TEXTURE_TEXELS_PER_WORD) != NATIVE_CHARACTER_ICON_WIDTH) { continue; }
		return Embedded_WritePortrait(folder, pixels, tile[2] * tile[3] * 2, palette, colors[2] * 2);
	}
	return true;
}

struct EmbeddedModels
{
	size_t base, racer, end;
	bool pose;
};

static bool Embedded_FindModels(const unsigned char *image, size_t size, struct EmbeddedModels *models)
{
	for (size_t at = 0; at + EMBEDDED_HEADER + MEMORY_PACK_HEADER_BYTES <= size; at += MEMORY_PACK_ALIGNMENT)
	{
		uint32_t header = NativeBytes_ReadLE32(image + at + MEMORY_PACK_HEADERS);
		if (header < EMBEDDED_HEADER || header - EMBEDDED_HEADER > at) { continue; }
		uint32_t relative = header - EMBEDDED_HEADER;
		if (!MemoryPack_ModelAt(image, size, at, relative)) { continue; }
		const char *name = (const char *)image + at;
		const char *draw = name + EMBEDDED_HEADER;
		if (SDL_strcasestr(name, "_npc") || !memchr(draw, 0, MEMORY_PACK_NAME_BYTES) ||
		    CharacterAppended_HeaderDetail(draw) != NATIVE_CHARACTER_MODEL_HI) { continue; }
		size_t base = at - relative;
		bool pose = relative >= EMBEDDED_HEADER && MemoryPack_ModelAt(image, at, base, 0) &&
		            SDL_strcasestr((const char *)image + base, "_npc") != NULL;
		if (relative && !pose) { continue; }
		/* A following code section can start after a long zero-filled gap.
		   Keep the last complete word, including its alignment bytes. */
		size_t end = size, zeros = 0;
		for (size_t i = at + EMBEDDED_HEADER; i < size; i++)
		{
			zeros = image[i] ? 0 : zeros + 1;
			if (zeros == PATCH_DISC_DATA_BYTES)
			{
				end = (i + MEMORY_PACK_ALIGNMENT - zeros) & ~(size_t)(MEMORY_PACK_ALIGNMENT - 1);
				break;
			}
		}
		if (end < at + EMBEDDED_HEADER + MEMORY_PACK_HEADER_BYTES) { continue; }
		*models = (struct EmbeddedModels){base, at, end, pose};
		return true;
	}
	return false;
}

static bool Embedded_Model(const unsigned char *image, const struct EmbeddedModels *span, const char *models, bool pose)
{
	size_t bytes = 0;
	size_t start = pose ? span->base : span->racer;
	size_t end = pose ? span->racer : span->end;
	unsigned char *model = MemoryPack_ModelFile(image + start, end - start, (uint32_t)(start - span->base), &bytes);
	char path[PATCH_PATH_BYTES];
	if (!model || !NativeCharacterModel_Validate(model, bytes))
	{
		SDL_free(model);
		return pose;
	}
	bool ok = (!pose || NativeCharacterModel_MarkPodiumPose(model, bytes)) &&
	          ContentImport_Path(path, models, pose ? CHARACTER_IMPORT_PODIUM_FILE : "hi.ctr") && SDL_SaveFile(path, model, bytes);
	SDL_free(model);
	return ok;
}

static enum ExpandedLngString Embedded_Extract(struct NativeCharacterImport *batch, const char *work,
    const unsigned char *image, const struct EmbeddedModels *span, const struct TextureSet *set, SDL_AtomicInt *cancel)
{
	const char *name = (const char *)image + span->racer;
	char label[NATIVE_CHARACTER_MODEL_NAME_BYTES], folder[PATCH_PATH_BYTES], models[PATCH_PATH_BYTES], leaf[64];
	SDL_strlcpy(label, name, sizeof(label));
	label[0] = (char)SDL_toupper(label[0]);
	SDL_snprintf(leaf, sizeof(leaf), "embedded-%u", (unsigned int)batch->count);
	if (!ContentImport_Path(folder, work, leaf) || !ContentImport_Path(models, folder, "models") ||
	    !SDL_CreateDirectory(models) || !Embedded_Model(image, span, models, false) ||
	    (span->pose && !Embedded_Model(image, span, models, true)) || !Embedded_Portrait(set, folder))
	{
		return LNG_EXPANDED_PATCH_EXTRACT_EXTRA_FAILED;
	}
	size_t index = batch->count;
	enum ExpandedLngString error = MemoryPack_AddPackage(batch, work, folder, name, label, cancel);
	if (error != LNG_RESULT_OK) { return error; }
	struct NativeCharacterMetadata *metadata = &batch->items[index].candidate.metadata;
	struct TextureSources sources = {0};
	sources.patched = TextureSources_Load(work, "patched/packs/shared.vrm", &sources.patchedSize);
	bool packed = TexturePlan_Pack(metadata, &sources, TEXTURE_NO_ENTRY, set);
	TextureSources_Free(&sources);
	return packed && CharacterImport_ContentIdentity(metadata, metadata->identity) &&
	       NativeCharacterLibrary_WriteImportManifest(metadata) ? LNG_RESULT_OK : LNG_EXPANDED_IMPORT_COPY_FAILED;
}

struct EmbeddedSearch
{
	struct NativeCharacterImport *batch;
	const char *work;
	const struct PatchMusic *music;
	SDL_AtomicInt *cancel;
	enum ExpandedLngString error;
};

static bool Embedded_Visit(void *context, FILE *file, const char *name, uint32_t lba, uint32_t length)
{
	struct EmbeddedSearch *search = context;
	if (SDL_GetAtomicInt(search->cancel) || search->batch->count >= search->batch->capacity) { return false; }
	const char *extension = strrchr(name, '.');
	if (!extension || SDL_strcasecmp(extension, ".BIN;1") || length > PATCH_EXE_LIMIT) { return true; }
	unsigned char *image = PatchDisc_LoadExtent(file, lba, length, search->cancel);
	struct EmbeddedModels span;
	struct TextureSet set = {0};
	if (image && Embedded_FindModels(image, length, &span) && Embedded_Textures(image, span.base, &set))
	{
		size_t index = search->batch->count;
		search->error = Embedded_Extract(search->batch, search->work, image, &span, &set, search->cancel);
		if (search->error == LNG_RESULT_OK)
		{
			search->error = CharacterShortVoices_Embedded(search->batch, index, image, span.base, search->music,
			    file, search->cancel);
		}
	}
	SDL_free(set.bytes);
	SDL_free(image);
	return search->error == LNG_RESULT_OK;
}

static enum ExpandedLngString Embedded_Discover(struct NativeCharacterImport *batch, const char *work,
    const struct PatchMusic *music, SDL_AtomicInt *cancel)
{
	char disc[PATCH_PATH_BYTES];
	if (!ContentImport_Path(disc, work, "patched.bin")) { return LNG_EXPANDED_IMPORT_PATH_TOO_LONG; }
	struct EmbeddedSearch search = {batch, work, music, cancel, LNG_RESULT_OK};
	FILE *file = fopen(disc, "rb");
	if (file)
	{
		PatchDisc_Walk(file, "", NULL, NULL, Embedded_Visit, &search);
		fclose(file);
	}
	return SDL_GetAtomicInt(cancel) ? LNG_EXPANDED_PATCH_CANCELLED : search.error;
}
