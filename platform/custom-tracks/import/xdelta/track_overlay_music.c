#include <platform/custom-tracks/native_track_xa.h>

enum { TRACK_XA_STRIDE = 8, TRACK_XA_SUFFIX = 6, TRACK_XA_FILENAME = 13 };

struct TrackXaPair
{
	const struct TrackOverlayTitles *menu;
	int slot;
	uint32_t lba[2], sectors[2];
	int matches;
};

/* Root files named after a title prefix, with N and F suffixes. Require
 * an unambiguous pair before reading either stream. */
static bool TrackXa_Matches(const struct TrackXaPair *pair, const char *name)
{
	size_t length = strlen(name);
	if (length < TRACK_XA_SUFFIX + 3 || length > TRACK_XA_FILENAME) { return false; }
	size_t prefix = length - TRACK_XA_SUFFIX;
	return !SDL_strcasecmp(name + prefix, "N.XA;1") &&
	       !SDL_strncasecmp(name, pair->menu->title[pair->slot], prefix) &&
	       SDL_strncasecmp(name, pair->menu->title[1 - pair->slot], prefix);
}

static bool TrackXa_Find(void *context, FILE *disc, const char *name, uint32_t lba, uint32_t size)
{
	struct TrackXaPair *pair = context;
	if (!TrackXa_Matches(pair, name)) { return true; }
	char final[TRACK_XA_FILENAME + 1];
	SDL_strlcpy(final, name, sizeof(final));
	final[strlen(name) - TRACK_XA_SUFFIX] = 'F';
	uint32_t bytes;
	if (PatchDisc_Walk(disc, final, &pair->lba[1], &bytes, NULL, NULL))
	{
		pair->lba[0] = lba;
		pair->sectors[0] = size / PATCH_DISC_DATA_BYTES;
		pair->sectors[1] = bytes / PATCH_DISC_DATA_BYTES;
		pair->matches++;
	}
	return true;
}

static bool TrackXa_Read(FILE *disc, uint32_t lba, uint32_t sectors, unsigned char *out, SDL_AtomicInt *cancel)
{
	enum { SUBHEADER = PATCH_DISC_RAW_BYTES - TRACK_XA_SECTOR };
	unsigned char raw[PATCH_DISC_RAW_BYTES];
	for (uint32_t i = 0; i < sectors; i += TRACK_XA_STRIDE)
	{
		if (SDL_GetAtomicInt(cancel) || !PatchDisc_RawSector(disc, lba + i, raw) ||
		    raw[17] != 0 || (raw[18] & 0x7f) != 0x64 || raw[19] != 1 || memcmp(raw + 16, raw + 20, 4)) { return false; }
		memcpy(out, raw + SUBHEADER, TRACK_XA_SECTOR);
		out += TRACK_XA_SECTOR;
	}
	return true;
}

static int TrackXa_Selection(const struct TrackOverlayTitles *menu, const struct TrackOrigin *origin)
{
	for (int i = 0; i < origin->vrmCount; i++)
	{
		int slot = TrackOverlay_Slot(menu, origin->vrm[i]);
		if (slot >= 0) { return slot; }
	}
	return -1;
}

static int TrackXa_Write(const char *discPath, const char *prepared, const struct TrackOrigin *origin,
    const struct TrackOverlayTitles *menu, SDL_AtomicInt *cancel)
{
	int slot = TrackXa_Selection(menu, origin);
	if (slot < 0) { return 0; }
	char directory[PATCH_PATH_BYTES], normal[PATCH_PATH_BYTES], final[PATCH_PATH_BYTES];
	if (!ContentImport_Path(directory, prepared, origin->name) ||
	    !ContentImport_Path(normal, directory, TRACK_XA_NORMAL) || !ContentImport_Path(final, directory, TRACK_XA_FINAL)) { return -1; }
	FILE *disc = fopen(discPath, "rb");
	if (!disc) { return -1; }
	struct TrackXaPair pair = {.menu = menu, .slot = slot};
	bool valid = PatchDisc_Walk(disc, "", NULL, NULL, TrackXa_Find, &pair) && pair.matches == 1;
	size_t sizes[2];
	for (int i = 0; i < 2; i++)
	{
		uint32_t count = (pair.sectors[i] + TRACK_XA_STRIDE - 1) / TRACK_XA_STRIDE;
		if (!count || count > TRACK_XA_MAX_SECTORS) { valid = false; }
		sizes[i] = count * TRACK_XA_SECTOR;
	}
	int saved = 0;
	if (valid)
	{
		unsigned char *bytes = SDL_malloc(SDL_max(sizes[0], sizes[1]));
		if (!bytes) { saved = -1; }
		else if (TrackXa_Read(disc, pair.lba[0], pair.sectors[0], bytes, cancel))
		{
			if (!SDL_SaveFile(normal, bytes, sizes[0])) { saved = -1; }
			else if (TrackXa_Read(disc, pair.lba[1], pair.sectors[1], bytes, cancel))
			{
				saved = SDL_SaveFile(final, bytes, sizes[1]) ? 1 : -1;
			}
			if (saved != 1)
			{
				SDL_RemovePath(normal);
				SDL_RemovePath(final);
			}
		}
		SDL_free(bytes);
	}
	fclose(disc);
	return saved;
}
