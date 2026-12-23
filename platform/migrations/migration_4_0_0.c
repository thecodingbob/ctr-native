#include "migration.h"
#include <platform/native_external_file.h>
#include <SDL3/SDL.h>
#include <platform/native_path.h>
#include <platform/native_rom_catalog.h>

static const struct Rename renames[] = {
	{"General", "remember_camera", "Interface", "remember_camera"},
	{"General", "loading_screen", "Interface", "loading_screen"},
	{"General", "menu_animation_speed", "Interface", "menu_animation_speed"},
	{"General", "show_reserves_meter", "Interface", "show_reserves_meter"},
	{"General", "allow_oxide_station_multiplayer", "Multiplayer", "allow_oxide_station"},
	{"General", "allow_race_tracks_in_battle", "Multiplayer", "allow_race_tracks_in_battle"},
	{"General", "extended_multiplayer", "Multiplayer", "extended"},
	{"General", "race_kart_count", "Race", "kart_count"},
	{"General", "bot_selection_mode", "Race", "bot_selection_mode"},
	{"General", "mask_mode", "Masks", "mode"},
	{"General", "auto_end_race_when_others_finish", "Race", "auto_end_when_others_finish"},
	{"Weapons", "mask_protects_from_damage", "Masks", "protects_from_damage"},
	{"Weapons", "mask_damages_others", "Masks", "damages_others"},
	{"Weapons", "mask_persists_after_oob", "Masks", "persists_after_oob"},
	{"Weapons", "mask_duration_multiplier", "Masks", "duration_multiplier"},
	{"Weapons", "mask_extra_speed_multiplier", "Masks", "extra_speed_multiplier"},
	{"Unlocks", "unlock_all_characters", "Unlocks", "all_characters"},
	{"Unlocks", "unlock_nitros_oxide", "Unlocks", "nitros_oxide"},
	{"Unlocks", "unlock_cup_difficulties", "Unlocks", "cup_difficulties"},
	{"Unlocks", "unlock_turbo_track", "Unlocks", "turbo_track"},
	{"Unlocks", "unlock_all_battle_arenas", "Unlocks", "all_battle_arenas"},
	{"Graphics", "live_pause_background", "Interface", "live_pause_background"},
	{"Graphics", "fullscreen", "Video", "fullscreen"},
	{"Graphics", "vsync", "Video", "vsync"},
	{"Graphics", "aspect_ratio", "Video", "aspect_ratio"},
	{"Graphics", "render_scale", "Video", "render_scale"},
	{"Graphics", "smooth_scaling", "Video", "smooth_scaling"},
};

static const struct ValueMapping pgxp[] = {
	{"Off", "Classic"}, {"Geometry", "Native"}, {"Perspective", "Native"},
	{"0", "Classic"}, {"1", "Native"}, {"2", "Native"},
};

static const struct Remap remaps[] = {
	{{"Graphics", "pgxp", "Graphics", "renderer"}, pgxp, SDL_arraysize(pgxp)},
};

struct DiscPair
{
	const char *bin, *cue;
};

static const char *FindName(char **names, const char *expected)
{
	for (int i = 0; names[i]; i++)
	{
		if (!SDL_strcasecmp(names[i], expected)) { return names[i]; }
	}
	return NULL;
}

static bool MoveDisc(const char *assets, const char *directory, char **names, struct DiscPair pair)
{
	const char *bin = FindName(names, pair.bin);
	if (!bin) { return true; }
	const char *files[] = {FindName(names, pair.cue), bin};
	char src[SDL_arraysize(files)][NATIVE_DISC_IMAGE_PATH_MAX];
	char dst[SDL_arraysize(files)][NATIVE_DISC_IMAGE_PATH_MAX];
	if (!SDL_CreateDirectory(directory)) { return false; }
	for (size_t i = 0; i < SDL_arraysize(files); i++)
	{
		if (!files[i]) { continue; }
		NativeStr8 name = NativeStr8_FromCString(files[i]);
		SDL_PathInfo info;
		if (!NativePath_Join(src[i], sizeof(src[i]), NativeStr8_FromCString(assets), name) ||
		    !NativePath_Join(dst[i], sizeof(dst[i]), NativeStr8_FromCString(directory), name) ||
		    !SDL_GetPathInfo(src[i], &info) || info.type != SDL_PATHTYPE_FILE) { return false; }
		if (SDL_GetPathInfo(dst[i], &info))
		{
			fprintf(stderr, "[Migration] Keeping %s in place because %s exists\n", src[i], dst[i]);
			return true;
		}
	}
	// Moving the cue first leaves the BIN discoverable if the second move fails.
	for (size_t i = 0; i < SDL_arraysize(files); i++)
	{
		if (files[i] && !NativeExternalFile_MoveNew(src[i], dst[i]))
		{
			fprintf(stderr, "[Migration] Cannot move %s to %s\n", src[i], dst[i]);
			return false;
		}
	}
	return true;
}

static bool MoveDiscs(const char *assets)
{
	SDL_PathInfo info;
	if (SDL_GetPathInfo(assets, &info))
	{
		char directory[NATIVE_DISC_IMAGE_PATH_MAX];
		if (!NativePath_Join(directory, sizeof(directory), NativeStr8_FromCString(assets), NATIVE_STR8_LIT(NATIVE_ROM_DIRECTORY))) { return false; }
		char **names = SDL_GlobDirectory(assets, "ctr-?.*", SDL_GLOB_CASEINSENSITIVE, NULL);
		if (!names) { return false; }
		bool ok = MoveDisc(assets, directory, names, (struct DiscPair){"ctr-u.bin", "ctr-u.cue"}) &&
		          MoveDisc(assets, directory, names, (struct DiscPair){"ctr-e.bin", "ctr-e.cue"});
		SDL_free(names);
		if (!ok) { return false; }
	}
	return true;
}

const struct Migration Migration400 = {
	.release = "4.0.0",
	.renames = renames,
	.renameCount = SDL_arraysize(renames),
	.remaps = remaps,
	.remapCount = SDL_arraysize(remaps),
	.moveFiles = MoveDiscs,
};
