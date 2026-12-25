/* Some compressed courses keep a UIMap and two consecutive Icon records
 * together, outside the retail icon lookup. Normalize them before review. */
#include <platform/custom-tracks/native_track_map.h>

enum
{
	AM_LOOKUP = 0x3c, AM_ICONS = 0x40, AM_SPAWN = 0x134, AM_PROJECTION = 20,
	AM_ICON = 32, AM_PAIR = 2 * AM_ICON, AM_TOP = 3, AM_BOTTOM = 4,
	AM_RC_DEFS = 48, AM_RC_MAP = 56, AM_LOOKUP_BYTES = 16, AM_SPAWN_BYTES = 36
};

static bool TrackAppended_MapPair(const unsigned char *data, size_t size, uint32_t offset)
{
	if (!offset || offset % 4 || !NativeTrackValidate_Range(size, offset, 1, AM_PROJECTION + AM_PAIR)) { return false; }
	const unsigned char *map = data + offset, *top = map + AM_PROJECTION, *bottom = top + AM_ICON;
	unsigned width = NativeBytes_ReadLE16(map + 8), height = NativeBytes_ReadLE16(map + 10);
	if (!width || !height || NativeBytes_ReadLE16(map) == NativeBytes_ReadLE16(map + 4) ||
	    NativeBytes_ReadLE16(map + 2) == NativeBytes_ReadLE16(map + 6)) { return false; }
	for (unsigned i = 0; i < 2; i++)
	{
		const unsigned char *icon = top + i * AM_ICON;
		uint32_t id = NativeBytes_ReadLE32(icon + 16);
		if ((id != UINT32_MAX && id != AM_TOP + i) || icon[20] + width != icon[24] ||
		    icon[21] + height != icon[29]) { return false; }
	}
	return top[0] && bottom[0] && memchr(top, 0, 16) && memchr(bottom, 0, 16);
}

static bool TrackAppended_ReplaceMap(unsigned char *base, size_t length, uint32_t lookup, const unsigned char *pair)
{
	if (lookup % 4 || !NativeTrackValidate_Range(length, lookup, 1, AM_LOOKUP_BYTES)) { return false; }
	uint32_t count = NativeBytes_ReadLE32(base + lookup), first = NativeBytes_ReadLE32(base + lookup + 4);
	if (!first || first % 4 || !NativeTrackValidate_Range(length, first, count, AM_ICON)) { return false; }
	unsigned char *slots[2] = {NULL, NULL};
	for (uint32_t i = 0; i < count; i++)
	{
		unsigned char *icon = base + first + i * AM_ICON;
		uint32_t id = NativeBytes_ReadLE32(icon + 16);
		if (id != AM_TOP && id != AM_BOTTOM) { continue; }
		if (slots[id - AM_TOP]) { return false; }
		slots[id - AM_TOP] = icon;
	}
	if (!slots[0] || !slots[1]) { return false; }
	for (unsigned i = 0; i < 2; i++)
	{
		memcpy(slots[i], pair + i * AM_ICON, AM_ICON);
		NativeBytes_WriteLE32(slots[i] + 16, AM_TOP + i);
	}
	return true;
}

/* RC sidecars identify their owning LEV by its original InstDef offset.
 * Leave a populated spawn table and all unrelated icons intact. */
static void TrackAppended_Map(const char *big, unsigned vrm, bool hasNext, unsigned char **lev, size_t *size)
{
	const unsigned char *base = *lev + 4;
	uint32_t length = NativeBytes_ReadLE32(*lev), spawn = NativeBytes_ReadLE32(base + AM_SPAWN);
	uint32_t lookup = NativeBytes_ReadLE32(base + AM_LOOKUP);
	if (!spawn || spawn % 4 || !NativeTrackValidate_Range(length, spawn, 1, 8)) { return; }
	uint32_t offset = NativeBytes_ReadLE32(base + spawn + 4);
	unsigned char *sidecar = NULL;
	const unsigned char *projection;
	if (lookup)
	{
		if (!NativeBytes_ReadLE32(base + spawn) || !TrackAppended_MapPair(base, length, offset)) { return; }
		projection = base + offset;
	}
	else
	{
		if (!hasNext || !NativeBytes_ReadLE32(base + 16) || NativeBytes_ReadLE32(base + spawn) || NativeBytes_ReadLE32(base + AM_ICONS)) { return; }
		size_t bytes = 0;
		sidecar = PatchExtract_BigLoad(big, vrm + 1, &bytes);
		if (!sidecar || bytes < AM_RC_MAP + 4 || memcmp(sidecar, "RC", 2) || NativeBytes_ReadLE32(sidecar + 4) != bytes ||
		    NativeBytes_ReadLE32(sidecar + AM_RC_DEFS) != NativeBytes_ReadLE32(base + 16) ||
		    !TrackAppended_MapPair(sidecar, bytes, NativeBytes_ReadLE32(sidecar + AM_RC_MAP)))
		{
			SDL_free(sidecar);
			return;
		}
		projection = sidecar + NativeBytes_ReadLE32(sidecar + AM_RC_MAP);
	}

	enum { EXTRA = AM_LOOKUP_BYTES + AM_PAIR + AM_SPAWN_BYTES + AM_PROJECTION, NEW_SLOTS = 4 };
	size_t total = *size + (sidecar ? EXTRA + NEW_SLOTS * 4 : 0);
	unsigned char *result = total <= PATCH_BIG_ENTRY_LIMIT ? SDL_calloc(1, total) : NULL;
	if (result && sidecar)
	{
		unsigned char *out = result + 4;
		memcpy(out, base, length);
		uint32_t icons = length + AM_LOOKUP_BYTES, table = icons + AM_PAIR, end = length + EXTRA;
		NativeBytes_WriteLE32(result, end);
		NativeBytes_WriteLE32(out + AM_LOOKUP, length);
		NativeBytes_WriteLE32(out + AM_ICONS, icons);
		NativeBytes_WriteLE32(out + length, 2);
		NativeBytes_WriteLE32(out + length + 4, icons);
		memcpy(out + icons, projection + AM_PROJECTION, AM_PAIR);
		NativeBytes_WriteLE32(out + icons + 16, AM_TOP);
		NativeBytes_WriteLE32(out + icons + AM_ICON + 16, AM_BOTTOM);
		NativeBytes_WriteLE32(out + AM_SPAWN, table);
		NativeBytes_WriteLE32(out + table, 1);
		NativeBytes_WriteLE32(out + table + 4, table + AM_SPAWN_BYTES);
		memcpy(out + table + AM_SPAWN_BYTES, projection, AM_PROJECTION);
		uint32_t bytes = NativeBytes_ReadLE32(base + length);
		memcpy(out + end + 4, base + length + 4, bytes);
		const uint32_t slots[NEW_SLOTS] = {AM_LOOKUP, AM_ICONS, length + 4, table + 4};
		for (unsigned i = 0; i < NEW_SLOTS; i++)
		{
			NativeBytes_WriteLE32(out + end + 4 + bytes, slots[i]);
			bytes += 4;
		}
		NativeBytes_WriteLE32(out + end, bytes);
	}
	else if (result)
	{
		memcpy(result, *lev, total);
		if (!TrackAppended_ReplaceMap(result + 4, length, lookup, projection + AM_PROJECTION))
		{
			SDL_free(result);
			result = NULL;
		}
	}
	SDL_free(sidecar);
	if (!result) { return; }
	size_t bytes = 0;
	unsigned char *textures = PatchExtract_BigLoad(big, vrm, &bytes);
	struct NativeTrackMap *image = SDL_malloc(sizeof(*image));
	if (NativeTrackMap_Decode(image, result, total, textures, bytes))
	{
		SDL_free(*lev);
		*lev = result;
		*size = total;
	}
	else { SDL_free(result); }
	SDL_free(image);
	SDL_free(textures);
}
