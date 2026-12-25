/* Linked MP29 packs put a mip resource array immediately before a sorted
   array of (layout address, image ID, palette ID, flags, UVs) records.
   Both arrays point into the following model pack. */
enum
{
	LINK_RESOURCE_BYTES = 56,
	LINK_MIP_LEVELS = 4,
	LINK_BINDING_BYTES = 20,
	LINK_ICON_HEADER = 20,
	LINK_TILE = 32,
	LINK_COLUMNS = TEXTURE_PAGE_TEXELS / LINK_TILE,
	LINK_PAGE_TILES = LINK_COLUMNS * LINK_COLUMNS,
	LINK_RESOURCE_LIMIT = TEXTURE_VRAM_HEIGHT - TEXTURE_PAGE_TEXELS
};

struct LinkedPack
{
	const unsigned char *resources, *bindings, *data;
	size_t resourceCount, bindingCount, size;
};

static bool Linked_ResourceAt(const unsigned char *record, size_t size)
{
	uint32_t levels = NativeBytes_ReadLE32(record + 4);
	uint32_t offset = NativeBytes_ReadLE32(record + 12) - MEMORY_PACK_BASE;
	unsigned int width = NativeBytes_ReadLE16(record + 8), height = NativeBytes_ReadLE16(record + 10);
	return levels && levels <= LINK_MIP_LEVELS && width && height &&
	       width <= TEXTURE_VRAM_WIDTH && height <= TEXTURE_VRAM_HEIGHT &&
	       offset <= size && width * height * 2 <= size - offset;
}

static bool Linked_Find(struct LinkedPack *pack, const unsigned char *tables, size_t size)
{
	if (pack->size < TEXTURE_LAYOUT_BYTES || !MemoryPack_IsPack(tables, size)) { return false; }
	for (size_t at = MEMORY_PACK_FIRST_MODEL; at + LINK_RESOURCE_BYTES <= size; at += MEMORY_PACK_ALIGNMENT)
	{
		if (!Linked_ResourceAt(tables + at, pack->size) ||
		    (at >= MEMORY_PACK_FIRST_MODEL + LINK_RESOURCE_BYTES && Linked_ResourceAt(tables + at - LINK_RESOURCE_BYTES, pack->size))) { continue; }
		size_t end = at;
		while (end + LINK_RESOURCE_BYTES <= size && Linked_ResourceAt(tables + end, pack->size)) { end += LINK_RESOURCE_BYTES; }
		size_t count = (end - at) / LINK_RESOURCE_BYTES;
		if (count < 2 || count > LINK_RESOURCE_LIMIT) { continue; }
		size_t first = end;
		uint32_t previous = 0;
		while (end + LINK_BINDING_BYTES <= size)
		{
			const unsigned char *binding = tables + end;
			uint32_t offset = NativeBytes_ReadLE32(binding) - MEMORY_PACK_BASE;
			if (offset <= previous || offset > pack->size - TEXTURE_LAYOUT_BYTES ||
			    NativeBytes_ReadLE16(binding + 4) >= count || NativeBytes_ReadLE16(binding + 6) >= count) { break; }
			previous = offset;
			end += LINK_BINDING_BYTES;
		}
		if (end - first < 2 * LINK_BINDING_BYTES) { continue; }
		pack->resources = tables + at;
		pack->resourceCount = count;
		pack->bindings = tables + first;
		pack->bindingCount = (end - first) / LINK_BINDING_BYTES;
		return true;
	}
	return false;
}

/* First mip level, width in VRAM words. */
static const unsigned char *Linked_Resource(const struct LinkedPack *pack, unsigned int id, unsigned int *width, unsigned int *height)
{
	if (id >= pack->resourceCount) { return NULL; }
	const unsigned char *record = pack->resources + id * LINK_RESOURCE_BYTES;
	if (!Linked_ResourceAt(record, pack->size)) { return NULL; }
	*width = NativeBytes_ReadLE16(record + 8);
	*height = NativeBytes_ReadLE16(record + 10);
	return pack->data + (NativeBytes_ReadLE32(record + 12) - MEMORY_PACK_BASE);
}

static const unsigned char *Linked_Palette(const struct LinkedPack *pack, unsigned int id)
{
	unsigned int width, height;
	const unsigned char *pixels = Linked_Resource(pack, id, &width, &height);
	return pixels && width == NATIVE_VRAM_EXTENSION_PALETTE_WORDS && height == 1 ? pixels : NULL;
}

struct LinkedPortrait
{
	const unsigned char *pixels, *palette;
};

static bool Linked_Portrait(const struct LinkedPack *pack, const char *name, struct LinkedPortrait *portrait)
{
	for (size_t i = 0; i < pack->bindingCount; i++)
	{
		const unsigned char *binding = pack->bindings + i * LINK_BINDING_BYTES;
		uint32_t target = NativeBytes_ReadLE32(binding) - MEMORY_PACK_BASE;
		if (target < LINK_ICON_HEADER || memcmp(pack->data + target - LINK_ICON_HEADER, name, strlen(name) + 1)) { continue; }
		unsigned int width, height;
		portrait->pixels = Linked_Resource(pack, NativeBytes_ReadLE16(binding + 4), &width, &height);
		portrait->palette = Linked_Palette(pack, NativeBytes_ReadLE16(binding + 6));
		if (portrait->pixels && portrait->palette && width * TEXTURE_TEXELS_PER_WORD == NATIVE_CHARACTER_ICON_WIDTH &&
		    height == NATIVE_CHARACTER_ICON_HEIGHT) { return true; }
	}
	return false;
}

/* Give each image a temporary 32x32 tile and each CLUT a separate row.
   The normal packer then crops and relocates only the referenced texels. */
static bool Linked_Bind(const struct LinkedPack *pack, const unsigned char *binding, struct ModelLayout *layout, struct TextureCanvas *canvas)
{
	unsigned int image = NativeBytes_ReadLE16(binding + 4), clut = NativeBytes_ReadLE16(binding + 6), width, height;
	const unsigned char *pixels = Linked_Resource(pack, image, &width, &height);
	const unsigned char *palette = Linked_Palette(pack, clut);
	if (!pixels || !palette || width * TEXTURE_TEXELS_PER_WORD > LINK_TILE || height > LINK_TILE ||
	    layout->right >= width * TEXTURE_TEXELS_PER_WORD || layout->bottom >= height) { return false; }
	unsigned int x = image % LINK_COLUMNS * LINK_TILE, y = image % LINK_PAGE_TILES / LINK_COLUMNS * LINK_TILE;
	layout->page = image / LINK_PAGE_TILES;
	layout->clut = (TEXTURE_PAGE_TEXELS + clut) << TEXTURE_CLUT_Y_SHIFT;
	TextureCanvas_Put(canvas, ModelLayout_PageX(layout) + x / TEXTURE_TEXELS_PER_WORD, y, width, height, pixels);
	TextureCanvas_Put(canvas, 0, ModelLayout_ClutY(layout), NATIVE_VRAM_EXTENSION_PALETTE_WORDS, 1, palette);
	for (int i = 0; i < 4; i++)
	{
		layout->u[i] += x;
		layout->v[i] += y;
	}
	layout->left += x;
	layout->right += x;
	layout->top += y;
	layout->bottom += y;
	layout->packed = true;
	return true;
}

static int Linked_CompareTarget(const void *key, const void *record)
{
	uint32_t target = *(const uint32_t *)key, address = NativeBytes_ReadLE32(record);
	return (target > address) - (target < address);
}

static bool Linked_Textures(const struct LinkedPack *pack, struct TexturePlan *plan, struct TextureModels *models,
    const size_t *starts, struct TextureCanvas *canvas, const char *path)
{
	if (!TexturePlan_Collect(plan, models) || !plan->layoutCount) { return false; }
	for (size_t i = 0; i < plan->layoutCount; i++)
	{
		struct ModelLayout *layout = &plan->layouts[i];
		uint32_t target = (uint32_t)(MEMORY_PACK_BASE + starts[layout->model] + layout->offset - sizeof(uint32_t));
		const unsigned char *binding = bsearch(&target, pack->bindings,
		    pack->bindingCount, LINK_BINDING_BYTES, Linked_CompareTarget);
		if (!binding || !Linked_Bind(pack, binding, layout, canvas)) { return false; }
	}
	return TexturePlan_Build(plan) && TexturePlan_Commit(plan, models, canvas, path);
}

static bool Linked_Models(const struct LinkedPack *pack, const size_t *starts, unsigned int count, const char *folder)
{
	char directory[PATCH_PATH_BYTES], path[PATCH_PATH_BYTES];
	if (!ContentImport_Path(directory, folder, "models") || !SDL_CreateDirectory(directory) ||
	    !ContentImport_Path(path, folder, NATIVE_CHARACTER_TEXTURES_FILE)) { return false; }
	struct TextureModels models = {0};
	struct TextureCanvas canvas = {0};
	struct TexturePlan *plan = calloc(1, sizeof(*plan));
	bool ok = plan && TextureCanvas_Create(&canvas);
	for (unsigned int i = 0; ok && i < count; i++)
	{
		models.bytes[i] = MemoryPack_ModelFile(pack->data + starts[i], starts[i + 1] - starts[i],
		    MEMORY_PACK_BASE + (uint32_t)starts[i], &models.sizes[i]);
		models.count++;
		ok = models.bytes[i] && NativeCharacterModel_Validate(models.bytes[i], models.sizes[i]) &&
		     CharacterImport_Path(models.paths[i], directory, i ? "med.ctr" : "hi.ctr");
	}
	ok = ok && Linked_Textures(pack, plan, &models, starts, &canvas, path);
	TextureModels_Free(&models);
	TextureCanvas_Destroy(&canvas);
	free(plan);
	return ok;
}

/* The label and the internal name are adjacent, word-aligned strings.
   A missing display string leaves the model name usable. */
static void Linked_Label(char *label, const char *name, const unsigned char *tables, size_t size)
{
	size_t length = strlen(name) + 1;
	SDL_strlcpy(label, name, NATIVE_CHARACTER_MODEL_NAME_BYTES);
	label[0] = (char)SDL_toupper(label[0]);
	for (size_t at = MEMORY_PACK_FIRST_MODEL; at + length <= size; at += MEMORY_PACK_ALIGNMENT)
	{
		if (memcmp(tables + at, name, length) != 0) { continue; }
		size_t end = at;
		while (end > at - MEMORY_PACK_ALIGNMENT && !tables[end - 1]) { end--; }
		size_t start = end;
		while (start && end - start < MEMORY_PACK_NAME_BYTES && SDL_isprint(tables[start - 1])) { start--; }
		if (start < end && end < at && SDL_isupper(tables[start]) && (!start || !tables[start - 1]))
		{
			SDL_strlcpy(label, (const char *)tables + start, NATIVE_CHARACTER_MODEL_NAME_BYTES);
			return;
		}
	}
}

/* The last model can be followed by non-model assets before the retail
   cache. Stop at the next external asset pointer after its layouts. */
static size_t Linked_End(const struct LinkedPack *pack, const unsigned char *tables, size_t size, size_t start, size_t end)
{
	size_t last = start;
	size_t pixels = NativeBytes_ReadLE32(pack->resources + 12) - MEMORY_PACK_BASE;
	if (pixels > start && pixels < end) { end = pixels; }
	for (size_t i = 0; i < pack->bindingCount; i++)
	{
		size_t target = NativeBytes_ReadLE32(pack->bindings + i * LINK_BINDING_BYTES) - MEMORY_PACK_BASE;
		if (target >= end) { break; }
		if (target >= start) { last = target; }
	}
	const unsigned char *tail = pack->bindings + pack->bindingCount * LINK_BINDING_BYTES;
	for (size_t at = (size_t)(tail - tables); at + sizeof(uint32_t) <= size; at += MEMORY_PACK_ALIGNMENT)
	{
		uint32_t offset = NativeBytes_ReadLE32(tables + at) - MEMORY_PACK_BASE;
		if (offset >= start + MEMORY_PACK_HEADERS + sizeof(uint32_t) && offset >= last + TEXTURE_LAYOUT_BYTES && offset < end && offset % MEMORY_PACK_ALIGNMENT == 0) { end = offset; }
	}
	return end;
}

static enum ExpandedLngString MemoryPack_ExtractLinked(struct NativeCharacterImport *batch, const char *work,
    const unsigned char *tables, size_t tableSize, const unsigned char *data, size_t size, SDL_AtomicInt *cancel)
{
	struct LinkedPack pack = {.data = data, .size = size};
	if (!Linked_Find(&pack, tables, tableSize)) { return LNG_RESULT_OK; }
	size_t starts[MEMORY_PACK_MAX_MODELS + 1];
	size_t found = MemoryPack_Scan(data, size, starts);
	for (size_t i = 0; i < found && batch->count < batch->capacity; i++)
	{
		if (SDL_GetAtomicInt(cancel)) { return LNG_EXPANDED_PATCH_CANCELLED; }
		const char *name = (const char *)data + starts[i];
		struct LinkedPortrait portrait;
		if (!Linked_Portrait(&pack, name, &portrait)) { continue; }
		char lod[NATIVE_CHARACTER_MODEL_NAME_BYTES], label[NATIVE_CHARACTER_MODEL_NAME_BYTES];
		SDL_snprintf(lod, sizeof(lod), "%s_lod", name);
		unsigned int count = i + 1 < found && !SDL_strcasecmp((const char *)data + starts[i + 1], lod) ? 2 : 1;
		size_t bounds[] = {starts[i], starts[i + 1], count == 2 ? starts[i + 2] : 0};
		bounds[count] = Linked_End(&pack, tables, tableSize, bounds[count - 1], bounds[count]);
		char folder[PATCH_PATH_BYTES], leaf[64];
		SDL_snprintf(leaf, sizeof(leaf), "linked-%u", (unsigned int)batch->count);
		if (!ContentImport_Path(folder, work, leaf) || !Linked_Models(&pack, bounds, count, folder) ||
		    !Embedded_WritePortrait(folder, portrait.pixels, NATIVE_CHARACTER_ICON_WIDTH * NATIVE_CHARACTER_ICON_HEIGHT / 2,
		        portrait.palette, CHARACTER_IMPORT_PALETTE_BYTES))
		{
			return LNG_EXPANDED_PATCH_EXTRACT_EXTRA_FAILED;
		}
		Linked_Label(label, name, tables, (size_t)(pack.resources - tables));
		enum ExpandedLngString error = MemoryPack_AddPackage(batch, work, folder, name, label, cancel);
		if (error != LNG_RESULT_OK) { return error; }
		i += count - 1;
	}
	return LNG_RESULT_OK;
}
