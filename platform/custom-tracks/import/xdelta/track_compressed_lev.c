/* Some appended levels store a byte count for the expanded relocation
   table with bit 31 set. Each slot is a delta from the previous slot.
   Normalize once on import so the game only sees ordinary LEVs. */
enum
{
	LEV_LAYOUT_BYTES = 12,
	LEV_TEXTURE_LODS = 4,
	LEV_LOW_TEXTURE = 0x40,
	LEV_MESH_BYTES = 0x20,
	LEV_LOAD_ALIGNMENT = 0x10000
};

static const uint32_t LEV_DELTA_FLAG = UINT32_C(0x80000000);

static bool TrackCompressed_Header(const unsigned char *file, size_t size)
{
	if (size < NATIVE_TRACK_LEV_HEADER_MIN_BYTES + 8) { return false; }
	uint32_t payload = NativeBytes_ReadLE32(file);
	return payload >= NATIVE_TRACK_LEV_HEADER_MIN_BYTES && !(payload % 4) && payload <= size - 8 &&
	       (NativeBytes_ReadLE32(file + 4 + payload) & LEV_DELTA_FLAG) != 0;
}

static bool TrackCompressed_Slots(const unsigned char *src, size_t bytes, unsigned char *map, size_t length, size_t payload)
{
	uint32_t slot = 0;
	for (size_t i = 0; i < length; i += 4)
	{
		if (bytes < 2) { return false; }
		uint32_t delta = NativeBytes_ReadLE16(src);
		src += 2;
		bytes -= 2;
		if (delta == UINT16_MAX)
		{
			if (bytes < 4) { return false; }
			delta = NativeBytes_ReadLE32(src);
			src += 4;
			bytes -= 4;
		}
		if ((!i && delta) || (i && !delta) || delta % 4 || delta > payload - 4 - slot) { return false; }
		slot += delta;
		NativeBytes_WriteLE32(map + i, slot);
	}
	return bytes == 0;
}

static uint32_t TrackAppended_RepeatLayout(unsigned char *payload, size_t *length, uint32_t offset)
{
	uint32_t group = (uint32_t)*length;
	for (int lod = 0; lod < LEV_TEXTURE_LODS; lod++)
	{
		memcpy(payload + *length, payload + offset, LEV_LAYOUT_BYTES);
		*length += LEV_LAYOUT_BYTES;
	}
	return group;
}

/* A single-layout mesh stores absolute PS1 addresses outside the map.
   Its first layout follows the mesh header. Derive the aligned load
   address from the lowest reference, checking every layout before use. */
static bool TrackAppended_ExpandTextures(unsigned char *payload, size_t *length, uint32_t mesh, uint32_t array,
    uint32_t blocks, unsigned char *map, size_t *mapBytes, uint32_t *groups)
{
	uint32_t lowest = UINT32_MAX;
	for (uint32_t i = 0; i < blocks; i++)
	{
		const unsigned char *block = payload + array + i * LEV_QUADBLOCK_BYTES;
		for (int face = 0; face < LEV_QUADBLOCK_TEXTURE_COUNT; face++)
		{
			uint32_t pointer = NativeBytes_ReadLE32(block + LEV_QUADBLOCK_TEXTURES + face * 4);
			if (pointer) { lowest = SDL_min(lowest, pointer); }
		}
	}
	if (lowest == UINT32_MAX) { return false; }
	bool absolute = lowest >= *length;
	uint32_t base = lowest - (mesh + LEV_MESH_BYTES);
	if (absolute && (groups || (base >> 24) != 0x80 || base % LEV_LOAD_ALIGNMENT != 4)) { return false; }
	size_t cursor = 0;
	size_t original = *length;
	for (uint32_t i = 0; i < blocks; i++)
	{
		uint32_t block = array + i * LEV_QUADBLOCK_BYTES;
		for (int face = 0; face <= LEV_QUADBLOCK_TEXTURE_COUNT; face++)
		{
			bool low = face == LEV_QUADBLOCK_TEXTURE_COUNT;
			uint32_t slot = block + (low ? LEV_LOW_TEXTURE : LEV_QUADBLOCK_TEXTURES + face * 4);
			uint32_t address = NativeBytes_ReadLE32(payload + slot);
			if (!address) { continue; }
			if (!absolute)
			{
				/* Every relative texture must already be in the sorted relocation map. */
				while (cursor < *mapBytes && NativeBytes_ReadLE32(map + cursor) < slot) { cursor += 4; }
				if (cursor == *mapBytes || NativeBytes_ReadLE32(map + cursor) != slot) { return false; }
				if (!low && (address & LEV_SINGLE_LAYOUT_TAG))
				{
					uint32_t offset = address - LEV_SINGLE_LAYOUT_TAG;
					if (!groups || offset % LEV_TEXTURE_ALIGNMENT || offset < mesh + LEV_MESH_BYTES ||
					    !NativeTrackValidate_Range(original, offset, 1, LEV_LAYOUT_BYTES)) { return false; }
					uint32_t *group = &groups[offset / LEV_TEXTURE_ALIGNMENT];
					if (!*group) { *group = TrackAppended_RepeatLayout(payload, length, offset); }
					NativeBytes_WriteLE32(payload + slot, *group);
				}
				continue;
			}
			uint32_t offset = address - base;
			if (offset % 4 || offset > original - LEV_LAYOUT_BYTES || NativeBytes_ReadLE16(payload + offset + 6) >= 512) { return false; }
			/* Mid faces select one of four adjacent layouts by depth.
			   Low faces already point to a single layout. */
			if (!low)
			{
				offset = TrackAppended_RepeatLayout(payload, length, offset);
			}
			NativeBytes_WriteLE32(payload + slot, offset);
			NativeBytes_WriteLE32(map + *mapBytes, slot);
			*mapBytes += 4;
		}
	}
	return true;
}

/* Some loaders enable entire sections of the road at runtime. Only repair
 * a shared, unpacked face mask when a checkpoint has no visible ground.
 * Leave triggers, kill planes and scenery under the original mask. */
static void TrackAppended_RestoreRoad(unsigned char *payload, size_t length, uint32_t array, uint32_t blocks)
{
	enum { COUNT = 0x148, NODES = 0x14c, NODE_BYTES = 12, FLAGS = 0x12, CHECKPOINT = 0x3e, PVS = 0x44,
	       GROUND = 0x1000, TRIGGER = 0x40, KILL = 0x200, WALL = 0x2000, NO_CHECKPOINT = 0xff };
	if (length < NODES + 4) { return; }
	uint32_t count = NativeBytes_ReadLE32(payload + COUNT);
	if (!count || count > NO_CHECKPOINT || !NativeBytes_ReadLE32(payload + NODES) ||
	    !NativeTrackValidate_Range(length, NativeBytes_ReadLE32(payload + NODES), count, NODE_BYTES)) { return; }
	bool visible[NO_CHECKPOINT] = {false};
	uint32_t mask = 0;
	size_t bytes = ((blocks + 31) / 32) * 4;
	for (uint32_t i = 0; i < blocks; i++)
	{
		const unsigned char *quad = payload + array + i * LEV_QUADBLOCK_BYTES;
		uint32_t pvs = NativeBytes_ReadLE32(quad + PVS);
		if (!pvs || pvs % 4 || !NativeTrackValidate_Range(length, pvs, 1, 8)) { return; }
		uint32_t faces = NativeBytes_ReadLE32(payload + pvs + 4);
		if (faces % 4 || faces < array + blocks * LEV_QUADBLOCK_BYTES ||
		    !NativeTrackValidate_Range(pvs, faces, 1, bytes) || (mask && faces != mask)) { return; }
		mask = faces;
		unsigned checkpoint = quad[CHECKPOINT];
		if (checkpoint < count && (NativeBytes_ReadLE16(quad + FLAGS) & GROUND) &&
		    (payload[mask + i / 8] & (1u << (i % 8)))) { visible[checkpoint] = true; }
	}
	for (uint32_t i = 0; i < blocks; i++)
	{
		const unsigned char *quad = payload + array + i * LEV_QUADBLOCK_BYTES;
		unsigned checkpoint = quad[CHECKPOINT];
		unsigned flags = NativeBytes_ReadLE16(quad + FLAGS);
		if (checkpoint < count && !visible[checkpoint] && (flags & (GROUND | TRIGGER | KILL | WALL)) == GROUND &&
		    NativeBytes_ReadLE32(quad + LEV_QUADBLOCK_TEXTURES))
		{
			payload[mask + i / 8] |= (unsigned char)(1u << (i % 8));
		}
	}
}

static unsigned char *TrackAppended_ExpandLev(const unsigned char *file, size_t size, size_t *outputSize)
{
	bool compressed = TrackCompressed_Header(file, size);
	if (!compressed && !NativeTrackValidate_Lev(file, size)) { return NULL; }
	size_t length = NativeBytes_ReadLE32(file);
	const unsigned char *src = file + 4;
	size_t mapBytes = NativeBytes_ReadLE32(src + length) & ~LEV_DELTA_FLAG;
	uint32_t mesh = NativeBytes_ReadLE32(src);
	if (length % 4 || !mapBytes || mapBytes % 4 || mapBytes > length || mapBytes / 2 > size - length - 8 ||
	    mesh > length - LEV_MESH_BYTES) { return NULL; }
	uint32_t blocks = NativeBytes_ReadLE32(src + mesh), array = NativeBytes_ReadLE32(src + mesh + 12);
	if (array % 4 || !blocks || blocks > UINT16_MAX || !NativeTrackValidate_Range(length, array, blocks, LEV_QUADBLOCK_BYTES)) { return NULL; }
	size_t capacity = length + (size_t)blocks * LEV_QUADBLOCK_TEXTURE_COUNT * LEV_TEXTURE_LODS * LEV_LAYOUT_BYTES;
	size_t total = capacity + 8 + mapBytes + (size_t)blocks * (LEV_QUADBLOCK_TEXTURE_COUNT + 1) * 4;
	if (total > PATCH_BIG_ENTRY_LIMIT) { return NULL; }
	unsigned char *result = SDL_malloc(total);
	if (!result) { return NULL; }
	unsigned char *map = result + capacity + 8;
	memcpy(result + 4, src, length);
	bool ok;
	uint32_t *groups = NULL;
	if (compressed)
	{
		ok = TrackCompressed_Slots(src + length + 4, size - length - 8, map, mapBytes, length);
	}
	else
	{
		memcpy(map, src + length + 4, mapBytes);
		groups = SDL_calloc(length / LEV_TEXTURE_ALIGNMENT, sizeof(*groups));
		ok = groups != NULL;
	}
	if (ok)
	{
		/* Reject invalid or already mapped absolute addresses before rebasing. */
		for (size_t i = 0; i < mapBytes; i += 4)
		{
			uint32_t slot = NativeBytes_ReadLE32(map + i);
			if (slot % 4 || (i && slot <= NativeBytes_ReadLE32(map + i - 4)) || NativeBytes_ReadLE32(src + slot) >= length)
			{
				ok = false;
				break;
			}
		}
	}
	if (ok) { ok = TrackAppended_ExpandTextures(result + 4, &length, mesh, array, blocks, map, &mapBytes, groups); }
	SDL_free(groups);
	if (ok && !compressed) { TrackAppended_RestoreRoad(result + 4, NativeBytes_ReadLE32(file), array, blocks); }
	if (ok)
	{
		NativeBytes_WriteLE32(result, (uint32_t)length);
		NativeBytes_WriteLE32(result + 4 + length, (uint32_t)mapBytes);
		memmove(result + length + 8, map, mapBytes);
		*outputSize = length + 8 + mapBytes;
		ok = NativeTrackValidate_Lev(result, *outputSize) && TrackAppended_RetailTextures(result, *outputSize);
	}
	if (!ok) { SDL_free(result); return NULL; }
	return result;
}
