#ifndef _WIN32
#include <sys/stat.h>
#endif
#include <shared/ctr_test_scratch.h>
#include <platform/native_disc_image.c>
#include <platform/native_rom_catalog.c>
#include <platform/custom-tracks/native_track_registry.c>
#include <platform/custom-tracks/native_track_library.c>
#include <platform/custom-tracks/native_track_validate.c>
#include <platform/custom-tracks/native_track_map.c>
#include <platform/custom-tracks/native_track_file.c>
#include <platform/custom-tracks/import/folder/track_folder_import.c>
#include <platform/custom-characters/native_character_model.c>
#include <platform/graphics/native_vram_extension.c>
#include <platform/custom-characters/native_character_textures.c>
#include <platform/custom-characters/native_character_library.c>
#include <platform/custom-characters/native_character_import.c>
#include <platform/custom-content/native_content_import.c>
#include <custom-characters/character_import_fixture.h>

static int s_minimapsPrepared;
bool NativeTrackMinimap_Prepare(const struct NativeTrackMetadata *track, NativeTrackMinimapSlowTerrain isSlow)
{
	(void)track; (void)isSlow;
	s_minimapsPrepared++;
	return true;
}


static void PatchTest_Disc(const char *root)
{
	CTR_TEST_SECTION("isolated ROM extraction");
	unsigned char image[24 * PATCH_DISC_RAW_BYTES] = {0};
	for (int i = 0; i < 24; i++)
	{
		memset(image + i * PATCH_DISC_RAW_BYTES + 1, 255, 10);
		image[i * PATCH_DISC_RAW_BYTES + 15] = 2;
	}
	unsigned char *pvd = image + 16 * PATCH_DISC_RAW_BYTES + PATCH_DISC_DATA_OFFSET;
	pvd[0] = 1;
	pvd[6] = 1;
	memcpy(pvd + 1, "CD001", 5);
	pvd[156] = 34;
	pvd[181] = 2;
	CtrTest_PutLE32(pvd + 158, 20);
	CtrTest_PutLE32(pvd + 166, PATCH_DISC_DATA_BYTES);
	unsigned char *record = image + 20 * PATCH_DISC_RAW_BYTES + PATCH_DISC_DATA_OFFSET;
	record[0] = 46;
	record[32] = 13;
	memcpy(record + 33, "BIGFILE.BIG;1", 13);
	CtrTest_PutLE32(record + 2, 21);
	CtrTest_PutLE32(record + 10, 3000);
	memset(image + 21 * PATCH_DISC_RAW_BYTES + PATCH_DISC_DATA_OFFSET, 42, PATCH_DISC_DATA_BYTES);
	memset(image + 22 * PATCH_DISC_RAW_BYTES + PATCH_DISC_DATA_OFFSET, 43, PATCH_DISC_DATA_BYTES);
	char disc[PATCH_PATH_BYTES], output[PATCH_PATH_BYTES];
	ContentImport_Path(disc, root, "fixture.bin");
	ContentImport_Path(output, root, "extracted.big");
	CtrTest_WriteFile(disc, image, sizeof(image));
	SDL_AtomicInt cancel = {0};
	CTR_TEST_CHECK(PatchDisc_ExtractBig(disc, output, &cancel), "a raw MODE2 image yields its BIGFILE without mounting the game CD");
	unsigned char extracted[3001] = {0};
	FILE *file = fopen(output, "rb");
	size_t read = file != NULL ? fread(extracted, 1, sizeof(extracted), file) : 0;
	if (file != NULL) { fclose(file); }
	CTR_TEST_CHECK(read == 3000 && extracted[0] == 42 && extracted[2047] == 42 && extracted[2048] == 43 &&
	               extracted[2999] == 43, "extraction strips sector headers and respects the exact ISO file length");
	SDL_SetAtomicInt(&cancel, 1);
	CTR_TEST_CHECK(!PatchDisc_ExtractBig(disc, output, &cancel), "ROM extraction observes cancellation");
	SDL_SetAtomicInt(&cancel, 0);
	record[32] = 200;
	CtrTest_WriteFile(disc, image, sizeof(image));
	CTR_TEST_CHECK(!PatchDisc_ExtractBig(disc, output, &cancel), "an out-of-bounds ISO name is refused");
	unsigned char big[PATCH_DISC_DATA_BYTES * 2] = {0};
	CtrTest_PutLE32(big + 4, 1);
	CtrTest_PutLE32(big + 8, 1);
	CtrTest_PutLE32(big + 12, 3);
	memcpy(big + PATCH_DISC_DATA_BYTES, "LOD", 3);
	CtrTest_WriteFile(disc, big, sizeof(big));
	CTR_TEST_CHECK(PatchExtract_BigEntry(disc, 0, output), "a referenced BIGFILE entry can be extracted independently of its LOD name");
	size_t size = 0;
	char *data = SDL_LoadFile(output, &size);
	CTR_TEST_CHECK(data != NULL && size == 3 && memcmp(data, "LOD", 3) == 0,
	               "BIGFILE entry extraction respects its exact length");
	SDL_free(data);
	CTR_TEST_CHECK(!PatchExtract_BigEntry(disc, 1, output), "a BIGFILE index outside the table is rejected");
	CtrTest_PutLE32(big + 12, PATCH_DISC_DATA_BYTES + 1);
	CtrTest_WriteFile(disc, big, sizeof(big));
	CTR_TEST_CHECK(!PatchExtract_BigEntry(disc, 0, output), "a BIGFILE entry outside the archive is rejected");
}

static void PatchTest_RetailNames(const char *root)
{
	CTR_TEST_SECTION("selective retail extraction from an extended BIGFILE");
	char work[PATCH_PATH_BYTES], path[PATCH_PATH_BYTES];
	ContentImport_Path(work, root, "retail-names");
	SDL_CreateDirectory(work);
	enum { COUNT = BI_SCRAPBOOK + 10, SECTORS = 4 };
	static const struct { unsigned index; const char *path; } files[] = {
	    {0, "levels/tracks/proto8/1P/data.vrm"}, {9, "levels/tracks/proto9/1P/data.lev"},
	    {199, "levels/battle/lab_basement/4/data.lev"}, {235, "lang/en.lng"},
	    {242, "models/racers/hi/crash.ctr"}, {309, "models/racers/med/cortex.ctr"},
	    {347, "models/racers/low/oxide.ctr"}, {258, "packs/shared.vrm"}, {259, "packs/shared.mpk"},
	    {365, "models/cutscenes2.vrm"}, {367, "models/trophy_win/crashdance2.ctr"},
	    {429, "models/trophy_lose/oxidelose2.ctr"}};
	unsigned char big[(SECTORS + SDL_arraysize(files)) * PATCH_DISC_DATA_BYTES] = {0};
	CtrTest_PutLE32(big + 4, COUNT);
	for (size_t i = 0; i < SDL_arraysize(files); i++)
	{
		unsigned char *entry = big + PATCH_BIG_HEADER_BYTES + files[i].index * PATCH_BIG_ENTRY_BYTES;
		CtrTest_PutLE32(entry, SECTORS + (uint32_t)i);
		CtrTest_PutLE32(entry + 4, 1);
		big[(SECTORS + i) * PATCH_DISC_DATA_BYTES] = (unsigned char)i;
	}
	ContentImport_Path(path, work, "patched.big");
	CtrTest_WriteFile(path, big, sizeof(big));
	SDL_AtomicInt cancel = {0};
	CTR_TEST_CHECK(PatchRetail_Extract(work, "patched", TestRetailSource, &cancel), "zero-length slots are skipped");
	char extracted[PATCH_PATH_BYTES];
	ContentImport_Path(extracted, work, "patched");
	for (size_t i = 0; i < SDL_arraysize(files); i++)
	{
		ContentImport_Path(path, extracted, files[i].path);
		size_t size = 0;
		unsigned char *bytes = SDL_LoadFile(path, &size);
		CTR_TEST_CHECK(bytes && size == 1 && bytes[0] == i, files[i].path);
		SDL_free(bytes);
	}
	SDL_SetAtomicInt(&cancel, 1);
	CTR_TEST_CHECK(!PatchRetail_Extract(work, "patched", TestRetailSource, &cancel), "retail extraction observes cancellation");
	SDL_SetAtomicInt(&cancel, 0);
	CtrTest_PutLE32(big + PATCH_BIG_HEADER_BYTES, UINT32_MAX);
	ContentImport_Path(path, work, "patched.big");
	CtrTest_WriteFile(path, big, sizeof(big));
	CTR_TEST_CHECK(!PatchRetail_Extract(work, "patched", TestRetailSource, &cancel), "invalid extents fail extraction");
}

/* Prepares one more copy of the source track as a candidate with an identity of its own. */
static bool PatchTest_PrepareCandidate(const char *prepared, const char *source, const char *name)
{
	char manifest[PATCH_PATH_BYTES], text[64];
	size_t size = 0;
	ContentImport_Path(manifest, source, "track.ini");
	char *original = SDL_LoadFile(manifest, &size);
	const int length = SDL_snprintf(text, sizeof(text), "id = local:%s\n", name);
	CtrTest_WriteFile(manifest, text, (size_t)length);
	const bool ready = NativeTrackImport_Directory(prepared, source, name) == LNG_RESULT_OK;
	if (original != NULL) { CtrTest_WriteFile(manifest, original, size); }
	SDL_free(original);
	return ready;
}

/* The identity of the track in the folder `name`. */
static void PatchTest_Identity(const char *directory, const char *name, char identity[TRACK_PATCH_IDENTITY_BYTES])
{
	char path[PATCH_PATH_BYTES];
	ContentImport_Path(path, directory, name);
	struct NativeTrackRegistry *registry = TrackPair_Read(path, name);
	const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(registry, NATIVE_TRACK_CUSTOM_ID_BASE);
	SDL_strlcpy(identity, track != NULL ? track->identity : "", TRACK_PATCH_IDENTITY_BYTES);
	NativeTrackRegistry_Destroy(registry);
}

static void PatchTest_Review(const char *root, const char *source)
{
	CTR_TEST_SECTION("prepared patch review transaction");
	char assets[PATCH_PATH_BYTES], work[PATCH_PATH_BYTES], prepared[PATCH_PATH_BYTES], library[PATCH_PATH_BYTES];
	ContentImport_Path(assets, root, "review-assets");
	ContentImport_Path(work, assets, ".import-review");
	ContentImport_Path(prepared, work, "prepared");
	ContentImport_Path(library, assets, "tracks");
	SDL_CreateDirectory(prepared);
	CTR_TEST_CHECK(PatchTest_PrepareCandidate(prepared, source, "candidate"),
	               "a validated candidate can be prepared outside the live library");
	memset(&s_contentImportJob, 0, sizeof(s_contentImportJob));
	s_contentImportJob.reviewReady = 1;
	s_contentImportJob.resultCount = 1;
	SDL_strlcpy(s_contentImportJob.assets, assets, sizeof(s_contentImportJob.assets));
	SDL_strlcpy(s_contentImportJob.work, work, sizeof(s_contentImportJob.work));
	SDL_PathInfo info;
	CTR_TEST_CHECK(NativeContentImport_ReviewDirectory() != NULL && !SDL_GetPathInfo(library, &info),
	               "prepared candidates are visible to review but not installed");
	CTR_TEST_CHECK(NativeContentImport_ReviewDiscard() && !SDL_GetPathInfo(work, &info) && !SDL_GetPathInfo(library, &info),
	               "discard removes only the temporary import and does not create the library");
	SDL_CreateDirectory(prepared);
	CTR_TEST_CHECK(PatchTest_PrepareCandidate(prepared, source, "candidate"),
	               "a second candidate can be prepared after discard");
	CTR_TEST_CHECK(PatchTest_PrepareCandidate(prepared, source, "other"),
	               "a second candidate is available for music exchange");
	CTR_TEST_CHECK(PatchTest_PrepareCandidate(prepared, source, "discard"),
	               "a third candidate can be excluded while retaining its music");
	char sca[PATCH_PATH_BYTES];
	ContentImport_Path(sca, prepared, "candidate/track.xa");
	CtrTest_WriteFile(sca, "first", 5);
	ContentImport_Path(sca, prepared, "candidate/track-final.xa");
	CtrTest_WriteFile(sca, "last", 4);
	ContentImport_Path(sca, prepared, "other/track.sca");
	CtrTest_WriteFile(sca, "second", 6);
	ContentImport_Path(sca, prepared, "discard/track.sca");
	CtrTest_WriteFile(sca, "excluded music", 14);
	s_contentImportJob.reviewReady = 1;
	s_contentImportJob.resultCount = 3;
	SDL_strlcpy(s_contentImportJob.work, work, sizeof(s_contentImportJob.work));
	CTR_TEST_CHECK(NativeContentImport_ReviewSetMusic("local:candidate", "local:discard") &&
	               NativeContentImport_ReviewSetMusic("local:other", "local:candidate"),
	               "review can select music from other candidates");
	CTR_TEST_CHECK(NativeContentImport_ReviewSetIncluded("local:discard", 0) &&
	               !NativeContentImport_ReviewIncluded("local:discard"), "a candidate can be excluded without deleting its files");
	CTR_TEST_CHECK(NativeContentImport_ReviewSetIncluded("local:candidate", 0) && NativeContentImport_ReviewSetIncluded("local:other", 0) &&
	               NativeContentImport_ReviewCommit() != LNG_RESULT_OK && NativeContentImport_ReviewDirectory() != NULL,
	               "publishing no tracks fails while retaining the review");
	CTR_TEST_CHECK(NativeContentImport_ReviewSetIncluded("local:candidate", 1) && NativeContentImport_ReviewSetIncluded("local:other", 1),
	               "excluded candidates can be reselected");
	CTR_TEST_CHECK(NativeContentImport_ReviewCommit() == LNG_RESULT_OK && SDL_GetPathInfo(library, &info) && !SDL_GetPathInfo(work, &info),
	               "confirm publishes the candidate and removes the temporary import");
	ContentImport_Path(sca, library, "candidate/track.sca");
	size_t musicSize = 0;
	char *musicBytes = SDL_LoadFile(sca, &musicSize);
	CTR_TEST_CHECK(musicBytes != NULL && musicSize == 14 && memcmp(musicBytes, "excluded music", 14) == 0,
	               "music from an excluded candidate is copied into the installed track");
	SDL_free(musicBytes);
	ContentImport_Path(sca, library, "discard");
	CTR_TEST_CHECK(!SDL_GetPathInfo(sca, &info), "the excluded candidate is not published");
	ContentImport_Path(sca, library, "candidate/track.xa");
	CTR_TEST_CHECK(!SDL_GetPathInfo(sca, &info), "an SCA selection replaces the original XA pair");
	ContentImport_Path(sca, library, "other/track.sca");
	CTR_TEST_CHECK(!SDL_GetPathInfo(sca, &info), "an XA selection replaces the original bank");
	ContentImport_Path(sca, library, "other/track-final.xa");
	musicBytes = SDL_LoadFile(sca, &musicSize);
	CTR_TEST_CHECK(musicBytes && musicSize == 4 && !memcmp(musicBytes, "last", 4), "the final lap follows the normal stream");
	SDL_free(musicBytes);
	ContentImport_Path(sca, library, "other/track.xa");
	musicBytes = SDL_LoadFile(sca, &musicSize);
	CTR_TEST_CHECK(musicBytes != NULL && musicSize == 5 && memcmp(musicBytes, "first", 5) == 0,
	               "crossed selections do not overwrite their staged sources");
	SDL_free(musicBytes);
	struct NativeTrackRegistry *published = NativeTrackLibrary_Scan(library, NULL);
	int candidateLevel;
	const struct NativeTrackMetadata *candidate = NativeTrackRegistry_Find(published, "local:candidate", &candidateLevel) ?
	    NativeTrackRegistry_Get(published, candidateLevel) : NULL;
	CTR_TEST_CHECK(candidate != NULL && candidate->music != NULL && strcmp(candidate->music, "custom") == 0,
	               "the installed manifest stores only custom, not the source identity");
	NativeTrackRegistry_Destroy(published);
	CTR_TEST_CHECK(NativeContentImport_ReviewDirectory() == NULL, "a committed review cannot be committed twice");
	memset(&s_contentImportJob, 0, sizeof(s_contentImportJob));
	ContentImport_Path(assets, root, "folder-review-assets");
	SDL_CreateDirectory(assets);
	ContentImport_Path(library, assets, "tracks");
	CTR_TEST_CHECK(NativeContentImport_PrepareFolder(assets, source, NULL) == LNG_RESULT_OK && NativeContentImport_ReviewDirectory() != NULL &&
	               !SDL_GetPathInfo(library, &info), "folder imports also prepare without publishing");
	CTR_TEST_CHECK(NativeContentImport_ReviewDiscardStart(), "discarding a folder import starts background cleanup");
	int discardResult;
	while ((discardResult = NativeContentImport_Poll()) == 0) { SDL_Delay(1); }
	CTR_TEST_CHECK(discardResult == 1 && NativeContentImport_ReviewDirectory() == NULL &&
	               SDL_GetPathInfo(source, &info) && !SDL_GetPathInfo(library, &info),
	               "background cleanup removes the review and preserves the user's source");
	CTR_TEST_CHECK(NativeContentImport_PrepareFolder(assets, source, NULL) == LNG_RESULT_OK, "a discarded folder can be prepared again");
	struct NativeTrackRegistry *registry = NativeTrackLibrary_Scan(NativeContentImport_ReviewDirectory(), NULL);
	const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(registry, NATIVE_TRACK_CUSTOM_ID_BASE);
	CTR_TEST_CHECK(NativeTrackLibrary_SetMusic(track, -1, 1), "review saves music in the candidate manifest");
	char identity[256];
	SDL_strlcpy(identity, track != NULL ? track->identity : "", sizeof(identity));
	CTR_TEST_CHECK(NativeTrackLibrary_SetDetails(track, "Edited Circuit", "Example Author") && NativeTrackLibrary_Reload(registry, track),
	               "review can edit candidate title and attribution");
	track = NativeTrackRegistry_Get(registry, NATIVE_TRACK_CUSTOM_ID_BASE);
	CTR_TEST_CHECK(NativeTrackRegistry_Count(registry) == 1 && strcmp(track->identity, identity) == 0 && strcmp(track->title, "Edited Circuit") == 0 &&
	               track->author != NULL && strcmp(track->author, "Example Author") == 0,
	               "reloading shows both values under the same identity");
	CTR_TEST_CHECK(NativeTrackLibrary_SetDetails(track, "Renamed Circuit", "") && NativeTrackLibrary_Reload(registry, track),
	               "editing again replaces the staged metadata and may clear the author");
	track = NativeTrackRegistry_Get(registry, NATIVE_TRACK_CUSTOM_ID_BASE);
	CTR_TEST_CHECK(strcmp(track->title, "Renamed Circuit") == 0 && track->author == NULL,
	               "replacement keeps the manifest readable without an author");
	CTR_TEST_CHECK(!NativeTrackLibrary_SetDetails(track, "Invalid\nTitle", ""), "metadata cannot inject extra manifest lines");
	CTR_TEST_CHECK(!NativeTrackLibrary_SetDetails(track, "Title", "   "), "whitespace-only attribution cannot produce an invalid manifest");
	NativeTrackRegistry_Destroy(registry);
	CTR_TEST_CHECK(NativeContentImport_ReviewCommitStart(), "confirmation starts a background installation");
	int result;
	while ((result = NativeContentImport_Poll()) == 0) { SDL_Delay(1); }
	struct NativeTrackRegistry *installed = NativeContentImport_TakeRegistry();
	CTR_TEST_CHECK(result == 1 && installed != NULL && NativeTrackRegistry_Count(installed) == 1 &&
	               SDL_GetPathInfo(library, &info), "background confirmation publishes and scans the folder import");
	NativeTrackRegistry_Destroy(installed);
	CTR_TEST_CHECK(NativeContentImport_PrepareFolder(assets, source, NULL) == LNG_RESULT_OK,
	               "another folder import can be reviewed after installation");
	CTR_TEST_CHECK(!NativeContentImport_ReviewIncluded(identity), "a track already installed starts out excluded");
	CTR_TEST_CHECK(NativeContentImport_ReviewSetIncluded(identity, 1) && NativeContentImport_ReviewIncluded(identity), "but can still be included");
	const char *reviewDirectory = NativeContentImport_ReviewDirectory();
	registry = NativeTrackLibrary_Scan(reviewDirectory, NULL);
	track = NativeTrackRegistry_Get(registry, NATIVE_TRACK_CUSTOM_ID_BASE);
	CTR_TEST_CHECK(track != NULL && NativeTrackRegistry_Count(registry) == 1 &&
	               strncmp(track->levPath, reviewDirectory, strlen(reviewDirectory)) == 0 &&
	               strcmp(track->title, "Renamed Circuit") != 0,
	               "a later review scans the new temporary import, not the previously installed library");
	NativeTrackRegistry_Destroy(registry);
	CTR_TEST_CHECK(NativeContentImport_ReviewDiscard(), "the later review can be discarded independently");
	memset(&s_contentImportJob, 0, sizeof(s_contentImportJob));
}

/* The fixture's custom circuit stored in an arena slot, as CTR Unlimited does (skull_rock LOD 3). */
enum { PATCH_TEST_ARENA_CIRCUIT = PATCH_TRACK_COUNT + 3 * PATCH_ARENA_LODS + 2 };

/* A minimal valid LEV/VRM pair. */
static void PatchTest_WritePair(const char *directory, unsigned char levVariant, unsigned char vrmVariant)
{
	unsigned char lev[4 + NATIVE_TRACK_LEV_HEADER_MIN_BYTES + 8] = {0};
	unsigned char *payload = lev + 4;
	CtrTest_PutLE32(lev, NATIVE_TRACK_LEV_HEADER_MIN_BYTES);
	payload[0] = 4;
	payload[4] = levVariant;
	payload[NATIVE_TRACK_LEV_HEADER_MIN_BYTES] = 4;
	unsigned char vrm[36] = {0x20, 0, 0, 0, 24};
	vrm[24] = 2;
	vrm[26] = 1;
	vrm[28] = vrmVariant;
	char path[PATCH_PATH_BYTES];
	SDL_CreateDirectory(directory);
	ContentImport_Path(path, directory, "data.lev");
	CtrTest_WriteFile(path, lev, sizeof(lev));
	ContentImport_Path(path, directory, "data.vrm");
	CtrTest_WriteFile(path, vrm, sizeof(vrm));
}

static void PatchTest_Collect(const char *root)
{
	CTR_TEST_SECTION("detect only modified single-player circuit pairs");
	struct ContentImportJob job = {0};
	SDL_strlcpy(job.name, "Example", sizeof(job.name));
	for (int side = 0; side < 2; side++)
	{
		for (int i = 0; i < PATCH_PAIR_COUNT; i++)
		{
			char relative[180], directory[PATCH_PATH_BYTES], pairDirectory[96], name[64];
			TrackSlots_PairNames(i, pairDirectory, sizeof(pairDirectory), name, sizeof(name));
			SDL_snprintf(relative, sizeof(relative), "%s/levels/%s", side ? "patched" : "original", pairDirectory);
			ContentImport_Path(directory, root, relative);
			unsigned char lev = 0, vrm = 0;
			if (side && i == 0) { lev = 17; }
			if (side && i == 1) { lev = 29; vrm = 77; }
			/* island1 is only retextured. */
			if (side && i == 3) { vrm = 91; }
			if (side && i == PATCH_TEST_ARENA_CIRCUIT) { lev = 43; }
			PatchTest_WritePair(directory, lev, vrm);
		}
	}
	char cloneSource[PATCH_PATH_BYTES], cloneTarget[PATCH_PATH_BYTES];
	ContentImport_Path(cloneSource, root, "patched/levels/tracks/proto8/1P/data.lev");
	ContentImport_Path(cloneTarget, root, "patched/levels/tracks/desert2/1P/data.lev");
	CTR_TEST_CHECK(SDL_CopyFile(cloneSource, cloneTarget), "duplicate fixture copies the modified LEV");
	ContentImport_Path(cloneSource, root, "patched/levels/tracks/proto8/1P/data.vrm");
	ContentImport_Path(cloneTarget, root, "patched/levels/tracks/desert2/1P/data.vrm");
	CTR_TEST_CHECK(SDL_CopyFile(cloneSource, cloneTarget), "duplicate fixture copies the matching VRM");
	int accepted[] = {0};
	CTR_TEST_CHECK(TrackSlots_DuplicatePair("", 2, accepted, 1) < 0, "unreadable comparisons are reported as errors");
	char patchedRoot[PATCH_PATH_BYTES];
	ContentImport_Path(patchedRoot, root, "patched/levels");
	CTR_TEST_CHECK(TrackSlots_DuplicatePair(patchedRoot, 2, accepted, 1) == 1, "matching LEV and VRM are detected as duplicates");
	ContentImport_Path(cloneTarget, root, "patched/levels/tracks/desert2/1P/data.vrm");
	unsigned char differentVrm[] = {1, 2, 3};
	CtrTest_WriteFile(cloneTarget, differentVrm, sizeof(differentVrm));
	CTR_TEST_CHECK(TrackSlots_DuplicatePair(patchedRoot, 2, accepted, 1) == 0, "matching geometry with different textures remains distinct");
	CTR_TEST_CHECK(SDL_CopyFile(cloneSource, cloneTarget), "duplicate fixture restores the matching VRM");
	int count = 0;
	unsigned char credits[] = "created by Example Author";
	struct PatchMusic music = {.menu = {credits, sizeof(credits)}};
	struct TrackOrigins origins = {0};
	enum ExpandedLngString error = TrackAttempt_NamedLevels(job.name, &job.cancel, root, &count, &music, &origins);
	if (error != LNG_RESULT_OK) { printf("Discovery error: %d\n", error); }
	CTR_TEST_CHECK(error == LNG_RESULT_OK && count == 3, "identical LEV/VRM pairs are imported once while distinct pairs remain separate");
	char candidate[PATCH_PATH_BYTES];
	SDL_PathInfo candidateInfo;
	ContentImport_Path(candidate, root, "prepared/Example-island1");
	CTR_TEST_CHECK(!SDL_GetPathInfo(candidate, &candidateInfo), "a circuit with only a changed VRM is a retexture, not a track");
	ContentImport_Path(candidate, root, "prepared/Example-skull_rock-lod3");
	CTR_TEST_CHECK(SDL_GetPathInfo(candidate, &candidateInfo), "a changed LEV in an arena LOD slot is a track candidate");
	char prepared[PATCH_PATH_BYTES];
	ContentImport_Path(prepared, root, "prepared");
	char reviewSource[PATCH_PATH_BYTES];
	ContentImport_Path(reviewSource, prepared, "Example-proto8");
	PatchTest_Review(root, reviewSource);
	char manifest[PATCH_PATH_BYTES];
	CTR_TEST_CHECK(origins.count == 3 && origins.items[0].vrm[0] == TrackSlots_VrmOfPair(0),
	               "each prepared circuit remembers the VRM file it was found in");
	CTR_TEST_CHECK(TrackComplete_Titles(&origins, prepared, &music, NULL, &job.cancel) == LNG_RESULT_OK,
	               "titles are completed for the prepared circuits");
	ContentImport_Path(manifest, prepared, "Example-proto8");
	struct NativeTrackRegistry *uncredited = TrackPair_Read(manifest, "Example-proto8");
	const struct NativeTrackMetadata *proto8 = NativeTrackRegistry_Get(uncredited, NATIVE_TRACK_CUSTOM_ID_BASE);
	CTR_TEST_CHECK(proto8 != NULL && proto8->author == NULL, "global credits are not attributed to multiple imported circuits");
	NativeTrackRegistry_Destroy(uncredited);
	struct NativeTrackScanResult scan;
	struct NativeTrackRegistry *registry = NativeTrackLibrary_Scan(prepared, &scan);
	CTR_TEST_CHECK(registry != NULL && scan.installed == 3 && scan.rejected == 0,
	               "detected pairs pass through the existing validated local importer");
	NativeTrackRegistry_Destroy(registry);
	char library[PATCH_PATH_BYTES], source[PATCH_PATH_BYTES];
	ContentImport_Path(library, root, "installed");
	ContentImport_Path(source, prepared, "Example-proto9");
	CTR_TEST_CHECK(NativeTrackImport_Directory(library, source, "Example-proto9") == LNG_RESULT_OK,
	               "the publication conflict fixture is installed");
	CTR_TEST_CHECK(TrackInstall_Prepared(&job.tracks, &job.cancel, prepared, library) != LNG_RESULT_OK,
	               "an import cannot overwrite an installed circuit");
	registry = NativeTrackLibrary_Scan(library, &scan);
	char proto9[TRACK_PATCH_IDENTITY_BYTES];
	PatchTest_Identity(prepared, "Example-proto9", proto9);
	CTR_TEST_CHECK(registry != NULL && scan.installed == 1 && strncmp(proto9, "track:", strlen("track:")) == 0 &&
	               NativeTrackRegistry_Find(registry, proto9, NULL),
	               "a multi-circuit conflict preserves existing content and rolls back newly published tracks");
	NativeTrackRegistry_Destroy(registry);
	SDL_SetAtomicInt(&job.cancel, 1);
	CTR_TEST_CHECK(TrackAttempt_NamedLevels(job.name, &job.cancel, root, &count, NULL, NULL) == LNG_EXPANDED_PATCH_CANCELLED, "cancellation stops circuit discovery");
	SDL_SetAtomicInt(&job.cancel, 0);
	NativeExternalFile_RemoveTree(prepared);
	char originalLevels[PATCH_PATH_BYTES];
	ContentImport_Path(originalLevels, root, "original/levels");
	for (int i = 0; i < PATCH_PAIR_COUNT; i++)
	{
		for (int role = 0; role < 2; role++)
		{
			char original[PATCH_PATH_BYTES], patched[PATCH_PATH_BYTES];
			TrackSlots_PairFile(original, originalLevels, i, role ? "data.vrm" : "data.lev");
			TrackSlots_PairFile(patched, patchedRoot, i, role ? "data.vrm" : "data.lev");
			SDL_CopyFile(original, patched);
		}
	}
	CTR_TEST_CHECK(TrackAttempt_NamedLevels(job.name, &job.cancel, root, &count, NULL, NULL) == LNG_RESULT_OK && count == 0,
	               "unchanged circuits produce no candidates without preventing other detectors from running");
	char missing[PATCH_PATH_BYTES];
	ContentImport_Path(missing, root, "patched/levels/tracks/proto8/1P/data.vrm");
	SDL_RemovePath(missing);
	CTR_TEST_CHECK(TrackAttempt_NamedLevels(job.name, &job.cancel, root, &count, NULL, NULL) != LNG_RESULT_OK, "an incomplete extracted pair is an error, not a guessed match");
}

enum { PATCH_TEST_LEV_BYTES = 4 + NATIVE_TRACK_LEV_HEADER_MIN_BYTES + 8, PATCH_TEST_VRM_BYTES = 36, PATCH_TEST_BIG_ENTRIES = 16 };

static void PatchTest_LevBytes(unsigned char lev[PATCH_TEST_LEV_BYTES], unsigned char variant, bool model)
{
	memset(lev, 0, PATCH_TEST_LEV_BYTES);
	CtrTest_PutLE32(lev, NATIVE_TRACK_LEV_HEADER_MIN_BYTES);
	if (model)
	{
		/* Same relocation table as a LEV, with a racer's name and 0xffff marker. */
		memcpy(lev + 4, "hero", 4);
		lev[20] = lev[21] = 0xff;
		return;
	}
	lev[4] = 4;
	lev[8] = variant;
	lev[4 + NATIVE_TRACK_LEV_HEADER_MIN_BYTES] = 4;
}

/* A LEV whose two quadblocks each point at one texture layout; a tagged pointer is off by two. */
static void PatchTest_TexturedLevBytes(unsigned char lev[PATCH_TEST_LEV_BYTES], unsigned char variant, bool tagged)
{
	enum { MESH = 0x20, ARRAY = 0x40, BLOCKS = 2 };
	unsigned char *payload = lev + 4;
	memset(lev, 0, PATCH_TEST_LEV_BYTES);
	CtrTest_PutLE32(lev, NATIVE_TRACK_LEV_HEADER_MIN_BYTES);
	CtrTest_PutLE32(payload, MESH);
	CtrTest_PutLE32(payload + MESH, BLOCKS);
	CtrTest_PutLE32(payload + MESH + 12, ARRAY);
	for (int i = 0; i < BLOCKS; i++)
	{
		CtrTest_PutLE32(payload + ARRAY + i * LEV_QUADBLOCK_BYTES + LEV_QUADBLOCK_TEXTURES, 0x100 + (tagged ? 2 : 0));
	}
	payload[0x120] = variant;
}

static void PatchTest_VrmBytes(unsigned char vrm[PATCH_TEST_VRM_BYTES], unsigned char variant)
{
	memset(vrm, 0, PATCH_TEST_VRM_BYTES);
	vrm[0] = 0x20;
	vrm[4] = 24;
	vrm[24] = 2;
	vrm[26] = 1;
	vrm[28] = variant;
}

/* A BIGFILE of entry sizes and contents; each entry starts on its own sector. */
static void PatchTest_WriteBig(const char *path, const unsigned char *const *entries, const size_t *sizes, unsigned int count)
{
	unsigned char *big = SDL_calloc(1, PATCH_DISC_DATA_BYTES * (1 + (size_t)count));
	CtrTest_PutLE32(big + 4, count);
	for (unsigned int i = 0; i < count; i++)
	{
		CtrTest_PutLE32(big + 8 + i * 8, 1 + i);
		CtrTest_PutLE32(big + 12 + i * 8, (uint32_t)sizes[i]);
		memcpy(big + (1 + (size_t)i) * PATCH_DISC_DATA_BYTES, entries[i], sizes[i]);
	}
	CtrTest_WriteFile(path, big, PATCH_DISC_DATA_BYTES * (1 + (size_t)count));
	SDL_free(big);
}

enum { PATCH_TEST_ROUTE_CODE = 0x100, PATCH_TEST_ROUTE_ORDER = 0x40, PATCH_TEST_ROUTE_LENGTHS = 0x60,
       PATCH_TEST_ROUTE_NAMES = 0x80, PATCH_TEST_ROUTE_STRING = 0xf0, PATCH_TEST_ROUTE_BYTES = 0x200 };

/* An ADVC.BIN with the title lookup and the routine that builds the route. */
static void PatchTest_RouteBytes(unsigned char advc[PATCH_TEST_ROUTE_BYTES])
{
	memset(advc, 0, PATCH_TEST_ROUTE_BYTES);
	static const uint32_t lookup[] = {0x3c04807f, 0, 0, 0x3c02807f, 0x24421000 + PATCH_TEST_ROUTE_ORDER, 0x01021021, 0x90420000,
	                                  0x24841000 + PATCH_TEST_ROUTE_NAMES, 0x00021080};
	for (size_t i = 0; i < SDL_arraysize(lookup); i++) { CtrTest_PutLE32(advc + i * 4, lookup[i]); }
	for (int i = 0; i < ADVC_SELECTIONS; i++)
	{
		advc[PATCH_TEST_ROUTE_ORDER + i] = (unsigned char)i;
		CtrTest_PutLE32(advc + PATCH_TEST_ROUTE_NAMES + i * 4, s_patchAdvcBase + PATCH_TEST_ROUTE_STRING);
	}
	advc[PATCH_TEST_ROUTE_STRING] = 'A';
	for (size_t i = 0; i < SDL_arraysize(s_advcRouteCode); i++) { CtrTest_PutLE32(advc + PATCH_TEST_ROUTE_CODE + i * 4, s_advcRouteCode[i]); }
	CtrTest_PutLE32(advc + PATCH_TEST_ROUTE_CODE + ADVC_ROUTE_LENGTHS_UPPER * 4, 0x3c0d807f);
	CtrTest_PutLE32(advc + PATCH_TEST_ROUTE_CODE + ADVC_ROUTE_LENGTHS_LOWER * 4, 0x25ad1000 + PATCH_TEST_ROUTE_LENGTHS);
	CtrTest_PutLE32(advc + PATCH_TEST_ROUTE_CODE + ADVC_ROUTE_ORDER_UPPER * 4, 0x3c0b807f);
	CtrTest_PutLE32(advc + PATCH_TEST_ROUTE_CODE + ADVC_ROUTE_ORDER_LOWER * 4, 0x256b1000 + PATCH_TEST_ROUTE_ORDER);
	static const unsigned char lengths[ADVC_ROUTE_HUBS] = {5, 5, 5, 5, 1};
	memcpy(advc + PATCH_TEST_ROUTE_LENGTHS, lengths, sizeof(lengths));
}

/* Loads the racer of a boss the way the menus with and without skins do. */
static void PatchTest_AdventureBosses(void)
{
	CTR_TEST_SECTION("who races as an adventure's bosses");
	enum { CODE = 0x40, RACERS = 0x100, SKINS = 0x110, BYTES = 0x200 };
	static const unsigned char racers[ADVC_ROUTE_HUBS] = {8, 5, 9, 11, 15}, worn[ADVC_ROUTE_HUBS] = {1, 0, 0, 0, 0};
	static const uint32_t skinless[] = {0x3c03807f, 0x24631000 + RACERS, 0x00431021, 0x9046ffeb, 0xa60664e6};
	static const uint32_t skinned[] = {0x2652ffeb, 0x3c02807f, 0x24421000 + RACERS, 0x02421021, 0x90440000,
	                                   0x3c02807f, 0x24421000 + SKINS, 0x02429021, 0x92450000, 0xa60464e6};
	unsigned char advc[BYTES] = {0};
	struct PatchMusic music = {.loaderTitles = {advc, sizeof(advc)}};
	const unsigned char *tables[ADVC_BOSS_TABLES];
	static struct ContentImportJob job = {.name = "No_Campaign"};
	struct XdeltaRun run = {.job = &job, .music = &music};
	CTR_TEST_CHECK(XdeltaAdventure_Campaign(&run) == LNG_RESULT_OK && !job.adventureFound && job.adventure.name[0] == '\0' &&
	               job.adventure.bosses[0].character == 0, "a missing campaign skips its name and boss tables");
	memcpy(advc + RACERS, racers, sizeof(racers));
	memcpy(advc + SKINS, worn, sizeof(worn));
	struct NativeCharacterImport *batch = NativeCharacterImport_Create(TestRetailSource);
	if (batch == NULL) { CtrTest_Bail("cannot allocate the boss fixture"); }
	batch->count = 3;
	for (int i = 0; i < 3; i++)
	{
		struct CharacterImportItem *item = &batch->items[i];
		item->appended = i != 0;
		item->entry = i;
		item->candidate.sourceID = item->appended ? NATIVE_CHARACTER_IMPORT_NO_SOURCE : racers[2];
		SDL_snprintf(item->candidate.metadata.identity, sizeof(item->candidate.metadata.identity), "test:%d", i);
	}
	struct NativeImportAdventure adventure;
	XdeltaAdventure_FindBosses(&music, batch, &adventure);
	CTR_TEST_CHECK(adventure.bosses[0].character == -1 && adventure.bosses[0].identity[0] == '\0', "bosses no routine picks are unknown");
	for (size_t i = 0; i < SDL_arraysize(skinless); i++) { CtrTest_PutLE32(advc + CODE + i * 4, skinless[i]); }
	XdeltaAdventure_FindBosses(&music, batch, &adventure);
	CTR_TEST_CHECK(adventure.bosses[0].character == racers[0] && adventure.bosses[0].identity[0] == '\0', "a boss is a retail racer");
	CTR_TEST_CHECK(adventure.bosses[2].character == racers[2] && strcmp(adventure.bosses[2].identity, "test:0") == 0, "or the character that replaces one");
	for (size_t i = 0; i < SDL_arraysize(skinned); i++) { CtrTest_PutLE32(advc + CODE + i * 4, skinned[i]); }
	CTR_TEST_CHECK(PatchAdvc_BossTables(&music.loaderTitles, tables) == 2 && memcmp(tables[0], racers, sizeof(racers)) == 0 &&
	               memcmp(tables[1], worn, sizeof(worn)) == 0, "a menu with skins has a table for them");
	const struct AdvcSkins skins = {.racer = {8, 8}, .skin = {0, 3}, .count = 2};
	CTR_TEST_CHECK(XdeltaAdventure_SkinCharacter(batch, &skins, 8, 1) == NativeCharacterImport_Get(batch, 2) &&
	               XdeltaAdventure_SkinCharacter(batch, &skins, 8, 2) == NULL, "which counts the skins a racer has");
	advc[RACERS] = ADVC_SKIN_RACERS;
	CTR_TEST_CHECK(PatchAdvc_BossTables(&music.loaderTitles, tables) == 0, "a table of anything but racers is refused");
	NativeCharacterImport_Destroy(batch);
}

static void PatchTest_AdventureRoute(void)
{
	CTR_TEST_SECTION("the order an adventure plays its selections");
	unsigned char advc[PATCH_TEST_ROUTE_BYTES];
	PatchTest_RouteBytes(advc);
	struct PatchMusicBytes bytes = {advc, sizeof(advc)};
	static const int expected[NATIVE_IMPORT_ADVENTURE_STOPS] = {0, 1, 2, 3, 21, 4, 5, 6, 7, 22, 8, 9, 10, 11, 23, 12, 13, 14, 15, 24, 25};
	int route[NATIVE_IMPORT_ADVENTURE_STOPS];
	CTR_TEST_CHECK(PatchAdvc_Route(&bytes, route) && memcmp(route, expected, sizeof(expected)) == 0, "each hub's races come before its boss");
	advc[PATCH_TEST_ROUTE_LENGTHS + 1] = 4;
	CTR_TEST_CHECK(!PatchAdvc_Route(&bytes, route), "hubs unlike the retail ones are not an adventure the game can play");
	PatchTest_RouteBytes(advc);
	advc[PATCH_TEST_ROUTE_CODE + ADVC_ROUTE_ORDER_LOWER * 4] ^= 4;
	CTR_TEST_CHECK(!PatchAdvc_Route(&bytes, route), "a route for another table is not the menu's");
	PatchTest_RouteBytes(advc);
	advc[PATCH_TEST_ROUTE_CODE + 20 * 4] ^= 1;
	CTR_TEST_CHECK(!PatchAdvc_Route(&bytes, route), "nor is one built by another routine");
}

/* A loader that gives each selection the files of the circuit slot `slots` names. */
static void PatchTest_LoaderBytes(unsigned char *exe, const unsigned char slots[ADVC_SELECTIONS])
{
	const size_t init = 0x23e40, arrays = 0x24000;
	memcpy(exe, "PS-X EXE", 8);
	CtrTest_PutLE32(exe + 24, UINT32_C(0x80010000));
	CtrTest_PutLE32(exe + 28, PATCH_MUSIC_SONG_TABLE + 32 - PATCH_MUSIC_EXE_HEADER);
	CtrTest_PutLE32(exe + init, UINT32_C(0x24a53800));
	CtrTest_PutLE32(exe + init + 16, UINT32_C(0x3c058003));
	CtrTest_PutLE32(exe + init + 20, UINT32_C(0x2406001c));
	CtrTest_PutLE32(exe + init + 24, UINT32_C(0x24a53820));
	CtrTest_PutLE32(exe + init + 28, UINT32_C(0x0c01df2e));
	CtrTest_PutLE32(exe + init + 32, UINT32_C(0x27a40018));
	CtrTest_PutLE32(exe + PATCH_MUSIC_LOADER_START + 8, UINT32_C(0x9046001c));
	CtrTest_PutLE32(exe + PATCH_MUSIC_LOADER_START + 16, UINT32_C(0x0c00cb4c));
	for (int i = 0; i < ADVC_SELECTIONS; i++)
	{
		exe[arrays + i] = (unsigned char)(slots[i] * PATCH_FILES_PER_GROUP);
		exe[arrays + 32 + i] = (unsigned char)(slots[i] * PATCH_FILES_PER_GROUP + 1);
	}
}

/* Two selections load custom tracks that share a VRM; a boss repeats the second; the rest stay retail. */
static void PatchTest_Adventure(const char *root)
{
	PatchTest_AdventureRoute();
	PatchTest_AdventureBosses();
	CTR_TEST_SECTION("the tracks an adventure plays");
	enum { ENTRIES = PATCH_TRACK_COUNT * PATCH_FILES_PER_GROUP, RETAIL_SLOT = 3 };
	char work[PATCH_PATH_BYTES], prepared[PATCH_PATH_BYTES], path[PATCH_PATH_BYTES];
	ContentImport_Path(work, root, "adventure-work");
	ContentImport_Path(prepared, work, "prepared");
	SDL_CreateDirectory(prepared);
	unsigned char vrm[PATCH_TEST_VRM_BYTES], retailLev[PATCH_TEST_LEV_BYTES], customLev[2][PATCH_TEST_LEV_BYTES];
	PatchTest_VrmBytes(vrm, 11);
	PatchTest_LevBytes(retailLev, 20, false);
	const unsigned char *entries[ENTRIES];
	size_t sizes[ENTRIES];
	for (int i = 0; i < ENTRIES; i++)
	{
		entries[i] = i % 2 == 0 ? vrm : retailLev;
		sizes[i] = i % 2 == 0 ? sizeof(vrm) : sizeof(retailLev);
	}
	ContentImport_Path(path, work, "original.big");
	PatchTest_WriteBig(path, entries, sizes, ENTRIES);
	static const char *const names[] = {"first", "second"};
	for (int i = 0; i < 2; i++)
	{
		char track[PATCH_PATH_BYTES];
		PatchTest_LevBytes(customLev[i], (unsigned char)(21 + i), false);
		entries[i * PATCH_FILES_PER_GROUP + 1] = customLev[i];
		ContentImport_Path(track, prepared, names[i]);
		SDL_CreateDirectory(track);
		ContentImport_Path(path, track, "track.lev");
		CtrTest_WriteFile(path, customLev[i], sizeof(customLev[i]));
		ContentImport_Path(path, track, "track.vrm");
		CtrTest_WriteFile(path, vrm, sizeof(vrm));
	}
	ContentImport_Path(path, work, "patched.big");
	PatchTest_WriteBig(path, entries, sizes, ENTRIES);

	unsigned char slots[ADVC_SELECTIONS], advc[PATCH_TEST_ROUTE_BYTES];
	for (int i = 0; i < ADVC_SELECTIONS; i++) { slots[i] = (unsigned char)(i < PATCH_TRACK_COUNT ? i : RETAIL_SLOT); }
	slots[ADVC_FIRST_BOSS_LEVEL] = 1;
	unsigned char *exe = calloc(1, PATCH_MUSIC_SONG_TABLE + 32);
	if (exe == NULL) { CtrTest_Bail("cannot allocate the loader fixture"); }
	PatchTest_LoaderBytes(exe, slots);
	PatchTest_RouteBytes(advc);
	struct PatchMusic music = {.exe = {exe, PATCH_MUSIC_SONG_TABLE + 32}, .loaderTitles = {advc, sizeof(advc)}};
	SDL_AtomicInt cancel = {0};
	struct NativeImportAdventure adventure = {0};
	const struct NativeImportAdventureTrack *stops = adventure.stops;
	CTR_TEST_CHECK(XdeltaAdventure_Find(&music, work, &cancel, &adventure), "an adventure whose tracks are all known is found");
	CTR_TEST_CHECK(stops[0].retailLevel < 0 && strcmp(stops[0].identity, "local:first") == 0 && strcmp(stops[1].identity, "local:second") == 0,
	               "tracks that share a VRM are told apart");
	CTR_TEST_CHECK(stops[4].retailLevel < 0 && strcmp(stops[4].identity, "local:second") == 0, "a boss can repeat a track");
	CTR_TEST_CHECK(stops[2].retailLevel == 2 && stops[NATIVE_IMPORT_ADVENTURE_STOPS - 1].retailLevel == RETAIL_SLOT, "an untouched circuit stays the retail one");
	ContentImport_Path(path, prepared, "second");
	NativeExternalFile_RemoveTree(path);
	CTR_TEST_CHECK(!XdeltaAdventure_Find(&music, work, &cancel, &adventure), "a track that was not imported leaves no adventure to offer");
	free(exe);
}

/* The same track from two patches, and two versions of one patch's track. */
static void PatchTest_InstalledCopies(const char *root)
{
	CTR_TEST_SECTION("tracks the library already has");
	static struct ContentImportJob job;
	char work[PATCH_PATH_BYTES], prepared[PATCH_PATH_BYTES], library[PATCH_PATH_BYTES], path[PATCH_PATH_BYTES];
	ContentImport_Path(job.assets, root, "copies-assets");
	ContentImport_Path(library, job.assets, "tracks");
	ContentImport_Path(job.work, root, "copies-work");
	ContentImport_Path(prepared, job.work, "prepared");
	static const char *const sources[] = {"same", "updated"};
	for (int i = 0; i < 2; i++)
	{
		ContentImport_Path(work, root, sources[i]);
		PatchTest_WritePair(work, 50, (unsigned char)(60 + i));
	}
	ContentImport_Path(path, root, "same");
	CTR_TEST_CHECK(NativeTrackImport_Directory(library, path, "Old-space") == LNG_RESULT_OK, "a track is installed");
	CTR_TEST_CHECK(NativeTrackImport_Directory(prepared, path, "New-space") == LNG_RESULT_OK, "another patch has the same track");
	ContentImport_Path(path, root, "updated");
	CTR_TEST_CHECK(NativeTrackImport_Directory(prepared, path, "Old-space") == LNG_RESULT_OK, "and one named like the installed track");
	char same[TRACK_PATCH_IDENTITY_BYTES], updated[TRACK_PATCH_IDENTITY_BYTES];
	PatchTest_Identity(prepared, "New-space", same);
	PatchTest_Identity(prepared, "Old-space", updated);
	CTR_TEST_CHECK(same[0] != '\0' && strcmp(same, updated) != 0, "different files give different identities");
	s_minimapsPrepared = 0;
	ContentImport_PrepareReview(&job);
	CTR_TEST_CHECK(job.registry == NULL && s_minimapsPrepared == 0, "a review without track candidates skips the prepared directory");
	job.resultCount = 2;
	ContentImport_PrepareReview(&job);
	CTR_TEST_CHECK(s_minimapsPrepared == 2 && NativeTrackRegistry_Count(job.registry) == 2, "the job leaves the tracks scanned, with their minimaps");
	NativeTrackRegistry_Destroy(job.registry);
	CTR_TEST_CHECK(!TrackReview_Included(&job.tracks, same), "the installed track starts out excluded under any name");
	CTR_TEST_CHECK(TrackReview_Included(&job.tracks, updated),
	               "a new version is not taken for the one installed under its name");
	CTR_TEST_CHECK(TrackInstall_Prepared(&job.tracks, &job.cancel, prepared, library) == LNG_RESULT_OK, "the new version installs beside the old one");
	struct NativeTrackScanResult scan;
	struct NativeTrackRegistry *registry = NativeTrackLibrary_Scan(library, &scan);
	CTR_TEST_CHECK(scan.installed == 2 && scan.rejected == 0 && NativeTrackRegistry_Find(registry, same, NULL) &&
	               NativeTrackRegistry_Find(registry, updated, NULL), "and both keep their identity");
	NativeTrackRegistry_Destroy(registry);
}

static void PatchTest_AppendedMap(const char *root)
{
	CTR_TEST_SECTION("appended map icons and projection");
	enum { TABLE = 96, DEFS = 160, OFFSET = 64 };
	unsigned char rc[OFFSET + AM_PROJECTION + AM_PAIR] = "RC08";
	CtrTest_PutLE32(rc + 4, sizeof(rc));
	CtrTest_PutLE32(rc + AM_RC_DEFS, DEFS);
	CtrTest_PutLE32(rc + AM_RC_MAP, OFFSET);
	unsigned char *projection = rc + OFFSET;
	projection[0] = projection[2] = 100;
	projection[8] = 2;
	projection[10] = 1;
	for (unsigned i = 0; i < 2; i++)
	{
		unsigned char *icon = projection + AM_PROJECTION + i * AM_ICON;
		icon[0] = 'a' + i;
		CtrTest_PutLE32(icon + 16, UINT32_MAX);
		icon[24] = 2;
		icon[27] = 1;
		icon[29] = 1;
	}
	CTR_TEST_CHECK(!TrackAppended_MapPair(rc, sizeof(rc) - 1, OFFSET), "truncated icon pair rejected");
	unsigned char vrm[PATCH_TEST_VRM_BYTES];
	PatchTest_VrmBytes(vrm, 1);
	const unsigned char *entries[] = {vrm, rc};
	const size_t sizes[] = {sizeof(vrm), sizeof(rc)};
	char path[PATCH_PATH_BYTES];
	ContentImport_Path(path, root, "map.big");
	PatchTest_WriteBig(path, entries, sizes, 2);
	size_t bytes = PATCH_TEST_LEV_BYTES;
	unsigned char *lev = SDL_malloc(bytes);
	if (!lev) { CtrTest_Bail("map level"); }
	PatchTest_LevBytes(lev, 0, false);
	CtrTest_PutLE32(lev + 4 + AM_SPAWN, TABLE);
	CtrTest_PutLE32(lev + 4 + 16, DEFS + 4);
	TrackAppended_Map(path, 0, true, &lev, &bytes);
	CTR_TEST_CHECK(bytes == PATCH_TEST_LEV_BYTES, "another level's sidecar ignored");
	CtrTest_PutLE32(lev + 4 + 16, DEFS);
	TrackAppended_Map(path, 0, true, &lev, &bytes);
	struct NativeTrackMap image;
	if (!NativeTrackMap_Decode(&image, lev, bytes, vrm, sizeof(vrm))) { CtrTest_Bail("sidecar map decode"); }
	unsigned char *base = lev + 4;
	uint32_t payload = NativeBytes_ReadLE32(lev);
	unsigned relocated = 0;
	for (uint32_t j = 0; j < NativeBytes_ReadLE32(base + payload); j += 4)
	{
		relocated += NativeBytes_ReadLE32(base + payload + 4 + j) == AM_SPAWN;
	}
	CTR_TEST_CHECK(relocated == 1, "spawn pointer is relocated exactly once");
	uint32_t spawn = NativeBytes_ReadLE32(base + AM_SPAWN);
	uint32_t map = NativeBytes_ReadLE32(base + spawn + 4);
	CTR_TEST_CHECK(image.width == 2 && image.height == 2 && !memcmp(base + map, projection, AM_PROJECTION),
	               "sidecar projection and both texture halves survive");
	unsigned char *expanded = SDL_realloc(lev, bytes + AM_PAIR);
	if (!expanded) { CtrTest_Bail("inline map"); }
	lev = expanded;
	base = lev + 4;
	memmove(base + map + AM_PROJECTION + AM_PAIR, base + map + AM_PROJECTION, bytes - 4 - map - AM_PROJECTION);
	memcpy(base + map + AM_PROJECTION, projection + AM_PROJECTION, AM_PAIR);
	CtrTest_PutLE32(lev, NativeBytes_ReadLE32(lev) + AM_PAIR);
	bytes += AM_PAIR;
	base[NativeBytes_ReadLE32(base + AM_ICONS)] = 'x';
	TrackAppended_Map(path, 0, false, &lev, &bytes);
	CTR_TEST_CHECK(lev[4 + NativeBytes_ReadLE32(lev + 4 + AM_ICONS)] == 'a' &&
	               NativeTrackMap_Decode(&image, lev, bytes, vrm, sizeof(vrm)), "inline icons replace stale entries with retail IDs");
	SDL_free(lev);
}

static void PatchTest_RecordedMotion(void)
{
	CTR_TEST_SECTION("recorded pickup layout");
	struct RecordedActor items[RM_ITEMS] = {{.motion = {.kind = TRACK_MOTION_GUIDE, .count = RM_ROUTE_COUNT}}};
	RecordedMotion_PickupActors(items, 100, 200);
	CTR_TEST_CHECK(items[0].model == 100 && !items[0].motion.kind && !items[0].motion.count &&
	               items[RM_ITEMS - 1].model == 200, "a missing guide leaves only static pickups");
	unsigned char points[(RM_POOL + RM_MAIN) * RM_ROUTE_POINT] = {0};
	unsigned char *rows = points + RM_POOL * RM_ROUTE_POINT;
	for (unsigned i = 0; i < RM_MAIN; i++)
	{
		CtrTest_PutLE32(rows + i * RM_ROUTE_POINT, i % RM_ROW * 320);
	}
	CTR_TEST_CHECK(RecordedMotion_Grid(points, sizeof(points)) == rows &&
	               RecordedMotion_Point(rows, RM_MAIN) == points, "extra pickups use the separate spawn pool");
	CTR_TEST_CHECK(!RecordedMotion_Grid(points, sizeof(points) - 1), "missing pickup rejects the grid");
	unsigned char def[PROP_DEF] = {0}, hit[RM_BSP] = {0};
	RecordedMotion_Pickup(def, hit, rows + RM_ROUTE_POINT, RM_QUESTION);
	CTR_TEST_CHECK(NativeBytes_ReadLE32(def + 60) == RM_QUESTION && NativeBytes_ReadLE16(hit + 16) == 320 &&
	               NativeBytes_ReadLE16(hit + 18) == RM_CENTER && NativeBytes_ReadLE32(hit + 24) == RM_RADIUS * RM_RADIUS,
	               "retail touch bounds follow the crate");
	CTR_TEST_SECTION("recorded scenery pose conversion");
	unsigned char samples[2 * RM_SAMPLE] = {0};
	NativeBytes_WriteLE16(samples + 6, RM_ONE);
	NativeBytes_WriteLE16(samples + RM_SAMPLE, 400);
	NativeBytes_WriteLE16(samples + RM_SAMPLE + 10, RM_ONE);
	struct NativeTrackPose pose = {0};
	CTR_TEST_CHECK(RecordedMotion_Quaternion(&pose, samples, samples + RM_SAMPLE) &&
	               pose.position[0] == 200 && pose.rotation[0][2] == RM_ONE && pose.rotation[2][0] == -RM_ONE,
	               "half-ticks use normalized rotations and interpolated positions");
	memset(samples, 0, sizeof(samples));
	CTR_TEST_CHECK(!RecordedMotion_Quaternion(&pose, samples, samples), "zero-length rotations are rejected");
	unsigned char route[RM_ROUTE_COUNT * RM_ROUTE_POINT] = {0};
	for (int i = 0; i < RM_ROUTE_COUNT; i++) { CtrTest_PutLE32(route + i * RM_ROUTE_POINT + 8, i * 500); }
	CTR_TEST_CHECK(RecordedMotion_Route(route, sizeof(route)) == route, "guide route uses increasing distances");
	CTR_TEST_CHECK(!RecordedMotion_Route(route, sizeof(route) - 1), "truncated guide route rejected");
}

static void PatchTest_SharedRoad(void)
{
	CTR_TEST_SECTION("shared visibility masks on appended roads");
	enum { ARRAY = 0x200, BLOCKS = 5, MASK = 0x400, PVS = MASK + 4 };
	unsigned char payload[0x440] = {0};
	CtrTest_PutLE32(payload + 0x148, 2);
	CtrTest_PutLE32(payload + 0x14c, 0x180);
	CtrTest_PutLE32(payload + PVS + 4, MASK);
	for (int i = 0; i < BLOCKS; i++)
	{
		unsigned char *quad = payload + ARRAY + i * LEV_QUADBLOCK_BYTES;
		CtrTest_PutLE32(quad + 0x44, PVS);
		CtrTest_PutLE32(quad + LEV_QUADBLOCK_TEXTURES, 0x1a0);
		NativeBytes_WriteLE16(quad + 0x12, i == 3 ? 0x1040 : 0x1000);
		quad[0x3e] = i < 2 ? 0 : i == 4 ? 0xff : 1;
	}
	payload[MASK] = 1;
	CtrTest_PutLE32(payload + PVS + 4, MASK + 1);
	TrackAppended_RestoreRoad(payload, sizeof(payload), ARRAY, BLOCKS);
	CTR_TEST_CHECK(payload[MASK] == 1, "packed masks are left alone");
	CtrTest_PutLE32(payload + PVS + 4, MASK);
	TrackAppended_RestoreRoad(payload, sizeof(payload), ARRAY, BLOCKS);
	CTR_TEST_CHECK(payload[MASK] == 5, "only the absent road section becomes visible");
}

static void PatchTest_TaggedLev(void)
{
	CTR_TEST_SECTION("shared single-layout textures in a regular relocation map");
	enum { MESH = 0x20, LAYOUT = MESH + LEV_MESH_BYTES, BLOCK = 0x80, PAYLOAD = 0x200,
	       SLOT = BLOCK + LEV_QUADBLOCK_TEXTURES, LOW = BLOCK + LEV_LOW_TEXTURE };
	const uint32_t slots[] = {0, MESH + 12, SLOT, SLOT + 4, SLOT + 8, LOW};
	unsigned char file[PAYLOAD + 8 + sizeof(slots)] = {0};
	unsigned char *src = file + 4, *map = src + PAYLOAD;
	CtrTest_PutLE32(file, PAYLOAD);
	CtrTest_PutLE32(src, MESH);
	CtrTest_PutLE32(src + MESH, 1);
	CtrTest_PutLE32(src + MESH + 12, BLOCK);
	src[LAYOUT] = 77;
	CtrTest_PutLE32(src + SLOT, LAYOUT + 2);
	CtrTest_PutLE32(src + SLOT + 4, LAYOUT + 2);
	CtrTest_PutLE32(src + SLOT + 8, 0x101);
	CtrTest_PutLE32(src + LOW, LAYOUT);
	CtrTest_PutLE32(map, sizeof(slots));
	for (size_t i = 0; i < SDL_arraysize(slots); i++) { CtrTest_PutLE32(map + 4 + i * 4, slots[i]); }
	size_t size = 0;
	unsigned char *lev = TrackAppended_ExpandLev(file, sizeof(file), &size);
	CTR_TEST_CHECK(lev && size == sizeof(file) + 4 * LEV_LAYOUT_BYTES &&
	               NativeBytes_ReadLE32(lev + 4 + SLOT) == PAYLOAD && NativeBytes_ReadLE32(lev + 8 + SLOT) == PAYLOAD &&
	               NativeBytes_ReadLE32(lev + 12 + SLOT) == 0x101 && NativeBytes_ReadLE32(lev + 4 + LOW) == LAYOUT,
	               "two faces share one expanded group and animation and low references survive");
	for (int i = 0; lev && i < 4; i++)
	{
		CTR_TEST_CHECK(!memcmp(lev + 4 + PAYLOAD + i * LEV_LAYOUT_BYTES, src + LAYOUT, LEV_LAYOUT_BYTES),
		               "all distances use the same texture");
	}
	SDL_free(lev);
	CtrTest_PutLE32(src + SLOT, PAYLOAD - 2);
	CTR_TEST_CHECK(!TrackAppended_ExpandLev(file, sizeof(file), &size), "reject a truncated layout");
	CtrTest_PutLE32(src + SLOT, LAYOUT + 2);
	CtrTest_PutLE32(map + 12, SLOT - 4);
	CTR_TEST_CHECK(!TrackAppended_ExpandLev(file, sizeof(file), &size), "reject an unmapped face");
}

static void PatchTest_CompressedLev(void)
{
	CTR_TEST_SECTION("compressed level pointer tables and inline textures");
	enum { MESH = 0x20, LAYOUT = MESH + LEV_MESH_BYTES, BLOCK = 0x80, PAYLOAD = 0x200,
	       SLOT = BLOCK + LEV_QUADBLOCK_TEXTURES, LOW = BLOCK + LEV_LOW_TEXTURE };
	unsigned char file[PAYLOAD + 8 + 8] = {0};
	unsigned char *src = file + 4, *map = src + PAYLOAD;
	CtrTest_PutLE32(file, PAYLOAD);
	CtrTest_PutLE32(src, MESH);
	CtrTest_PutLE32(src + MESH, 1);
	CtrTest_PutLE32(src + MESH + 12, BLOCK);
	src[LAYOUT] = 77;
	CtrTest_PutLE32(src + SLOT, 0x80400004 + LAYOUT);
	CtrTest_PutLE32(src + LOW, 0x80400004 + LAYOUT);
	CtrTest_PutLE32(map, LEV_DELTA_FLAG | 8);
	NativeBytes_WriteLE16(map + 6, UINT16_MAX);
	CtrTest_PutLE32(map + 8, MESH + 12);
	size_t size = 0;
	unsigned char *lev = TrackAppended_ExpandLev(file, sizeof(file), &size);
	CTR_TEST_CHECK(lev && NativeTrackValidate_Lev(lev, size) && NativeBytes_ReadLE32(lev + 4 + SLOT) == PAYLOAD &&
	               NativeBytes_ReadLE32(lev + 4 + LOW) == LAYOUT && NativeBytes_ReadLE32(lev + 4 + NativeBytes_ReadLE32(lev)) == 16,
	               "absolute mid and low addresses become local slots in the expanded pointer table");
	for (int i = 0; i < LEV_TEXTURE_LODS; i++)
	{
		CTR_TEST_CHECK(lev && lev[4 + PAYLOAD + i * LEV_LAYOUT_BYTES] == 77, "all texture depths use the supplied layout");
	}
	SDL_free(lev);
	CTR_TEST_CHECK(!TrackAppended_ExpandLev(file, sizeof(file) - 1, &size), "a truncated extended delta is rejected");
	CtrTest_PutLE32(src + LOW, 0x80400004 + PAYLOAD);
	CTR_TEST_CHECK(!TrackAppended_ExpandLev(file, sizeof(file), &size), "a layout outside the original payload is rejected");
	CtrTest_PutLE32(src + LOW, 0);
	CtrTest_PutLE32(src + SLOT, LAYOUT);
	CtrTest_PutLE32(map, LEV_DELTA_FLAG | 12);
	NativeBytes_WriteLE16(map + 6, MESH + 12);
	NativeBytes_WriteLE16(map + 8, SLOT - MESH - 12);
	lev = TrackAppended_ExpandLev(file, sizeof(file) - 2, &size);
	CTR_TEST_CHECK(lev && NativeBytes_ReadLE32(lev) == PAYLOAD && NativeBytes_ReadLE32(lev + 4 + SLOT) == LAYOUT &&
	               NativeBytes_ReadLE32(lev + 4 + PAYLOAD + 12) == SLOT, "relative layouts only need delta expansion");
	SDL_free(lev);
	NativeBytes_WriteLE16(map + 8, PAYLOAD);
	CTR_TEST_CHECK(!TrackAppended_ExpandLev(file, sizeof(file) - 2, &size), "overflowing slot deltas are rejected");
}

static void PatchTest_OverlayProps(void)
{
	CTR_TEST_SECTION("streamed scenery converted into level visibility lists");
	enum { FIX_MESH = 0x194, FIX_QUAD = 0x1c0, FIX_PVS = 0x280, FIX_MODELS = 0x290, FIX_FIRST = 0x2a0, FIX_SECOND = 0x2c0,
	       FIX_DEFS = 0x300, FIX_LIST = 0x380, FIX_LENGTH = 0x400, FIX_TABLE = 44 };
	const uint32_t slots[] = {0, 16, 24, 36, FIX_MESH + 12, FIX_QUAD + 0x44, FIX_QUAD + LEV_QUADBLOCK_BYTES + 0x44,
	                          FIX_PVS + 8, FIX_MODELS, FIX_MODELS + 4, FIX_DEFS + 16, FIX_DEFS + PROP_DEF + 16, FIX_LIST, FIX_LIST + 4};
	const uint32_t targets[] = {FIX_MESH, FIX_DEFS, FIX_MODELS, FIX_LIST, FIX_QUAD, FIX_PVS, FIX_PVS, FIX_LIST + 4, FIX_FIRST, FIX_SECOND, FIX_FIRST, FIX_SECOND, FIX_DEFS, FIX_DEFS + PROP_DEF};
	enum { FIX_MOTION = FIX_TABLE + 12 };
	unsigned char file[FIX_LENGTH + 8 + sizeof(slots)] = {0}, overlay[FIX_MOTION + 20] = {0};
	unsigned char *base = file + 4;
	CtrTest_PutLE32(file, FIX_LENGTH);
	CtrTest_PutLE32(base + FIX_LENGTH, sizeof(slots));
	for (size_t i = 0; i < SDL_arraysize(slots); i++)
	{
		CtrTest_PutLE32(base + slots[i], targets[i]);
		CtrTest_PutLE32(base + FIX_LENGTH + 4 + i * 4, slots[i]);
	}
	CtrTest_PutLE32(base + 12, 2);
	CtrTest_PutLE32(base + 20, 2);
	CtrTest_PutLE32(base + FIX_MESH, 2);
	NativeBytes_WriteLE16(base + FIX_QUAD + LEV_QUADBLOCK_BYTES + 0x2c, 16000);
	NativeBytes_WriteLE16(base + FIX_FIRST + 16, UINT16_MAX);
	NativeBytes_WriteLE16(base + FIX_SECOND + 16, UINT16_MAX);
	CtrTest_PutLE32(base + FIX_DEFS + PROP_FLAGS, PROP_HIDDEN);
	CtrTest_PutLE32(overlay + FIX_TABLE, 0x80400004 + FIX_FIRST);
	CtrTest_PutLE32(overlay + FIX_TABLE + 4, 0x80400004 + FIX_SECOND);
	NativeBytes_WriteLE16(overlay + FIX_TABLE + 8, 4096);
	NativeBytes_WriteLE16(overlay + FIX_TABLE + 10, 8192);
	NativeBytes_WriteLE16(overlay + PROP_RECORD, 9000);
	overlay[PROP_RECORD + 10] = 1;
	NativeBytes_WriteLE16(overlay + PROP_RECORD + 8, 1);
	enum { FIX_HEADER = 0x390 };
	CtrTest_PutLE32(base + FIX_SECOND + 20, FIX_HEADER);
	NativeBytes_WriteLE16(base + FIX_HEADER + 24, 20000);
	NativeBytes_WriteLE16(overlay + PROP_RECORD * 2, 20000);
	struct TrackProps props = {0};
	CTR_TEST_CHECK(TrackProps_Level(&props, file) && TrackProps_Table(&props, overlay, sizeof(overlay)) &&
	               props.reserved == 1 && props.count == 3, "the table matches the model sequence and hidden pool");
	size_t size = 0;
	unsigned char bank[24 + 2 * 32 + 4] = {0};
	NativeBytes_WriteLE16(bank + 16, 0x8003);
	NativeBytes_WriteLE16(bank + 18, 32);
	CtrTest_PutLE32(bank + 20, 0x80000058);
	CtrTest_PutLE32(bank + 24 + 24, 28);
	CtrTest_PutLE32(bank + 24 + 32 + 24, 28);
	CTR_TEST_CHECK(!TrackProps_ReadBank(&props.banks[1], bank, sizeof(bank) - 1, 1) &&
	               TrackProps_ReadBank(&props.banks[1], bank, sizeof(bank), 1), "each variant requires a complete delta table");
	TrackProps_PrepareBanks(&props);
	props.banks[1].slot = FIX_HEADER + 60;
	unsigned char *lev = TrackProps_Expand(&props, file, &size);
	SDL_free(props.banks[1].data);
	if (!lev) { CtrTest_Bail("expand scenery fixture"); }
	base = lev + 4;
	uint32_t firstCell = NativeBytes_ReadLE32(base + FIX_QUAD + 0x44);
	uint32_t secondCell = NativeBytes_ReadLE32(base + FIX_QUAD + LEV_QUADBLOCK_BYTES + 0x44);
	uint32_t visible = NativeBytes_ReadLE32(base + secondCell + 8);
	const unsigned char *large = base + FIX_LENGTH + 2 * PROP_DEF;
	CTR_TEST_CHECK(NativeBytes_ReadLE16(large + PROP_SCALE) == 2048 &&
	               !(NativeBytes_ReadLE32(large + PROP_FLAGS) & NATIVE_TRACK_ANIM_LOOP) &&
	               (NativeBytes_ReadLE32(large + PROP_FLAGS) & NATIVE_TRACK_DRAW_HUGE) &&
	               NativeBytes_ReadLE32(large + 40) == (NATIVE_TRACK_FRAME_TAG | 2),
	               "large scenery retains its world scale and selected half-step pose");
	CTR_TEST_CHECK(NativeTrackValidate_Lev(lev, size) && NativeBytes_ReadLE32(base + 12) == 4 && firstCell != secondCell &&
	               NativeBytes_ReadLE32(base + visible) == FIX_LENGTH + 2 * PROP_DEF &&
	               NativeBytes_ReadLE32(base + visible + 4) == FIX_LENGTH + PROP_DEF && !NativeBytes_ReadLE32(base + visible + 8),
	               "each sector selects its nearest prop and keeps the existing race object");
	SDL_free(lev);
	CTR_TEST_SECTION("overlay scenery uses retail animation loops");
	struct PropBank *raw = &props.banks[0];
	NativeBytes_WriteLE16(bank + 16, 2);
	CtrTest_PutLE32(bank + 20, 0);
	const size_t rawSize = sizeof(bank) - 4;
	CTR_TEST_CHECK(!TrackProps_ReadBank(raw, bank, rawSize - 1, 1) &&
	               !TrackProps_ReadBank(raw, bank, rawSize, 2), "raw frames must fit all vertices");
	if (!TrackProps_ReadBank(raw, bank, rawSize, 1)) { CtrTest_Bail("raw scenery bank"); }
	CTR_TEST_CHECK(raw->bytes == rawSize && !NativeBytes_ReadLE32(raw->data + 20),
	               "direct vertices need no delta table");
	unsigned char def[PROP_DEF];
	TrackProps_Define(def, &props, 0, file + 4);
	CTR_TEST_CHECK(NativeBytes_ReadLE32(def + PROP_FLAGS) & NATIVE_TRACK_ANIM_LOOP,
	               "an external animation with no pose selections loops from zero");
	props.overlay = overlay;
	size_t curves = 0;
	uint32_t channels = 0;
	NativeBytes_WriteLE16(overlay + FIX_MOTION + 4, 8 * PROP_TICK_MS);
	NativeBytes_WriteLE16(overlay + FIX_MOTION + 10, 2);
	NativeBytes_WriteLE16(overlay + FIX_MOTION + 14, 8 * PROP_TICK_MS);
	CTR_TEST_CHECK(!TrackProps_Period(&props, 0, &curves, &channels), "repeated motion channels do not identify a cycle");
	NativeBytes_WriteLE16(overlay + FIX_MOTION + 18, 1);
	CTR_TEST_CHECK(TrackProps_Period(&props, 0, &curves, &channels) == 8 * PROP_TICK_MS, "each placement confirms the motion period");
	struct PropBank motion = {0};
	bank[PROP_ANIM_HEADER + 32 + PROP_FRAME_HEADER] = 100;
	if (!TrackProps_ReadBank(&motion, bank, rawSize, 1)) { CtrTest_Bail("motion bank"); }
	TrackProps_BakeMotion(&motion, TrackProps_Period(&props, 0, &curves, &channels));
	const unsigned char *vertex = motion.data + PROP_ANIM_HEADER + PROP_FRAME_HEADER;
	CTR_TEST_CHECK(motion.ticks == 8 && vertex[0] == 0 && vertex[32] == 25 &&
	               vertex[4 * 32] == 100 && vertex[7 * 32] == 25,
	               "a timed pose sequence reverses at the endpoint and approaches its start smoothly");
	SDL_free(motion.data);
	SDL_free(raw->data);
	raw->data = NULL;
	NativeBytes_WriteLE16(overlay + PROP_RECORD * 2 + 8, 100);
	TrackProps_PrepareBanks(&props);
	TrackProps_Define(def, &props, 0, file + 4);
	CTR_TEST_CHECK(NativeBytes_ReadLE32(def + PROP_FLAGS) & NATIVE_TRACK_ANIM_LOOP,
	               "timed placements include the zero-offset instance");
	TrackProps_Define(def, &props, 2, file + 4);
	CTR_TEST_CHECK(NativeBytes_ReadLE32(def + 40) == (NATIVE_TRACK_FRAME_TAG | 1),
	               "time offsets wrap within the animation");
	overlay[FIX_TABLE + 4]++;
	CTR_TEST_CHECK(!TrackProps_Table(&props, overlay, sizeof(overlay)), "unrelated model addresses are rejected");
}

static void PatchTest_WeightedMotion(void)
{
	CTR_TEST_SECTION("weighted rotation of direct-vertex poses");
	unsigned char curves[2 * MOTION_SAMPLES * 2] = {0};
	unsigned char weights[] = {0, 255, 0, 255};
	struct TrackMotion motion = {curves, weights, 2, 2, 0, MOTION_Q12};
	unsigned char src[PROP_FRAME_HEADER + 6] = {0}, out[sizeof(src)];
	int coords[6];
	src[PROP_FRAME_HEADER] = src[PROP_FRAME_HEADER + 3] = 10;
	NativeBytes_WriteLE16(curves, 8);
	NativeBytes_WriteLE16(curves + MOTION_SAMPLES * 2, 16);
	CTR_TEST_CHECK(TrackMotion_Frame(&motion, src, out, PROP_ANGLE_TURN / 4, PROP_ANGLE_TURN / 4, coords) &&
	               coords[0] == 0 && coords[1] == 10 && coords[2] == 0 && coords[5] == 12,
	               "the placement yaw selects the height curve and only weighted vertices move");
	CTR_TEST_CHECK(NativeBytes_ReadLE16(out + 4) == 10 && out[PROP_FRAME_HEADER + 5] == 12,
	               "the rotated origin and relative vertex bytes preserve the deformed pose");
	NativeBytes_WriteLE16(curves, 400);
	CTR_TEST_CHECK(!TrackMotion_Frame(&motion, src, out, 0, 0, coords),
	               "unsupported displacement cannot wrap vertex coordinates");
}

static void PatchTest_OverlayTitles(void)
{
	CTR_TEST_SECTION("two-way overlay track selection");
	struct TrackOrigins origins = {0};
	TrackOrigins_Add(&origins, "second", 901);
	TrackOrigins_Add(&origins, "first", 801);
	unsigned char bytes[256] = {0};
	struct PatchMusicBytes code = {bytes, sizeof(bytes)};
	for (unsigned int i = 0; i < 2; i++)
	{
		unsigned char *choice = bytes + i * 32;
		CtrTest_PutLE32(choice, 0x16020002);
		CtrTest_PutLE32(choice + 4, 0x24060000 | (800 + i));
		CtrTest_PutLE32(choice + 8, 0x24060000 | (900 + i));
		unsigned char *key = bytes + 80 + i * 24;
		CtrTest_PutLE32(key, 0x8c4430e8 + i * 24);
		CtrTest_PutLE32(key + 4, 0x3c058050);
		CtrTest_PutLE32(key + 12, 0x24a500a0 + i * 16);
		CtrTest_PutLE32(key + 16, 0xac850000);
	}
	memcpy(bytes + 160, "First", sizeof("First"));
	memcpy(bytes + 176, "Second", sizeof("Second"));
	TrackOverlay_Files(&origins, &code);
	TrackOverlay_Labels(&origins.overlay, &code);
	struct TrackSources sources = {.overlay = &origins.overlay};
	char title[32];
	CTR_TEST_CHECK(TrackTitle_Overlay(&sources, &(struct TrackFile){.vrm = 901}, title, sizeof(title)) &&
	               !strcmp(title, "Second"), "the VRM selects its own title regardless of discovery order");
	CTR_TEST_CHECK(!TrackTitle_Overlay(&sources, &(struct TrackFile){.vrm = 902}, title, sizeof(title)),
	               "unrelated entries keep their title");
	struct TrackXaPair pair = {.menu = &origins.overlay, .slot = TrackOverlay_Slot(&origins.overlay, 901)};
	CTR_TEST_CHECK(pair.slot == 1 && TrackXa_Matches(&pair, "SECN.XA;1") && !TrackXa_Matches(&pair, "SECF.XA;1") &&
	               !TrackXa_Matches(&pair, "FIRN.XA;1"), "only the selected title's normal stream identifies a pair");
	SDL_strlcpy(origins.overlay.title[0], "Secret", PATCH_NAME_BYTES);
	CTR_TEST_CHECK(!TrackXa_Matches(&pair, "SECN.XA;1"), "ambiguous title prefixes cannot select music");
}

static void PatchTest_Appended(const char *root)
{
	CTR_TEST_SECTION("tracks appended to the BIGFILE");
	char work[PATCH_PATH_BYTES], path[PATCH_PATH_BYTES], prepared[PATCH_PATH_BYTES];
	ContentImport_Path(work, root, "appended-work");
	SDL_CreateDirectory(work);
	unsigned char retail[PATCH_TEST_VRM_BYTES] = {0}, vrm[2][PATCH_TEST_VRM_BYTES], lev[2][PATCH_TEST_LEV_BYTES], model[PATCH_TEST_LEV_BYTES];
	unsigned char garbage[40] = {0xde, 0xad, 0xbe, 0xef};
	PatchTest_VrmBytes(vrm[0], 11);
	PatchTest_VrmBytes(vrm[1], 12);
	PatchTest_LevBytes(lev[0], 21, false);
	PatchTest_LevBytes(lev[1], 22, false);
	PatchTest_LevBytes(model, 0, true);
	unsigned char tagged[PATCH_TEST_LEV_BYTES], textured[PATCH_TEST_LEV_BYTES];
	PatchTest_TexturedLevBytes(tagged, 31, true);
	PatchTest_TexturedLevBytes(textured, 32, false);
	/* Two retail entries, then: VRM LEV | LEV VRM | model VRM | other LEV other. */
	const unsigned char *original[] = {retail, retail};
	const size_t originalSizes[] = {sizeof(retail), sizeof(retail)};
	const unsigned char *patched[] = {retail, retail, vrm[0], lev[0], lev[1], vrm[1], model, vrm[0], garbage, lev[0], garbage,
	                                  tagged, vrm[0], garbage, textured, vrm[1]};
	const size_t patchedSizes[] = {sizeof(retail), sizeof(retail), sizeof(vrm[0]), sizeof(lev[0]), sizeof(lev[1]), sizeof(vrm[1]),
	                               sizeof(model), sizeof(vrm[0]), sizeof(garbage), sizeof(lev[0]), sizeof(garbage),
	                               sizeof(tagged), sizeof(vrm[0]), sizeof(garbage), sizeof(textured), sizeof(vrm[1])};
	ContentImport_Path(path, work, "original.big");
	PatchTest_WriteBig(path, original, originalSizes, SDL_arraysize(original));
	CTR_TEST_CHECK(!XdeltaJob_AddsEntries(work), "a BIGFILE with the retail entry count has no custom loader to report");
	ContentImport_Path(path, work, "patched.big");
	PatchTest_WriteBig(path, patched, patchedSizes, SDL_arraysize(patched));
	CTR_TEST_CHECK(XdeltaJob_AddsEntries(work), "extra BIGFILE entries mark a custom loader");
	CTR_TEST_CHECK(PatchExtract_BigCount(path) == SDL_arraysize(patched), "the entry count comes from the BIGFILE header");
	struct ContentImportJob job = {0};
	job.adventureFound = true;
	CTR_TEST_CHECK(XdeltaJob_CheckCandidates(&job, work, 0) == LNG_EXPANDED_CONTENT_UNSUPPORTED_CUSTOM_CODE,
	               "direct installation still needs tracks or characters");
	job.review = true;
	CTR_TEST_CHECK(XdeltaJob_CheckCandidates(&job, work, 0) == LNG_RESULT_OK && job.emptyReviewError == LNG_EXPANDED_CONTENT_UNSUPPORTED_CUSTOM_CODE,
	               "review admits an adventure alone and keeps the diagnostic in case it matches retail");
	job.adventureFound = false;
	CTR_TEST_CHECK(XdeltaJob_CheckCandidates(&job, work, 0) == LNG_EXPANDED_CONTENT_UNSUPPORTED_CUSTOM_CODE,
	               "a patch without any candidates still reports its custom loader");
	struct TrackOrigins origins = {0};
	int count = 0;
	CTR_TEST_CHECK(TrackAttempt_AppendedEntries("Example", &job.cancel, work, &count, &origins) == LNG_RESULT_OK,
	               "appended entries are scanned without error");
	CTR_TEST_CHECK(count == 3 && origins.count == 3,
	               "only a LEV with an adjacent VRM is a track; a racer model, an orphan LEV and other data are not");
	ContentImport_Path(prepared, work, "prepared/Example-entry14/track.lev");
	SDL_PathInfo info;
	CTR_TEST_CHECK(SDL_GetPathInfo(prepared, &info), "a LEV with aligned texture pointers is imported");
	ContentImport_Path(prepared, work, "prepared/Example-entry11/track.lev");
	CTR_TEST_CHECK(!SDL_GetPathInfo(prepared, &info),
	               "tagged texture references missing from the relocation map are rejected");
	ContentImport_Path(prepared, work, "prepared/Example-entry3/track.lev");
	size_t size = 0;
	unsigned char *bytes = SDL_LoadFile(prepared, &size);
	CTR_TEST_CHECK(bytes != NULL && size == PATCH_TEST_LEV_BYTES && bytes[8] == 21,
	               "a LEV takes the VRM before it, as in Swap Team Racing");
	SDL_free(bytes);
	ContentImport_Path(prepared, work, "prepared/Example-entry4/track.vrm");
	bytes = SDL_LoadFile(prepared, &size);
	CTR_TEST_CHECK(bytes != NULL && size == PATCH_TEST_VRM_BYTES && bytes[28] == 12,
	               "a LEV whose preceding VRM is taken uses the one after it, as in Bearmin Panic");
	SDL_free(bytes);
	count = 0;
	SDL_SetAtomicInt(&job.cancel, 1);
	CTR_TEST_CHECK(TrackAttempt_AppendedEntries("Example", &job.cancel, work, &count, NULL) == LNG_EXPANDED_PATCH_CANCELLED,
	               "cancellation stops the scan of appended entries");
}

static void PatchTest_MixedCharacters(const char *root)
{
	CTR_TEST_SECTION("mixed track and character publication");
	char work[PATCH_PATH_BYTES], assets[PATCH_PATH_BYTES], prepared[PATCH_PATH_BYTES], library[PATCH_PATH_BYTES];
	char source[PATCH_PATH_BYTES];
	ContentImport_Path(work, root, "character-work");
	ContentImport_Path(assets, root, "character-assets");
	ContentImport_Path(prepared, work, "prepared");
	ContentImport_Path(library, assets, "tracks");
	SDL_CreateDirectory(prepared);
	SDL_CreateDirectory(assets);
	CharacterImportFixture_WriteRetail(work);
	CharacterImportFixture_WriteChanged(work);
	SDL_AtomicInt cancel = {0};
	struct NativeCharacterImport *batch = NativeCharacterImport_Create(TestRetailSource);
	if (NativeCharacterImport_DiscoverRetailSlots(batch, work, "Example", &cancel) != LNG_RESULT_OK || NativeCharacterImport_Count(batch) != 2)
	{
		CtrTest_Bail("character fixtures were not discovered");
	}
	const struct NativeCharacterImportCandidate *first = NativeCharacterImport_Get(batch, 0);
	ContentImport_Path(source, root, "installed/Example-proto9");
	CTR_TEST_CHECK(NativeTrackImport_Directory(prepared, source, "Mixed") == LNG_RESULT_OK,
	               "a mixed review can contain a validated track alongside character packages");
	CTR_TEST_CHECK(NativeTrackImport_Directory(library, source, "Mixed") == LNG_RESULT_OK,
	               "the mixed transaction conflict fixture is installed independently");
	struct ContentImportJob job = {.characters = batch};
	SDL_strlcpy(job.assets, assets, sizeof(job.assets));
	CTR_TEST_CHECK(XdeltaJob_Install(&job, "missing-track-directory", library) == LNG_RESULT_OK &&
	               !job.installedTracks && NativeCharacterImport_Rollback(batch),
	               "character-only publication does not scan or depend on the prepared track directory");
	job.resultCount = 1;
	CTR_TEST_CHECK(XdeltaJob_Install(&job, prepared, library) != LNG_RESULT_OK,
	               "a track conflict rejects the mixed transaction");
	SDL_PathInfo info;
	CTR_TEST_CHECK(SDL_GetPathInfo(first->metadata.directory, &info) && info.type == SDL_PATHTYPE_DIRECTORY &&
	               !batch->items[0].published && !batch->items[1].published,
	               "track publication failure rolls characters back to an editable review, not just out of the installed library");
	char identity[TRACK_PATCH_IDENTITY_BYTES];
	PatchTest_Identity(prepared, "Mixed", identity);
	TrackReview_SetIncluded(&job.tracks, identity, 0);
	CTR_TEST_CHECK(XdeltaJob_Install(&job, prepared, library) == LNG_RESULT_OK,
	               "excluding all tracks still allows the selected characters to be imported");
	CTR_TEST_CHECK(NativeCharacterImport_Rollback(batch), "test publication is returned to staging before checking stable detection");
	char mixed[PATCH_PATH_BYTES];
	ContentImport_Path(mixed, library, "Mixed");
	NativeExternalFile_RemoveTree(mixed);
	TrackReview_SetIncluded(&job.tracks, identity, 1);
	CTR_TEST_CHECK(XdeltaJob_Install(&job, prepared, library) == LNG_RESULT_OK &&
	               SDL_GetPathInfo(mixed, &info) && batch->items[0].published && batch->items[1].published,
	               "a successful mixed transaction publishes both the selected track and character packages");
	CTR_TEST_CHECK(NativeCharacterImport_Rollback(batch), "mixed test characters can be returned to staging for the next discovery check");
	NativeCharacterImport_Destroy(batch);
}

static void PatchTest_Author(const char *root)
{
	CTR_TEST_SECTION("optional author from patch credits");
	char author[PATCH_AUTHOR_BYTES] = {0};
	const unsigned char absent[] = "unrelated text";
	CTR_TEST_CHECK(TrackPair_FindAuthor(absent, sizeof(absent), author) && author[0] == 0,
	               "missing credits leave the author unset");
	const unsigned char embedded[] = "not created by Someone";
	CTR_TEST_CHECK(TrackPair_FindAuthor(embedded, sizeof(embedded), author) && author[0] == 0,
	               "a substring inside another string is not treated as a credit");
	const unsigned char credit[] = "CREATED BY:  Example Author  ";
	CTR_TEST_CHECK(TrackPair_FindAuthor(credit, sizeof(credit), author) && strcmp(author, "Example Author") == 0,
	               "a complete credit provides the author without surrounding spaces");
	const unsigned char same[] = "created by example author";
	CTR_TEST_CHECK(TrackPair_FindAuthor(same, sizeof(same), author), "matching duplicate credits are unambiguous");
	const unsigned char different[] = "created by Someone Else";
	CTR_TEST_CHECK(!TrackPair_FindAuthor(different, sizeof(different), author), "conflicting credits are not attributed");
	char directory[PATCH_PATH_BYTES], manifest[PATCH_PATH_BYTES];
	ContentImport_Path(directory, root, "author-track");
	SDL_CreateDirectory(directory);
	char levPath[PATCH_PATH_BYTES];
	ContentImport_Path(levPath, directory, "track.lev");
	CtrTest_WriteFile(levPath, "LEV", 3);
	char vrmPath[PATCH_PATH_BYTES];
	ContentImport_Path(vrmPath, directory, "track.vrm");
	CtrTest_WriteFile(vrmPath, "VRM", 3);
	ContentImport_Path(manifest, directory, "track.ini");
	struct PatchMusic noCredit = {.menu = {(unsigned char *)absent, sizeof(absent)}};
	SDL_PathInfo info;
	CTR_TEST_CHECK(TrackPair_WriteAuthor(root, "author-track", &noCredit) == LNG_RESULT_OK && !SDL_GetPathInfo(manifest, &info),
	               "an absent credit does not create a manifest or set an author");
	struct PatchMusic music = {.menu = {(unsigned char *)credit, sizeof(credit)}};
	CTR_TEST_CHECK(TrackPair_WriteAuthor(root, "author-track", &music) == LNG_RESULT_OK, "a valid credit can be saved in track metadata");
	size_t size = 0;
	char *content = SDL_LoadFile(manifest, &size);
	CTR_TEST_CHECK(content != NULL && strstr(content, "author = Example Author\n") != NULL,
	               "the generated manifest contains the detected author");
	SDL_free(content);
	CtrTest_WriteFile(manifest, "title = Detected Title\n", strlen("title = Detected Title\n"));
	CTR_TEST_CHECK(TrackPair_WriteAuthor(root, "author-track", &music) == LNG_RESULT_OK, "a detected author can be added to a detected title");
	content = SDL_LoadFile(manifest, &size);
	CTR_TEST_CHECK(content != NULL && strstr(content, "title = Detected Title\n") != NULL &&
	               strstr(content, "author = Example Author\n") != NULL, "both detected metadata fields survive");
	SDL_free(content);
	CtrTest_WriteFile(manifest, "author = Existing\n", strlen("author = Existing\n"));
	CTR_TEST_CHECK(TrackPair_WriteAuthor(root, "author-track", &music) == LNG_RESULT_OK, "existing metadata is preserved");
	content = SDL_LoadFile(manifest, &size);
	CTR_TEST_CHECK(content != NULL && strcmp(content, "author = Existing\n") == 0,
	               "a pre-existing author is not overwritten");
	SDL_free(content);
}

static SDL_EnumerationResult SDLCALL PatchTest_NoTemporary(void *userdata, const char *directory, const char *name)
{
	(void)directory;
	if (SDL_strncmp(name, ".import-", 8) == 0) { *(int *)userdata = 0; }
	return SDL_ENUM_CONTINUE;
}

static void PatchTest_Worker(const char *root)
{
	CTR_TEST_SECTION("background failure and cleanup");
	char patch[PATCH_PATH_BYTES];
	ContentImport_Path(patch, root, "bad.xdelta");
	CtrTest_WriteFile(patch, "bad", 3);
	CTR_TEST_CHECK(NativeContentImport_Start(root, patch, TestRetailSource), "a selected local patch starts a background job");
	CTR_TEST_CHECK(!NativeContentImport_Start(root, patch, TestRetailSource), "a second job cannot overwrite an active job");
	int result;
	do { result = NativeContentImport_Poll(); if (result == 0) { SDL_Delay(1); } } while (result == 0);
	CTR_TEST_CHECK(result < 0 && NativeContentImport_Message() == LNG_EXPANDED_PATCH_MISSING_XDELTA,
	               "missing local tool dependencies are reported");
	int cleaned = 1;
	SDL_EnumerateDirectory(root, PatchTest_NoTemporary, &cleaned);
	CTR_TEST_CHECK(cleaned, "a failed worker removes its entire temporary directory");
	CTR_TEST_CHECK(!NativeContentImport_Start(root, "wrong.zip", TestRetailSource), "only an actual xdelta selection is accepted");
	NativeContentImport_Shutdown();
}

static void PatchTest_Process(void)
{
	CTR_TEST_SECTION("tool process arguments and cancellation");
	struct ContentImportJob job = {0};
	char executable[PATCH_PATH_BYTES];
#if defined(_WIN32)
	const char *name = "test_track_patch.exe";
#else
	const char *name = "test_track_patch";
#endif
	ContentImport_Path(executable, SDL_GetBasePath(), name);
	const char *args[] = {executable, "--child", "path with spaces & symbols", NULL};
	CTR_TEST_CHECK(PatchExtract_Process(&job.cancel, args), "external tools receive a literal argv vector, including spaces and shell metacharacters");
	const char *wait[] = {executable, "--wait-child", NULL};
	SDL_SetAtomicInt(&job.cancel, 1);
	Uint64 start = SDL_GetTicks();
	CTR_TEST_CHECK(!PatchExtract_Process(&job.cancel, wait) && SDL_GetTicks() - start < 3000,
	               "cancelling kills and reaps a running tool before temporary cleanup");
}

/* A HOOKSC.BIN image loaded at 0x80700000: a three-entry menu, then the seven arena titles. */
static void PatchTest_UnlimitedTitles(void)
{
	CTR_TEST_SECTION("CTR Unlimited arena titles");
	enum { STRINGS = 0x100, MENU = 0x10, TABLE = 0x40, ENTRY = 0x10 };
	unsigned char image[STRINGS + 10 * ENTRY] = {0};
	for (int i = 0; i < 10; i++)
	{
		SDL_snprintf((char *)image + STRINGS + i * ENTRY, ENTRY, "TITLE %d", i);
		size_t slot = i < 3 ? MENU + (size_t)i * 4 : TABLE + (size_t)(i - 3) * 4;
		CtrTest_PutLE32(image + slot, UINT32_C(0x80700000) + STRINGS + (uint32_t)i * ENTRY);
	}
	struct TrackUnlimited hooks;
	TrackUnlimited_Init(&hooks, (struct PatchMusicBytes){image, sizeof(image)});
	char title[32];
	CTR_TEST_CHECK(TrackUnlimited_Title(&hooks, 5, title, sizeof(title)) && strcmp(title, "TITLE 8") == 0,
	               "the seven-pointer table names arenas in level order, ignoring other title runs");
	CTR_TEST_CHECK(!TrackUnlimited_Title(&hooks, PATCH_ARENA_COUNT, title, sizeof(title)), "only the seven arenas have titles");
	CTR_TEST_CHECK(!TrackUnlimited_Title(&hooks, 0, title, 4), "a title longer than the buffer is refused");
	CtrTest_PutLE32(image + TABLE + PATCH_ARENA_COUNT * 4, UINT32_C(0x80700000) + STRINGS);
	TrackUnlimited_Init(&hooks, (struct PatchMusicBytes){image, sizeof(image)});
	CTR_TEST_CHECK(!TrackUnlimited_Title(&hooks, 0, title, sizeof(title)), "a longer pointer run is not the arena table");
	struct TrackUnlimited missing;
	TrackUnlimited_Init(&missing, (struct PatchMusicBytes){0});
	CTR_TEST_CHECK(!TrackUnlimited_Title(&missing, 0, title, sizeof(title)) && !TrackUnlimited_Title(NULL, 0, title, sizeof(title)),
	               "a patch without HOOKSC.BIN has no arena titles");
}

/* An ADVC.BIN menu: names through an order table, and a jump table of handlers that
   store the level each selection starts. Addresses are relative to 0x807f1000. */
static void PatchTest_AdvcMenu(void)
{
	CTR_TEST_SECTION("ADVC.BIN track menu");
	enum { SIZE = 0x600, ORDER = 0x180, NAMES = 0x200, STRINGS = 0x300, DISPATCH = 0x40, TABLE = 0x400, HANDLERS = 0x500 };
	const uint32_t base = UINT32_C(0x807f1000);
	unsigned char advc[SIZE] = {0};
	static const uint32_t lookup[] = {0x3c04807f, 0, 0, 0x3c02807f, 0x24421180, 0x01021021, 0x90420000, 0x24841200, 0x00021080};
	for (size_t i = 0; i < SDL_arraysize(lookup); i++) { CtrTest_PutLE32(advc + i * 4, lookup[i]); }
	for (int i = 0; i < ADVC_SELECTIONS; i++)
	{
		advc[ORDER + i] = (unsigned char)(ADVC_SELECTIONS - 1 - i);
		CtrTest_PutLE32(advc + NAMES + i * 4, base + STRINGS + (uint32_t)i * 16);
		SDL_snprintf((char *)advc + STRINGS + i * 16, 16, "Name %d", i);
	}
	struct PatchMusicBytes bytes = {advc, sizeof(advc)};
	char title[32];
	CTR_TEST_CHECK(PatchAdvc_Title(&bytes, 3, title, sizeof(title)) && strcmp(title, "Name 3") == 0,
	               "a selection's title is its entry in the names table");
	CTR_TEST_CHECK(!PatchAdvc_Title(&bytes, ADVC_FIRST_BOSS_LEVEL, title, sizeof(title)), "a boss race is named after its character, not a track");
	advc[ORDER] = advc[ORDER + 1];
	CTR_TEST_CHECK(!PatchAdvc_Title(&bytes, 3, title, sizeof(title)), "an order table that is not a permutation is not the menu's");
	advc[ORDER] = ADVC_SELECTIONS - 1;

	static const uint32_t dispatch[] = {0x2c43001c, 0x10600010, 0x00021880, 0x3c02807f, 0x24421400, 0x00431021, 0x8c4e0000, 0, 0x01c00008};
	for (size_t i = 0; i < SDL_arraysize(dispatch); i++) { CtrTest_PutLE32(advc + DISPATCH + i * 4, dispatch[i]); }
	static const uint32_t handlers[] = {0x240e0007, 0xa1ae99f4, 0, 0, 0x10000002, 0x240e0009, 0, 0xa1ae99f4, 0xa1a099f4, 0, 0, 0, 0x0c000000};
	for (size_t i = 0; i < SDL_arraysize(handlers); i++) { CtrTest_PutLE32(advc + HANDLERS + i * 4, handlers[i]); }
	static const uint32_t entry[] = {0x00, 0x10, 0x20, 0x30};
	for (int i = 0; i < 28; i++)
	{
		CtrTest_PutLE32(advc + TABLE + i * 4, base + HANDLERS + (i < 4 ? entry[i] : 0));
	}
	CTR_TEST_CHECK(PatchAdvc_Level(&bytes, 0) == 7, "a handler stores the level it loads");
	CTR_TEST_CHECK(PatchAdvc_Level(&bytes, 1) == 9, "a branch runs its delay slot before the target");
	CTR_TEST_CHECK(PatchAdvc_Level(&bytes, 2) == 0, "a handler that stores zero starts level zero");
	CTR_TEST_CHECK(PatchAdvc_Level(&bytes, 3) < 0, "a handler with a call cannot be followed");
	CTR_TEST_CHECK(PatchAdvc_Level(&bytes, ADVC_SELECTIONS) < 0, "a selection past the menu has no level");
	CtrTest_PutLE32(advc + DISPATCH, 0x2c430010);
	CTR_TEST_CHECK(PatchAdvc_Level(&bytes, 0) < 0, "a dispatch that does not cover the menu is not recognized");
}

/* The skin names and portraits of an ADVC.BIN character menu. */
static void PatchTest_AdvcSkins(void)
{
	CTR_TEST_SECTION("ADVC.BIN skins and portraits");
	enum { SIZE = 0xe00, PORTRAIT_CODE = 0x100, TABLE = 0x200, STRINGS = 0x500, RECORDS = 0x600, PALETTE_A = 0x700, PALETTE_B = 0x960 };
	const uint32_t base = UINT32_C(0x807f1000);
	static unsigned char advc[SIZE];
	memset(advc, 0, sizeof(advc));
	/* sll/addu/sll multiply the racer by six, then lui, sll by two, addiu and addu address the table. */
	static const uint32_t lookup[] = {0x00031040, 0x00431021, 0x00021040, 0x00441021, 0x3c03807f, 0x00021080, 0x24631200, 0x00431021, 0x8c440000};
	for (size_t i = 0; i < SDL_arraysize(lookup); i++) { CtrTest_PutLE32(advc + i * 4, lookup[i]); }
	static const char *const names[] = {"Classic Tawna", "NST Tawna"};
	static const int entries[] = {3 * ADVC_SKINS_PER_RACER, 3 * ADVC_SKINS_PER_RACER + 1};
	for (size_t i = 0; i < SDL_arraysize(names); i++)
	{
		SDL_strlcpy((char *)advc + STRINGS + i * 32, names[i], 32);
		CtrTest_PutLE32(advc + TABLE + entries[i] * 4, base + STRINGS + (uint32_t)i * 32);
	}
	static struct AdvcSkins skins;
	struct PatchMusicBytes bytes = {advc, sizeof(advc)};
	CTR_TEST_CHECK(PatchAdvc_Skins(&bytes, &skins) && skins.count == 2 && strcmp(skins.names[1], "NST Tawna") == 0 &&
	               skins.racer[0] == 3 && skins.skin[0] == 0 && skins.skin[1] == 1,
	               "skin names are the non-null entries of each racer's row, in order");
	CtrTest_PutLE32(advc + TABLE + 4, base + SIZE);
	CTR_TEST_CHECK(!PatchAdvc_Skins(&bytes, &skins), "a pointer outside the overlay is not a skin table");
	CtrTest_PutLE32(advc + TABLE + 4, 0);

	CtrTest_PutLE32(advc + PORTRAIT_CODE, 0x3c02807f);
	CtrTest_PutLE32(advc + PORTRAIT_CODE + 4, 0x24441600);
	CtrTest_PutLE32(advc + PORTRAIT_CODE + 8, 0x24870024);
	static const uint32_t records[3][3] = {{0x00010003, base + PALETTE_A + 32, base + PALETTE_A},
	                                       {0x00020203, base + PALETTE_B + 32, base + PALETTE_B},
	                                       {0x00ffff03, base + PALETTE_B + 32, base + PALETTE_B}};
	for (size_t i = 0; i < 3; i++)
	{
		CtrTest_PutLE32(advc + RECORDS + i * 12, records[i][0]);
		CtrTest_PutLE32(advc + RECORDS + i * 12 + 4, records[i][1]);
		CtrTest_PutLE32(advc + RECORDS + i * 12 + 8, records[i][2]);
	}
	advc[PALETTE_A] = 0x12;
	advc[PALETTE_A + 32] = 0x34;
	advc[PALETTE_B + 32] = 0x56;
	struct NativeCharacterImportIcon icon = {0};
	CTR_TEST_CHECK(PatchAdvc_Portrait(&bytes, 3, 1, &icon) && icon.present && icon.palette[0] == 0x12 && icon.pixels[0] == 0x34,
	               "a skin inside a record's range takes its portrait");
	memset(&icon, 0, sizeof(icon));
	CTR_TEST_CHECK(PatchAdvc_Portrait(&bytes, 3, 2, &icon) && icon.pixels[0] == 0x56, "the next record covers the next skin");
	memset(&icon, 0, sizeof(icon));
	CTR_TEST_CHECK(!PatchAdvc_Portrait(&bytes, 3, 3, &icon) && !PatchAdvc_Portrait(&bytes, 4, 0, &icon) && !icon.present,
	               "the picture past the last skin and other racers' skins have no portrait here");
	CtrTest_PutLE32(advc + RECORDS + 4, base + PALETTE_A + 31);
	CTR_TEST_CHECK(!PatchAdvc_Portrait(&bytes, 3, 0, &icon), "records whose palette does not precede the pixels are not a portrait table");
}

static void PatchTest_Origins(void)
{
	CTR_TEST_SECTION("track origins");
	struct TrackOrigins origins = {0};
	TrackOrigins_Add(&origins, "a", 8);
	TrackOrigins_Add(&origins, "b", 70);
	TrackOrigins_Add(&origins, "a", 70);
	TrackOrigins_Add(&origins, "a", 70);
	CTR_TEST_CHECK(origins.count == 2 && origins.items[0].vrmCount == 2 && origins.items[1].vrmCount == 1,
	               "a track found again gains the file once");
	CTR_TEST_CHECK(TrackSlots_PairOfVrm(TrackSlots_VrmOfPair(PATCH_TRACK_COUNT + 5)) == PATCH_TRACK_COUNT + 5 && TrackSlots_PairOfVrm(70) < 0,
	               "only retail 1P and arena files are candidate pairs");
}

static void PatchTest_Music(const char *root)
{
	CTR_TEST_SECTION("bounded patch music parsing");
	unsigned char bytes[64] = {0};
	struct PatchHowl howl = {.bytes = {bytes, sizeof(bytes)}};
	CTR_TEST_CHECK(!PatchMusic_Howl(&howl), "unrecognized HWL headers are rejected");
	memcpy(bytes, "HOWL", 4);
	CtrTest_PutLE32(bytes + 16, UINT32_MAX);
	CTR_TEST_CHECK(!PatchMusic_Howl(&howl), "oversized HWL tables are rejected without overflow");
	unsigned char code[256] = {0};
	struct PatchMusicBytes menu = {code, sizeof(code)};
	/* lui s2,0x8001; addiu v0,zero,3; sb v0,0xab4(s2). */
	CtrTest_PutLE32(code, UINT32_C(0x3c128001));
	CtrTest_PutLE32(code + 4, UINT32_C(0x24020003));
	CtrTest_PutLE32(code + 8, UINT32_C(0xa2420ab4));
	CTR_TEST_CHECK(PatchMusic_ConfigLevel(&menu, UINT32_C(0x80010ab4)) == 3,
	               "the menu's explicit configuration write supplies the runtime level");
	CtrTest_PutLE32(code + 12, UINT32_C(0x24020002));
	CtrTest_PutLE32(code + 16, UINT32_C(0xa2420ab4));
	CTR_TEST_CHECK(PatchMusic_ConfigLevel(&menu, UINT32_C(0x80010ab4)) < 0,
	               "conflicting runtime level writes are ambiguous rather than guessed");

	size_t exeSize = PATCH_MUSIC_SONG_TABLE + 32;
	unsigned char *retail = calloc(1, exeSize), *modified = calloc(1, exeSize);
	if (retail == NULL || modified == NULL) { CtrTest_Bail("cannot allocate executable fixture"); }
	memcpy(retail, "PS-X EXE", 8);
	CtrTest_PutLE32(retail + 24, UINT32_C(0x80010000));
	CtrTest_PutLE32(retail + 28, (uint32_t)exeSize - PATCH_MUSIC_EXE_HEADER);
	memcpy(modified, retail, exeSize);
	struct PatchMusicBytes originalExe = {retail, exeSize}, modifiedExe = {modified, exeSize};
	CTR_TEST_CHECK(PatchMusic_Level(&originalExe, &modifiedExe, &menu, 3) == 3,
	               "an unchanged retail loader uses the physical circuit level");
	struct TrackOrigins single = {0};
	TrackOrigins_Add(&single, "circuit", 401);
	unsigned char *loader = modified + PATCH_MUSIC_EXE_HEADER;
	CtrTest_PutLE32(loader, UINT32_C(0x24060191));
	CtrTest_PutLE32(loader + 4, UINT32_C(0x24050003));
	CtrTest_PutLE32(loader + 8, UINT32_C(0x0c00cb4c));
	CtrTest_PutLE32(loader + 20, UINT32_C(0x24060190));
	CtrTest_PutLE32(loader + 24, UINT32_C(0x24050002));
	CtrTest_PutLE32(loader + 28, UINT32_C(0x0c00cb4c));
	CTR_TEST_CHECK(TrackSingle_Pair(&single, &modifiedExe), "direct calls queue the appended pair");
	TrackOrigins_Add(&single, "second", 403);
	CTR_TEST_CHECK(!TrackSingle_Pair(&single, &modifiedExe), "global metadata is ambiguous for two tracks");
	char bootTitle[32];
	unsigned char labels[] = "ICE' RUN\0\0\0\0BOSS";
	struct PatchMusicBytes menuLabels = {labels, sizeof(labels)};
	TrackSingle_Menu(&single, &menuLabels);
	CTR_TEST_CHECK(!TrackSingle_Title(&single, &modifiedExe, bootTitle, sizeof(bootTitle)), "menu labels need confirmation");
	memcpy(loader + 96, "ICE RUN", 8);
	CTR_TEST_CHECK(TrackSingle_Title(&single, &modifiedExe, bootTitle, sizeof(bootTitle)) && !strcmp(bootTitle, "ICE' RUN"),
	               "a matching executable label confirms the original menu spelling");
	labels[0] = 'A';
	TrackSingle_Menu(&single, &menuLabels);
	CTR_TEST_CHECK(!TrackSingle_Title(&single, &modifiedExe, bootTitle, sizeof(bootTitle)), "ambiguous menu labels are rejected");
	memset(loader, 0, 104);
	size_t branch = PATCH_MUSIC_LOADER_START + 64;
	CtrTest_PutLE32(modified + branch - 8, UINT32_C(0x8e041a10)); /* lw a0,levelID(s0) */
	CtrTest_PutLE32(modified + branch - 4, UINT32_C(0x2403000e)); /* addiu v1,zero,14 */
	CtrTest_PutLE32(modified + branch, UINT32_C(0x14830010)); /* bne a0,v1,after */
	CtrTest_PutLE32(modified + branch + 8, UINT32_C(0x24060018));
	CtrTest_PutLE32(modified + branch + 12, UINT32_C(0x24050003));
	CtrTest_PutLE32(modified + branch + 16, UINT32_C(0x0c00cb4c));
	CtrTest_PutLE32(modified + branch + 24, UINT32_C(0x24060019));
	CtrTest_PutLE32(modified + branch + 28, UINT32_C(0x24050002));
	CtrTest_PutLE32(modified + branch + 32, UINT32_C(0x0c00cb4c));
	CTR_TEST_CHECK(PatchMusic_Level(&originalExe, &modifiedExe, &menu, 3) == 14,
	               "an explicit TrackROM pair uses the compared logical level, not its storage slot");
	modified[0x1deec + 2048] = 1;
	CTR_TEST_CHECK(PatchMusic_Level(&originalExe, &modifiedExe, &menu, 3) < 0,
	               "a modified audio lookup routine is not interpreted as the retail table");
	struct PatchMusic selection = {.originalExe = originalExe, .exe = modifiedExe, .menu = menu, .available = 1};
	CTR_TEST_CHECK(PatchMusic_SelectLevel(&selection, 3) == 3,
	               "an unrecognized mapping falls back to the physical circuit slot");
	CTR_TEST_CHECK(PatchMusic_SelectLevel(&selection, 18) < 0, "out-of-range slots are not used as audio indices");
	unsigned char allBytes[0x1224 + 18] = {0};
	selection.all = (struct PatchMusicBytes){allBytes, sizeof(allBytes)};
	/* lbu index; lui/addiu table; addu address; lbu mapped level. */
	static const uint32_t mapping[] = {0x9222f320, 0x3c038080, 0x2463f224, 0x00431021, 0x90440000};
	for (size_t i = 0; i < SDL_arraysize(mapping); i++) { CtrTest_PutLE32(modified + 0x3436c + i * 4, mapping[i]); }
	allBytes[0x1224 + 3] = 1;
	CTR_TEST_CHECK(PatchMusic_SelectLevel(&selection, 3) == 1, "recognized ALL.BIN mapping overrides the physical slot");
	allBytes[0x1224 + 3] = 18;
	CTR_TEST_CHECK(PatchMusic_SelectLevel(&selection, 3) == 3, "an invalid ALL.BIN level falls back to slot order");
	allBytes[0x1224 + 3] = 1;
	modified[0x3436f] ^= 0x80;
	CTR_TEST_CHECK(PatchMusic_SelectLevel(&selection, 3) == 3, "an altered loader signature does not trust the ALL.BIN table");

	CTR_TEST_SECTION("multi-track loader signatures");
	unsigned char *all = calloc(1, 0x2000);
	if (all == NULL) { CtrTest_Bail("cannot allocate multi-track fixture"); }
	static const uint32_t musicCode[] = {0x2c820013, 0x10400016, 0x3c02807f, 0x24421000,
	                                      0x00a22821, 0x90a30000, 0, 0x2c620012};
	static const uint32_t titleCode[] = {0x90830003, 0x3c02807f, 0x2c640012, 0x14800004,
	                                      0x24421100, 0x8c420048, 0x03e00008, 0};
	for (size_t i = 0; i < SDL_arraysize(musicCode); i++) { CtrTest_PutLE32(all + 0x100 + i * 4, musicCode[i]); }
	for (size_t i = 0; i < SDL_arraysize(titleCode); i++) { CtrTest_PutLE32(all + 0x200 + i * 4, titleCode[i]); }
	CtrTest_PutLE32(all + 0x300, UINT32_C(0x0c1fc040)); /* jal 807f0100 */
	all[0x1000 + 3] = 14;
	CtrTest_PutLE32(all + 0x1100 + 3 * 4, UINT32_C(0x807f1200));
	memcpy(all + 0x1200, "Custom Circuit", 15);
	struct PatchMusicBytes allLoader = {all, 0x2000};
	char title[64];
	CTR_TEST_CHECK(PatchMusic_AllBinTrack(&modifiedExe, &allLoader, 3, title, sizeof(title)) == 14 &&
	               strcmp(title, "Custom Circuit") == 0, "a recognized loader yields its own title and music mapping");
	all[0x1206] = '\n';
	CTR_TEST_CHECK(PatchMusic_AllBinTrack(&modifiedExe, &allLoader, 3, title, sizeof(title)) == 14 && title[0] == 0,
	               "invalid title bytes do not become metadata");
	all[0x100] ^= 1;
	CTR_TEST_CHECK(PatchMusic_AllBinTrack(&modifiedExe, &allLoader, 3, title, sizeof(title)) < 0,
	               "a changed music lookup is not interpreted as the recognized loader");
	free(all);

	memset(modified + PATCH_MUSIC_LOADER_START, 0, PATCH_MUSIC_LOADER_END - PATCH_MUSIC_LOADER_START);
	size_t init = 0x23e40, arrays = 0x24000;
	CtrTest_PutLE32(modified + init, UINT32_C(0x24a53800));
	CtrTest_PutLE32(modified + init + 16, UINT32_C(0x3c058003));
	CtrTest_PutLE32(modified + init + 20, UINT32_C(0x2406001c));
	CtrTest_PutLE32(modified + init + 24, UINT32_C(0x24a53820));
	CtrTest_PutLE32(modified + init + 28, UINT32_C(0x0c01df2e));
	CtrTest_PutLE32(modified + init + 32, UINT32_C(0x27a40018));
	CtrTest_PutLE32(modified + PATCH_MUSIC_LOADER_START + 8, UINT32_C(0x9046001c));
	CtrTest_PutLE32(modified + PATCH_MUSIC_LOADER_START + 16, UINT32_C(0x0c00cb4c));
	for (int i = 0; i < 27; i++) { modified[arrays + i] = i * 2; modified[arrays + 32 + i] = i * 2 + 1; }
	unsigned char vrmIDs[27], levIDs[27];
	CTR_TEST_CHECK(PatchLoader_Files(&modifiedExe, vrmIDs, levIDs) && vrmIDs[3] == 6 && levIDs[3] == 7,
	               "a recognized custom loader exposes its actual BIGFILE pairs");
	static const uint32_t titleLoader[] = {0x3c02807f, 0x3c05807f, 0x27a40020, 0x24421200,
	                                       0x00001825, 0x24a51300, 0x2408001b};
	for (size_t i = 0; i < SDL_arraysize(titleLoader); i++) { CtrTest_PutLE32(modified + 0x1000 + i * 4, titleLoader[i]); }
	unsigned char loaderTitles[0x400] = {0};
	for (int i = 0; i < 27; i++) { CtrTest_PutLE32(loaderTitles + 0x200 + i * 4, UINT32_C(0x807f1300)); }
	memcpy(loaderTitles + 0x300, "Imperial Grand Prix", sizeof("Imperial Grand Prix"));
	struct PatchMusicBytes advBytes = {loaderTitles, sizeof(loaderTitles)};
	CTR_TEST_CHECK(PatchLoader_Title(&modifiedExe, &advBytes, 3, title, sizeof(title)) &&
	               strcmp(title, "Imperial Grand Prix") == 0, "a matched loader title follows the selected pair index");
	CtrTest_PutLE32(loaderTitles + 0x200 + 4, UINT32_C(0x807f0000));
	CTR_TEST_CHECK(!PatchLoader_Title(&modifiedExe, &advBytes, 3, title, sizeof(title)),
	               "an out-of-range title pointer rejects the table");
	modified[arrays + 32 + 3] = 8;
	CTR_TEST_CHECK(!PatchLoader_Files(&modifiedExe, vrmIDs, levIDs),
	               "mismatched VRM and LEV indices reject the entire inferred mapping");
	free(retail);
	free(modified);
	PatchTest_AdvcMenu();
	PatchTest_Origins();
	PatchTest_AdvcSkins();

	unsigned char original[8192] = {0}, patched[8192] = {0}, exe[PATCH_MUSIC_SONG_TABLE + NATIVE_TRACK_RETAIL_MUSIC_COUNT] = {0};
	memcpy(original, "HOWL", 4);
	CtrTest_PutLE32(original + 16, 1);
	CtrTest_PutLE32(original + 28, 1);
	CtrTest_PutLE32(original + 32, 1);
	original[42] = 2; /* sample size, in eight-byte units */
	original[44] = 1; /* bank sector */
	original[46] = 3; /* song sector */
	original[2048] = 1; /* one sample, ID zero */
	CtrTest_PutLE32(original + 6144, 32);
	original[6148] = 1; /* one melodic instrument */
	original[6150] = 1; /* one song */
	memcpy(patched, original, sizeof(original));
	struct PatchMusic music = {.original.bytes = {original, sizeof(original)},
	                           .patched.bytes = {patched, sizeof(patched)}, .exe = {exe, sizeof(exe)},
	                           .originalExe = {exe, sizeof(exe)}};
	char output[PATCH_PATH_BYTES];
	ContentImport_Path(output, root, "synthetic.sca");
	CTR_TEST_CHECK(PatchMusic_Howl(&music.original) && PatchMusic_Howl(&music.patched),
	               "bounded HWL tables can be parsed");
	CTR_TEST_CHECK(PatchMusic_WriteSca(&music, 0, output), "a compatible bank and CSEQ produce an SCA");
	CTR_TEST_CHECK(PatchMusic_RetailMatch(&music, 3) == 3, "unchanged audio selects the matching retail level instead of custom SCA");
	CTR_TEST_CHECK(PatchMusic_RetailMatch(&music, NATIVE_TRACK_RETAIL_MUSIC_COUNT - 1) == NATIVE_TRACK_RETAIL_MUSIC_COUNT - 1,
	               "an unchanged battle arena song is retail music, not custom");
	/* One sequence: its note header (flags, unk), then a single end event after a
	   two-byte delta. The bytes after it and the alignment padding are never played. */
	enum { SEQUENCE = 6144 + 32, END_EVENT = SEQUENCE + PATCH_CSEQ_NOTE_HEADER + 2 };
	const unsigned char sequence[] = {0x80, 0x0b, 0x81, 0x00, PATCH_CSEQ_END};
	for (int disc = 0; disc < 2; disc++)
	{
		unsigned char *song = (disc == 0 ? original : patched) + 6144;
		CtrTest_PutLE32(song, 40);
		song[25] = 1;
		memcpy(song + SEQUENCE - 6144, sequence, sizeof(sequence));
	}
	patched[6144 + 22] = 0x55;
	patched[END_EVENT + 1] = 0x66;
	CTR_TEST_CHECK(PatchMusic_RetailMatch(&music, 3) == 3,
	               "a note header outside the event range, unplayed padding and bytes after the end opcode keep retail music");
	patched[END_EVENT - 1] = 1;
	CTR_TEST_CHECK(PatchMusic_RetailMatch(&music, 3) == -1, "a changed multi-byte delta is custom music");
	patched[END_EVENT - 1] = 0;
	patched[SEQUENCE + 1] = 0;
	CTR_TEST_CHECK(PatchMusic_RetailMatch(&music, 3) == -1, "a changed note header is custom music");
	memcpy(patched, original, sizeof(original));

	CTR_TEST_SECTION("arena candidate music");
	char arenaPrepared[PATCH_PATH_BYTES], arenaTrack[PATCH_PATH_BYTES], arenaFile[PATCH_PATH_BYTES];
	ContentImport_Path(arenaPrepared, root, "arena-prepared");
	ContentImport_Path(arenaTrack, arenaPrepared, "arena");
	CTR_TEST_CHECK(SDL_CreateDirectory(arenaTrack), "arena candidate fixture is created");
	const char *arenaFiles[] = {"track.lev", "track.vrm"};
	for (size_t i = 0; i < SDL_arraysize(arenaFiles); i++)
	{
		ContentImport_Path(arenaFile, arenaTrack, arenaFiles[i]);
		CtrTest_WriteFile(arenaFile, sequence, sizeof(sequence));
	}
	struct TrackOrigins arenaOrigins = {0};
	CTR_TEST_CHECK(TrackPair_WriteMusic(arenaPrepared, "arena", PATCH_TRACK_COUNT + 3, &music, &arenaOrigins) == LNG_RESULT_OK &&
	               arenaOrigins.scored == 1,
	               "an arena candidate's music is prepared");
	struct NativeTrackRegistry *arenaRegistry = NativeTrackRegistry_Create();
	const struct NativeTrackMetadata *arenaMetadata = arenaRegistry != NULL && NativeTrackLibrary_ReadDirectory(arenaRegistry, arenaTrack, "arena") ?
	    NativeTrackRegistry_Get(arenaRegistry, NATIVE_TRACK_CUSTOM_ID_BASE) : NULL;
	ContentImport_Path(arenaFile, arenaTrack, "track.sca");
	CTR_TEST_CHECK(arenaMetadata != NULL && NativeTrackLibrary_Music(arenaMetadata) == PATCH_TRACK_COUNT + 3 && !SDL_GetPathInfo(arenaFile, NULL),
	               "an unchanged arena song is stored as that arena's retail music without an SCA");
	NativeTrackRegistry_Destroy(arenaRegistry);
	unsigned char *retailExe = calloc(1, sizeof(exe));
	if (retailExe == NULL) { CtrTest_Bail("cannot allocate retail music fixture"); }
	memset(retailExe + PATCH_MUSIC_BANK_TABLE, 255, 18);
	retailExe[PATCH_MUSIC_BANK_TABLE + 5] = 0;
	music.originalExe = (struct PatchMusicBytes){retailExe, sizeof(exe)};
	CTR_TEST_CHECK(PatchMusic_RetailMatch(&music, 3) == 5, "retail audio redirected to a different level is identified by content");
	patched[6144 + 31] = 1;
	CTR_TEST_CHECK(PatchMusic_RetailMatch(&music, 3) < 0, "a modified song is not classified as retail");
	patched[6144 + 31] = 0;
	free(retailExe);
	FILE *file = fopen(output, "rb");
	unsigned char sca[2200] = {0};
	size_t n = file != NULL ? fread(sca, 1, sizeof(sca), file) : 0;
	if (file != NULL) { fclose(file); }
	CTR_TEST_CHECK(n == 2126 && memcmp(sca, "SCA\1BANK", 8) == 0 &&
	               memcmp(sca + 2076, "CSEQ", 4) == 0 && memcmp(sca + 2116, "SIZE", 4) == 0,
	               "SCA chunks contain the selected bank, sequence and sample sizes");
	patched[6144 + 8 + 6] = 1;
	CTR_TEST_CHECK(!PatchMusic_WriteSca(&music, 0, output), "an unavailable instrument sample is rejected");
	patched[6144 + 8 + 6] = 0;
	patched[2048 + PATCH_SCA_SECTOR] ^= 1;
	CTR_TEST_CHECK(!PatchMusic_WriteSca(&music, 0, output), "changed shared samples are not silently replaced by retail audio");
}

/* Optional diagnostics: caller supplies images and an output in scratch space. */
static int PatchTest_AudioLive(const char *base, const char *patched, const char *output, int slot)
{
	SDL_AtomicInt cancel = {0};
	struct PatchMusic music;
	PatchMusic_Open(&music, base, patched, &cancel);
	int level = PatchMusic_SelectLevel(&music, slot);
	int ok = level >= 0 && PatchMusic_WriteSca(&music, level, output);
	printf("available=%d slot=%d level=%d generated=%d\n", music.available, slot, level, ok);
	PatchMusic_Close(&music);
	return ok ? 0 : 1;
}

static void PatchTest_CopyDecoder(const char *root, const char *assets)
{
	char source[PATCH_PATH_BYTES], target[PATCH_PATH_BYTES], tools[PATCH_PATH_BYTES];
	ContentImport_Path(tools, root, "tools");
	SDL_CreateDirectory(tools);
	ContentImport_Path(source, assets, s_patchXdelta);
	ContentImport_Path(target, root, s_patchXdelta);
	if (!SDL_CopyFile(source, target)) { CtrTest_Bail("cannot copy xdelta3"); }
#ifndef _WIN32
	if (chmod(target, 0700) != 0) { CtrTest_Bail("cannot set xdelta3 permissions"); }
#endif
}

static void PatchTest_MountBase(const char *root, const char *assets, char *source)
{
	struct NativeRomCatalog catalog;
	char copy[PATCH_PATH_BYTES];
	if (!NativeRom_Scan(&catalog, assets) || catalog.files[NATIVE_DISC_IMAGE_BASE].status == NATIVE_ROM_MISSING ||
	    !ContentImport_Path(copy, root, "renamed base.bin") ||
	    !SDL_CopyFile(catalog.files[NATIVE_DISC_IMAGE_BASE].path, copy) ||
	    !NativeDiscImage_Mount(NATIVE_DISC_IMAGE_BASE, copy))
	{
		CtrTest_Bail("cannot mount the scratch copy of the base ROM");
	}
	if (source) { SDL_strlcpy(source, catalog.files[NATIVE_DISC_IMAGE_BASE].path, PATCH_PATH_BYTES); }
	PatchTest_CopyDecoder(root, assets);
}

static void PatchTest_ImportAudioLive(const char *root, const char *assets, const char *patch, const char *expected, const char *expectedAuthor,
                                      const char *slot)
{
	CTR_TEST_SECTION("complete xdelta import with music");
	char to[PATCH_PATH_BYTES];
	PatchTest_MountBase(root, assets, NULL);
	CTR_TEST_CHECK(NativeContentImport_Start(root, patch, TestRetailSource), "the local patch starts");
	int result;
	do { result = NativeContentImport_Poll(); if (result == 0) { SDL_Delay(20); } } while (result == 0);
	printf("%d\n", NativeContentImport_Message());
	CTR_TEST_CHECK(result > 0 && s_contentImportJob.musicGenerated == 1 && s_contentImportJob.musicSkipped == 0,
	               "the complete import generates a custom music file");
	char relative[PATCH_NAME_BYTES + 40];
	SDL_snprintf(relative, sizeof(relative), "tracks/%s-%s/track.sca", s_contentImportJob.name, slot);
	ContentImport_Path(to, root, relative);
	CTR_TEST_CHECK(PatchExtract_Different(expected, to) == 0, "installed audio matches the verified SCA");
	if (expectedAuthor != NULL)
	{
		ContentImport_Path(to, root, "tracks");
		struct NativeTrackRegistry *registry = NativeTrackLibrary_Scan(to, NULL);
		const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(registry, NATIVE_TRACK_CUSTOM_ID_BASE);
		int hasAuthor = track != NULL && track->author != NULL && track->author[0] != '\0';
		CTR_TEST_CHECK(strcmp(expectedAuthor, "-") == 0 ? !hasAuthor : hasAuthor && strcmp(track->author, expectedAuthor) == 0,
		               "installed metadata contains exactly the expected optional author");
		NativeTrackRegistry_Destroy(registry);
	}
	int clean = 1;
	SDL_EnumerateDirectory(root, PatchTest_NoTemporary, &clean);
	CTR_TEST_CHECK(clean, "temporary disc images and extracted files are removed");
	NativeContentImport_Shutdown();
}

/* Swap the two retail 1P pairs by exchanging their BIGFILE extents. Only the
 * scratch image's archive index changes; the track bytes come from the ROM.
 * This image is for extraction tests, not for booting on a console. */
static void PatchTest_SwapRetailPairs(const char *image)
{
	FILE *file = fopen(image, "r+b");
	uint32_t lba, bytes;
	unsigned char index[PATCH_DISC_DATA_BYTES], entry[8];
	if (file == NULL || !PatchDisc_FindBig(file, &lba, &bytes) || !PatchDisc_Sector(file, lba, index) ||
	    NativeBytes_ReadLE32(index) != 0 || NativeBytes_ReadLE32(index + 4) <= 9)
	{
		CtrTest_Bail("cannot read the retail BIGFILE index");
	}
	/* NTSC-U: proto8 VRM/LEV are entries 0/1; proto9 VRM/LEV are 8/9. */
	for (int role = 0; role < 2; role++)
	{
		unsigned char *first = index + 8 + role * 8;
		unsigned char *second = index + 8 + (8 + role) * 8;
		memcpy(entry, first, sizeof(entry));
		memcpy(first, second, sizeof(entry));
		memcpy(second, entry, sizeof(entry));
	}
	if (fseek(file, (long)((uint64_t)lba * PATCH_DISC_RAW_BYTES + PATCH_DISC_DATA_OFFSET), SEEK_SET) != 0 ||
	    fwrite(index, 1, sizeof(index), file) != sizeof(index) || fclose(file) != 0)
	{
		CtrTest_Bail("cannot write the scratch retail BIGFILE index");
	}
}

/* Opt-in only: generates its own patch from the supplied retail ROM. */
static void PatchTest_RetailLive(const char *root, const char *assets)
{
	CTR_TEST_SECTION("retail ROM xdelta integration");
	char from[PATCH_PATH_BYTES], to[PATCH_PATH_BYTES];
	PatchTest_MountBase(root, assets, from);
	const char *original = NativeDiscImage_Path(NATIVE_DISC_IMAGE_BASE);
	char target[PATCH_PATH_BYTES], patch[PATCH_PATH_BYTES];
	char bigfile[PATCH_PATH_BYTES], xdelta[PATCH_PATH_BYTES];
	ContentImport_Path(target, root, "retail-swap.bin");
	ContentImport_Path(patch, root, "RetailSwap.xdelta");
	ContentImport_Path(bigfile, root, "retail.big");
	ContentImport_Path(xdelta, root, s_patchXdelta);
	if (!SDL_CopyFile(original, target)) { CtrTest_Bail("cannot copy the scratch target image"); }
	PatchTest_SwapRetailPairs(target);
	struct ContentImportJob job = {0};
	if (!PatchDisc_ExtractBig(original, bigfile, &job.cancel)) { CtrTest_Bail("cannot extract the retail BIGFILE"); }
	const char *encode[] = {xdelta, "-e", "-s", original, target, patch, NULL};
	if (!PatchExtract_Process(&job.cancel, encode)) { CtrTest_Bail("cannot generate the retail-only xdelta fixture"); }
	CTR_TEST_CHECK(NativeContentImport_Start(root, patch, TestRetailSource), "a patch generated entirely from retail tracks starts");
	int result;
	do { result = NativeContentImport_Poll(); if (result == 0) { SDL_Delay(20); } } while (result == 0);
	printf("%d\n", NativeContentImport_Message());
	CTR_TEST_CHECK(result > 0, "the generated retail patch is applied, extracted and installed");
	ContentImport_Path(to, root, "tracks");
	struct NativeTrackScanResult scan;
	struct NativeTrackRegistry *registry = NativeTrackLibrary_Scan(to, &scan);
	CTR_TEST_CHECK(registry != NULL && scan.installed == 2 && scan.rejected == 0,
	               "only the two swapped retail circuits appear in the scratch library");
	for (int slot = 0; slot < 2; slot++)
	{
		for (int role = 0; role < 2; role++)
		{
			char expected[PATCH_PATH_BYTES], installed[PATCH_PATH_BYTES], relative[180];
			const char *extension = role == 0 ? "lev" : "vrm";
			ContentImport_Path(expected, root, "expected.bin");
			unsigned index = (unsigned)((1 - slot) * PATCH_FILES_PER_GROUP + (role == 0 ? 1 : 0));
			if (!PatchExtract_BigEntry(bigfile, index, expected)) { CtrTest_Bail("cannot read reference slot"); }
			SDL_snprintf(relative, sizeof(relative), "tracks/RetailSwap-%s/track.%s", s_patchTrackSlots[slot], extension);
			ContentImport_Path(installed, root, relative);
			CTR_TEST_CHECK(PatchExtract_Different(expected, installed) == 0,
			               "the imported file matches the opposite retail slot extracted from the original ROM");
		}
	}
	NativeTrackRegistry_Destroy(registry);
	CTR_TEST_CHECK(PatchExtract_Different(from, original) == 0, "the base ROM is unchanged after the complete import");
	int cleaned = 1;
	SDL_EnumerateDirectory(root, PatchTest_NoTemporary, &cleaned);
	CTR_TEST_CHECK(cleaned, "the complete real import removes all temporary images and extraction output");
	NativeContentImport_Shutdown();
}

/* Live patches use the retail NTSC-U English text indices (GAME_CHARACTER_METADATA);
   Oxide precedes Penta Penguin and Fake Crash in the language file. */
static bool PatchTest_LiveRetailSource(int id, struct NativeCharacterRetailSource *source)
{
	enum { LONG_NAMES = 44, SHORT_NAMES = 60, PEN = 13, OXIDE = 15 };
	if (!TestRetailSource(id, source)) { return false; }
	int text = id < PEN ? id : id == OXIDE ? PEN : id + 1;
	source->longName = LONG_NAMES + text;
	source->shortName = SHORT_NAMES + text;
	return true;
}

static int PatchTest_EqualXA(const char *left, const char *right)
{
	size_t aSize = 0, bSize = 0;
	unsigned char *a = SDL_LoadFile(left, &aSize), *b = SDL_LoadFile(right, &bSize);
	int equal = a != NULL && b != NULL && aSize == bSize && aSize % PATCH_DISC_RAW_BYTES == 0;
	if (!equal) { printf("XA size mismatch: %zu / %zu\n", aSize, bSize); }
	for (size_t at = 0; equal && at < aSize; at += PATCH_DISC_RAW_BYTES)
	{
		memset(a + at + 12, 0, 3); memset(b + at + 12, 0, 3);
		if (memcmp(a + at, b + at, PATCH_DISC_RAW_BYTES) != 0) { printf("XA differs in sector %zu\n", at / PATCH_DISC_RAW_BYTES); equal = 0; }
	}
	SDL_free(a); SDL_free(b);
	return equal;
}

static int s_textureUploads;
static unsigned int s_textureWords;
static void PatchTest_CountUpload(int x, int y, int width, int height, const uint16_t *pixels)
{
	(void)x; (void)y; (void)pixels;
	s_textureUploads++;
	s_textureWords += (unsigned int)(width * height);
}

/* Binds the HI model of a character like the game would and checks where its layouts end up. */
static void PatchTest_PrintTextures(const char *path)
{
	size_t size = 0;
	unsigned char *bytes = path != NULL ? SDL_LoadFile(path, &size) : NULL;
	NativeCharacterTextures_Reset();
	s_textureUploads = 0;
	s_textureWords = 0;
	enum NativeCharacterTexturesBind bound = bytes != NULL ? NativeCharacterTextures_Bind(path, bytes, size, PatchTest_CountUpload) : NATIVE_CHARACTER_TEXTURES_FAILED;
	uint32_t layouts[1024];
	size_t count = bytes != NULL ? NativeCharacterModel_TextureLayouts(bytes, size, layouts, SDL_arraysize(layouts)) : 0, outside = 0;
	for (size_t i = 0; bound == NATIVE_CHARACTER_TEXTURES_BOUND && i < count; i++)
	{
		unsigned int page = bytes[layouts[i] + 6] | bytes[layouts[i] + 7] << 8, clut = bytes[layouts[i] + 2] | bytes[layouts[i] + 3] << 8;
		unsigned int x = (clut & TEXTURE_CLUT_X_MASK) * NATIVE_VRAM_EXTENSION_PALETTE_WORDS;
		unsigned int width = page & NATIVE_VRAM_EXTENSION_8BIT ? NATIVE_VRAM_EXTENSION_WIDE_WORDS : NATIVE_VRAM_EXTENSION_PALETTE_WORDS;
		outside += (page & NATIVE_VRAM_EXTENSION_PAGE_BIT) == 0 || (clut >> TEXTURE_CLUT_Y_SHIFT) < NATIVE_VRAM_EXTENSION_PALETTE_Y ||
		           x < NATIVE_VRAM_EXTENSION_PALETTE_X || x + width > TEXTURE_VRAM_WIDTH;
	}
	printf("textures=%s uploads=%d words=%u layouts=%zu outside=%zu\n", bound == NATIVE_CHARACTER_TEXTURES_BOUND ? "bound" : bound == NATIVE_CHARACTER_TEXTURES_NONE ? "none" : "failed",
	       s_textureUploads, s_textureWords, count, outside);
	CTR_TEST_CHECK(bound != NATIVE_CHARACTER_TEXTURES_FAILED && outside == 0, "imported textures bind into the extension and the palette strip");
	SDL_free(bytes);
}

static void PatchTest_EmbeddedModel(unsigned char *model, unsigned int base, const char *name)
{
	enum { HEADER = 24, COMMANDS = 88, TABLE = 100, LAYOUT = 104, COLORS = 116 };
	SDL_strlcpy((char *)model, name, MEMORY_PACK_NAME_BYTES);
	NativeBytes_WriteLE16(model + MEMORY_PACK_ID, MEMORY_PACK_NO_ID);
	NativeBytes_WriteLE16(model + MEMORY_PACK_HEADER_COUNT, 1);
	CtrTest_PutLE32(model + MEMORY_PACK_HEADERS, base + HEADER);
	SDL_snprintf((char *)model + HEADER, MEMORY_PACK_NAME_BYTES, "%s_hi", name);
	CtrTest_PutLE32(model + HEADER + MEMORY_PACK_COMMANDS, base + COMMANDS);
	CtrTest_PutLE32(model + HEADER + MEMORY_PACK_LAYOUTS, base + TABLE);
	CtrTest_PutLE32(model + HEADER + MEMORY_PACK_COLORS, base + COLORS);
	CtrTest_PutLE32(model + COMMANDS + 4, 0x10001);
	CtrTest_PutLE32(model + COMMANDS + 8, MEMORY_PACK_COMMAND_END);
	CtrTest_PutLE32(model + TABLE, base + LAYOUT);
	NativeBytes_WriteLE16(model + LAYOUT + 6, NATIVE_VRAM_EXTENSION_8BIT);
	NativeBytes_WriteLE16(model + LAYOUT + 2, 1 << TEXTURE_CLUT_Y_SHIFT);
}

static bool s_swapImage, s_swapPalette;

static void PatchTest_SwapUpload(int x, int y, int width, int height, const uint16_t *pixels)
{
	(void)x;
	(void)width;
	(void)height;
	if (y >= NATIVE_VRAM_EXTENSION_PALETTE_Y) { s_swapPalette |= pixels[1] == 0x1234; }
	else { s_swapImage |= pixels[0] == 0x4321; }
}

static void PatchTest_Swap(const char *root)
{
	CTR_TEST_SECTION("Linked MP29 arrays at variable offsets");
	enum { LAYOUT = 104, IMAGE = 0, COLORS = 1, ICON = 2, ICON_NAME = 400, PIXELS = ICON_NAME + 32,
	       PALETTE = PIXELS + NATIVE_CHARACTER_ICON_WIDTH * NATIVE_CHARACTER_ICON_HEIGHT / 2,
	       RESOURCES = 96, BINDINGS = RESOURCES + 3 * LINK_RESOURCE_BYTES, PORTRAIT = BINDINGS + 2 * LINK_BINDING_BYTES };
	static unsigned char tables[PORTRAIT + LINK_BINDING_BYTES], data[PALETTE + 32];
	struct LinkedPack pack = {.data = data, .size = sizeof(data)};
	const unsigned int starts[] = {32, 192};
	const char *names[] = {"test", "test_lod"};
	memcpy(data, MEMORY_PACK_MAGIC, 4);
	memcpy(tables, MEMORY_PACK_MAGIC, 4);
	memcpy(tables + 32, "Pilot\0\0\0test", sizeof("Pilot\0\0\0test"));
	for (unsigned int i = 0; i < SDL_arraysize(names); i++)
	{
		unsigned char *model = data + starts[i];
		PatchTest_EmbeddedModel(model, MEMORY_PACK_BASE + starts[i], names[i]);
		memset(model + LAYOUT, 0, TEXTURE_LAYOUT_BYTES);
		unsigned char *binding = tables + BINDINGS + i * LINK_BINDING_BYTES;
		CtrTest_PutLE32(binding, MEMORY_PACK_BASE + starts[i] + LAYOUT);
		NativeBytes_WriteLE16(binding + 4, IMAGE);
		NativeBytes_WriteLE16(binding + 6, COLORS);
	}
	for (int i = 0; i < 3; i++) { CtrTest_PutLE32(tables + RESOURCES + i * LINK_RESOURCE_BYTES + 4, 1); }
	unsigned char *image = tables + RESOURCES + IMAGE * LINK_RESOURCE_BYTES;
	unsigned char *palette = tables + RESOURCES + COLORS * LINK_RESOURCE_BYTES;
	unsigned char *icon = tables + RESOURCES + ICON * LINK_RESOURCE_BYTES;
	NativeBytes_WriteLE16(image + 8, 1);
	NativeBytes_WriteLE16(image + 10, 1);
	CtrTest_PutLE32(image + 12, MEMORY_PACK_BASE + PIXELS);
	NativeBytes_WriteLE16(palette + 8, 16);
	NativeBytes_WriteLE16(palette + 10, 1);
	CtrTest_PutLE32(palette + 12, MEMORY_PACK_BASE + PALETTE);
	NativeBytes_WriteLE16(icon + 8, NATIVE_CHARACTER_ICON_WIDTH / 4);
	NativeBytes_WriteLE16(icon + 10, NATIVE_CHARACTER_ICON_HEIGHT);
	CtrTest_PutLE32(icon + 12, MEMORY_PACK_BASE + PIXELS);
	NativeBytes_WriteLE16(data + PIXELS, 0x4321);
	NativeBytes_WriteLE16(data + PALETTE + 2, 0x1234);
	memcpy(data + ICON_NAME, "test", sizeof("test"));
	CtrTest_PutLE32(tables + PORTRAIT, MEMORY_PACK_BASE + ICON_NAME + 20);
	NativeBytes_WriteLE16(tables + PORTRAIT + 4, ICON);
	NativeBytes_WriteLE16(tables + PORTRAIT + 6, COLORS);
	char folder[PATCH_PATH_BYTES], path[PATCH_PATH_BYTES];
	SDL_AtomicInt cancel = {0};
	struct NativeCharacterImport *batch = NativeCharacterImport_Create(TestRetailSource);
	ContentImport_Path(folder, root, "linked");
	CTR_TEST_CHECK(!Linked_Find(&pack, tables, BINDINGS + LINK_BINDING_BYTES), "an isolated pointer is not a binding table");
	CTR_TEST_CHECK(Linked_Find(&pack, tables, sizeof(tables)) &&
	               MemoryPack_ExtractLinked(batch, folder, tables, sizeof(tables), data, sizeof(data), &cancel) == LNG_RESULT_OK &&
	               NativeCharacterImport_Count(batch) == 1, "the linked pack supplies one racer with a LOD");
	const struct NativeCharacterImportCandidate *item = NativeCharacterImport_Get(batch, 0);
	CTR_TEST_CHECK(item && !strcmp(item->metadata.name, "Pilot"), "the label comes from the pack");
	if (item) { SDL_strlcpy(folder, item->metadata.directory, sizeof(folder)); }
	ContentImport_Path(path, folder, "models/med.ctr");
	size_t size = 0;
	unsigned char *bytes = SDL_LoadFile(path, &size);
	NativeCharacterTextures_Reset();
	CTR_TEST_CHECK(bytes && NativeCharacterTextures_Bind(path, bytes, size, PatchTest_SwapUpload) == NATIVE_CHARACTER_TEXTURES_BOUND &&
	               s_swapImage && s_swapPalette, "the LOD binds the indexed image and its separately referenced palette");
	SDL_free(bytes);
	struct NativeCharacterMetadata metadata = {0};
	CharacterImport_Path(metadata.iconPixels, folder, "icon/pixels.bin");
	CharacterImport_Path(metadata.iconClut, folder, "icon/palette.bin");
	unsigned short pixels[NATIVE_CHARACTER_ICON_WIDTH * NATIVE_CHARACTER_ICON_HEIGHT];
	CTR_TEST_CHECK(NativeCharacterLibrary_ReadIcon(&metadata, pixels) && pixels[0] == 0x1234, "the portrait uses 4-bit indices");
	pack.size--;
	CTR_TEST_CHECK(!Linked_Palette(&pack, COLORS) && !Linked_Palette(&pack, pack.resourceCount), "truncated and missing resources are rejected");
	NativeCharacterImport_Destroy(batch);
}

static void PatchTest_EmbeddedRacer(const char *root)
{
	char work[PATCH_PATH_BYTES];
	ContentImport_Path(work, root, "relative-model");
	SDL_AtomicInt cancel = {0};
	CTR_TEST_SECTION("Embedded racer and supplemental voice bank");
	for (unsigned int count = 1; count <= NATIVE_CHARACTER_XA_VOICES; count++)
	{
		unsigned int roles[NATIVE_CHARACTER_XA_VOICES];
		CharacterShortVoices_Roles(count, roles);
		bool used[NATIVE_CHARACTER_XA_VOICES] = {false};
		for (size_t role = 0; role < SDL_arraysize(roles); role++)
		{
			if (roles[role] < count) { used[roles[role]] = true; }
		}
		bool complete = true;
		for (unsigned int i = 0; i < count; i++) { complete &= used[i]; }
		CTR_TEST_CHECK(complete, "the fallback role mapping retains all available samples");
	}
	enum { BUNDLE_UPLOADS = 104, BUNDLE_COUNT = 4, BUNDLE_UPLOAD_BYTES = EMBEDDED_UPLOAD_BYTES,
	       BUNDLE_PIXELS = BUNDLE_UPLOADS + BUNDLE_COUNT * BUNDLE_UPLOAD_BYTES, BUNDLE_RAM = 0x80500000,
	       BUNDLE_NPC = 2400, BUNDLE_RACER = BUNDLE_NPC + 160, BUNDLE_END = BUNDLE_RACER + 160 };
	static unsigned char image[BUNDLE_END];
	PatchTest_EmbeddedModel(image + BUNDLE_NPC, 0, "pilot_npc");
	PatchTest_EmbeddedModel(image + BUNDLE_RACER, BUNDLE_RACER - BUNDLE_NPC, "pilot");
	for (unsigned int i = 0; i < BUNDLE_COUNT; i++)
	{
		unsigned char *upload = image + BUNDLE_UPLOADS + i * BUNDLE_UPLOAD_BYTES;
		NativeBytes_WriteLE16(upload + 2, i);
		NativeBytes_WriteLE16(upload + 4, i == 1 ? 256 : 1);
		NativeBytes_WriteLE16(upload + 6, 1);
	}
	unsigned char *icon = image + BUNDLE_UPLOADS + (BUNDLE_COUNT - 2) * BUNDLE_UPLOAD_BYTES;
	NativeBytes_WriteLE16(icon + 4, NATIVE_CHARACTER_ICON_WIDTH / 2);
	NativeBytes_WriteLE16(icon + 6, NATIVE_CHARACTER_ICON_HEIGHT);
	NativeBytes_WriteLE16(icon + BUNDLE_UPLOAD_BYTES + 4, 256);
	unsigned int offset = BUNDLE_PIXELS;
	for (int i = BUNDLE_COUNT - 1; i >= 0; i--)
	{
		unsigned char *upload = image + BUNDLE_UPLOADS + i * BUNDLE_UPLOAD_BYTES;
		CtrTest_PutLE32(upload + 8, BUNDLE_RAM + offset);
		offset += (unsigned int)Embedded_UploadBytes(upload);
	}
	CTR_TEST_CHECK(offset <= BUNDLE_NPC, "the uploads fit before the relative models");
	image[BUNDLE_PIXELS + 512] = 255;
	image[offset - 2] = 255;
	NativeBytes_WriteLE16(image + BUNDLE_PIXELS + 510, 0x1234);

	enum { FIRST = 13, COUNT = 5, EFFECTS = FIRST + COUNT, SAMPLES = COUNT + 1,
	       TABLE = 40 + SAMPLES * 4, BANK = 2 * PATCH_SCA_SECTOR };
	unsigned char audio[BANK + PATCH_SCA_SECTOR + COUNT * 16] = {0};
	memcpy(audio, "HOWL", 4);
	CtrTest_PutLE32(audio + 16, SAMPLES);
	CtrTest_PutLE32(audio + 20, EFFECTS);
	CtrTest_PutLE32(audio + 28, 2);
	CtrTest_PutLE32(audio + 32, 1);
	audio[TABLE + EFFECTS * 8 + 2] = 2;
	audio[BANK] = COUNT;
	for (unsigned int i = 0; i < COUNT; i++)
	{
		audio[42 + (i + 1) * 4] = 2;
		audio[BANK + 2 + i * 2] = (unsigned char)(i + 1);
		audio[TABLE + (FIRST + i) * 8 + 1] = (unsigned char)(i * 42);
		audio[TABLE + (FIRST + i) * 8 + 4] = (unsigned char)(i + 1);
	}
	unsigned char retail[40] = {0};
	CtrTest_PutLE32(retail + 20, FIRST);
	struct PatchHowl original = {.bytes = {retail, sizeof(retail)}, .samples = 1, .banks = 1};
	struct PatchHowl howl = {.bytes = {audio, sizeof(audio)}};
	struct PatchBank bank = {0};
	struct CharacterVoiceRange range = {0};
	/* Load the divisor, divide a0, take the remainder and add the effect base. */
	CtrTest_PutLE32(image + 12, 0x24030000 | COUNT);
	CtrTest_PutLE32(image + 20, 0x0083001b);
	CtrTest_PutLE32(image + 32, 0x00002010);
	CtrTest_PutLE32(image + 36, 0x08000000);
	CtrTest_PutLE32(image + 40, 0x24840000 | FIRST);
	CTR_TEST_CHECK(!CharacterShortVoices_Range(image, 40, &range) &&
	               CharacterShortVoices_Range(image, BUNDLE_NPC, &range) && range.first == FIRST && range.count == COUNT,
	               "the selector supplies the variable effect range only when complete");
	CTR_TEST_CHECK(PatchMusic_Howl(&howl) && CharacterShortVoices_Match(&original, &howl, range, &bank),
	               "the added bank contains every referenced sample");
	audio[TABLE + FIRST * 8 + 4] = 0;
	CTR_TEST_CHECK(!CharacterShortVoices_Match(&original, &howl, range, &bank), "a retail sample cannot replace a new effect");
	audio[TABLE + FIRST * 8 + 4] = 1;
	struct NativeCharacterImport *batch = NativeCharacterImport_Create(TestRetailSource);
	struct TextureSet set = {0};
	struct EmbeddedModels span;
	CTR_TEST_CHECK(Embedded_FindModels(image, sizeof(image), &span) && Embedded_Textures(image, span.base, &set) &&
	               Embedded_Extract(batch, work, image, &span, &set, &cancel) == LNG_RESULT_OK &&
	               CharacterShortVoices_Alternate(&batch->items[0].candidate.metadata, &howl, &bank, range) &&
	               NativeCharacterImport_SetVoices(batch, 0, NATIVE_CHARACTER_SOURCE_CUSTOM, true) &&
	               NativeCharacterImport_Count(batch) == 1, "only the playable racer is offered");
	char path[PATCH_PATH_BYTES];
	SDL_PathInfo info;
	const struct NativeCharacterImportCandidate *candidate = NativeCharacterImport_Get(batch, 0);
	CTR_TEST_CHECK(candidate &&
	               ContentImport_Path(path, candidate->metadata.directory, NATIVE_CHARACTER_TEXTURES_FILE) &&
	               SDL_GetPathInfo(path, &info), "the package contains its 8-bit texture");
	struct NativeCharacterMetadata metadata = {0};
	unsigned short pixels[NATIVE_CHARACTER_ICON_WIDTH * NATIVE_CHARACTER_ICON_HEIGHT];
	CTR_TEST_CHECK(candidate && NativeCharacterLibrary_ReadMetadata(candidate->metadata.directory, &metadata) &&
	               NativeCharacterLibrary_ReadIcon(&metadata, pixels) && pixels[0] == 0x1234, "the portrait retains palette index 255");
	CTR_TEST_CHECK(NativeCharacterModel_IsPodiumPose(metadata.models[NATIVE_CHARACTER_MODEL_PODIUM_WIN]) &&
	               NativeCharacterModel_IsPodiumPose(metadata.models[NATIVE_CHARACTER_MODEL_PODIUM_LOSE]), "both podium roles use the model without a kart");
	for (int i = 0; i < NATIVE_CHARACTER_SHORT_VOICES; i++)
	{
		struct NativeCharacterVoiceSample voice = {0};
		CTR_TEST_CHECK(metadata.muteMissingVoices && NativeCharacterLibrary_ReadVoiceFile(metadata.shortVoices[i], &voice) &&
		               voice.volume == (i ? 84 : 42), "the alternate bank supplies each short voice in role order");
		free(voice.data);
	}
	CTR_TEST_CHECK(!strcmp(metadata.shortVoices[0], metadata.xaVoices[0]) &&
	               !strcmp(metadata.shortVoices[1], metadata.xaVoices[2]) &&
	               strcmp(metadata.xaVoices[0], metadata.xaVoices[1]) != 0,
	               "queued boost and hurt use bank samples and retain their alternate calls");
	SDL_free(set.bytes);
	memset(image + BUNDLE_RACER, 0, BUNDLE_END - BUNDLE_RACER);
	PatchTest_EmbeddedModel(image + BUNDLE_RACER, BUNDLE_RACER - BUNDLE_NPC, "other");
	CTR_TEST_CHECK(Embedded_FindModels(image, sizeof(image), &span) && span.racer == BUNDLE_RACER && span.pose,
	               "relative headers are independent of racer and NPC names");
	CtrTest_PutLE32(icon + BUNDLE_UPLOAD_BYTES + 8, BUNDLE_RAM + BUNDLE_END);
	CTR_TEST_CHECK(!Embedded_Textures(image, span.base, &set), "an upload outside the pixel data is rejected");
	NativeCharacterImport_Destroy(batch);
}

/* One model in an MP29 pack: a header of its own, a command list that uses two layouts, and
   a word that only looks like a pointer, which a map built from the structure leaves alone. */
static void PatchTest_MemoryPack(const char *root)
{
	CTR_TEST_SECTION("racer models in a memory pack");
	enum { MODEL = 0x10, HEADER = 0x30, COMMANDS = 0x80, LAYOUTS = 0x90, COLORS = 0xa0, LOOKALIKE = 0xb0, SIZE = 0xc0 };
	unsigned char pack[SIZE] = {0};
	memcpy(pack, "MP29", 4);
	memcpy(pack + MODEL, "polodile", 8);
	NativeBytes_WriteLE16(pack + MODEL + 16, 0xffff);
	NativeBytes_WriteLE16(pack + MODEL + 18, 1);
	CtrTest_PutLE32(pack + MODEL + 20, MEMORY_PACK_BASE + HEADER);
	memcpy(pack + HEADER, "polodile_hi", sizeof("polodile_hi"));
	CtrTest_PutLE32(pack + HEADER + 0x20, MEMORY_PACK_BASE + COMMANDS);
	CtrTest_PutLE32(pack + HEADER + 0x28, MEMORY_PACK_BASE + LAYOUTS);
	CtrTest_PutLE32(pack + HEADER + 0x2c, MEMORY_PACK_BASE + COLORS);
	CtrTest_PutLE32(pack + COMMANDS, 0x01);
	CtrTest_PutLE32(pack + COMMANDS + 4, 0x02);
	CtrTest_PutLE32(pack + COMMANDS + 8, 0xffffffff);
	CtrTest_PutLE32(pack + LAYOUTS, MEMORY_PACK_BASE + COLORS);
	CtrTest_PutLE32(pack + LAYOUTS + 4, MEMORY_PACK_BASE + COLORS);
	CtrTest_PutLE32(pack + LOOKALIKE, MEMORY_PACK_BASE + COLORS);
	char directory[PATCH_PATH_BYTES], path[PATCH_PATH_BYTES];
	ContentImport_Path(directory, root, "memory-pack");
	SDL_CreateDirectory(directory);
	CTR_TEST_CHECK(MemoryPack_ExtractModels(pack, sizeof(pack), 609, directory), "a pack's models are written");
	ContentImport_Path(path, directory, "0609-00.ctr");
	size_t size = 0;
	unsigned char *file = SDL_LoadFile(path, &size);
	CTR_TEST_CHECK(file != NULL && size > sizeof(pack), "the model becomes a file of its own");
	if (file == NULL) { return; }
	uint32_t mapBytes = NativeBytes_ReadLE32(file + 4 + sizeof(pack) - MODEL);
	/* headers pointer, three header pointers and two layouts; the lookalike is not mapped */
	CTR_TEST_CHECK(mapBytes == 6 * sizeof(uint32_t), "its pointer map follows the structure, not the values");
	CTR_TEST_CHECK(NativeBytes_ReadLE32(file + 4 + 20) == HEADER - MODEL, "pointers become relative to the model");
	SDL_free(file);
	pack[MODEL + 20] = 0;
	CTR_TEST_CHECK(MemoryPack_ExtractModels(pack, sizeof(pack), 610, directory), "a model that does not validate is skipped");
}

int main(int argc, char **argv)
{
	if (argc == 4 && strcmp(argv[1], "--extract-big") == 0)
	{
		SDL_AtomicInt cancel = {0};
		return PatchDisc_ExtractBig(argv[2], argv[3], &cancel) ? 0 : 1;
	}
	if (argc == 4 && strcmp(argv[1], "--inspect-loader") == 0)
	{
		SDL_AtomicInt cancel = {0};
		struct PatchMusic music;
		PatchMusic_Open(&music, argv[2], argv[3], &cancel);
		unsigned char vrm[27], lev[27];
		int hasLoader = PatchLoader_Files(&music.exe, vrm, lev);
		char title[256];
		int level = PatchMusic_AllBinTrack(&music.exe, &music.all, 10, title, sizeof(title));
		printf("loader=%d all-level=%d title=%s\n", hasLoader, level, level >= 0 ? title : "-");
		if (hasLoader)
		{
			int found = PatchLoader_Title(&music.exe, &music.loaderTitles, 0, title, sizeof(title));
			printf("first pair: %u/%u title=%s\n", vrm[0], lev[0], found ? title : "-");
		}
		struct TrackUnlimited unlimited;
		TrackUnlimited_Open(&unlimited, argv[3], &cancel);
		for (int arena = 0; arena < PATCH_ARENA_COUNT; arena++)
		{
			int found = TrackUnlimited_Title(&unlimited, arena, title, sizeof(title));
			printf("arena %d title=%s retail-music=%d\n", arena, found ? title : "-", PatchMusic_RetailMatch(&music, PATCH_TRACK_COUNT + arena));
		}
		TrackUnlimited_Close(&unlimited);
		PatchMusic_Close(&music);
		return 0;
	}
	if (argc == 6 && strcmp(argv[1], "--audio-live") == 0)
	{
		return PatchTest_AudioLive(argv[2], argv[3], argv[4], atoi(argv[5]));
	}
	if (argc == 3 && strcmp(argv[1], "--child") == 0)
	{
		return strcmp(argv[2], "path with spaces & symbols") == 0 ? 0 : 1;
	}
	if (argc == 2 && strcmp(argv[1], "--wait-child") == 0)
	{
		SDL_Delay(10000);
		return 0;
	}
	char root[PATCH_PATH_BYTES];
	CtrTestScratch_Open(root, sizeof(root), "test-track-patch", NULL);
	NativeExternalFile_RemoveTree(root);
	SDL_CreateDirectory(root);
	if (((argc == 4 || argc == 6) && strcmp(argv[1], "--import-patch-live") == 0) ||
	    (argc == 5 && strcmp(argv[1], "--character-patch-live") == 0))
	{
		char target[PATCH_PATH_BYTES], work[PATCH_PATH_BYTES];
		PatchTest_MountBase(root, argv[2], NULL);
		ContentImport_Path(work, root, "work");
		SDL_CreateDirectory(work);
		struct ContentImportJob job = {.retail = PatchTest_LiveRetailSource};
		SDL_strlcpy(job.assets, root, sizeof(job.assets));
		SDL_strlcpy(job.patch, argv[3], sizeof(job.patch));
		SDL_strlcpy(job.name, "live", sizeof(job.name));
		int count = 0;
		enum ExpandedLngString error = XdeltaJob_Run(&job, work, &count);
		printf("tracks=%d characters=%zu music=%d skipped=%d error=%d\n", count, job.characterCount, job.musicGenerated, job.musicSkipped, error);
		char preparedTracks[PATCH_PATH_BYTES];
		ContentImport_Path(preparedTracks, work, "prepared");
		struct NativeTrackRegistry *tracks = NativeTrackLibrary_Scan(preparedTracks, NULL);
		for (size_t i = 0; i < NativeTrackRegistry_Count(tracks); i++)
		{
			const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(tracks, NATIVE_TRACK_CUSTOM_ID_BASE + (int)i);
			printf("track=%s title=%s music=%s\n", track->identity, track->title, track->musicPath != NULL ? "custom" : track->music != NULL ? track->music : "fallback");
		}
		NativeTrackRegistry_Destroy(tracks);
		printf("adventure=%s\n", job.adventureFound ? job.adventure.name : "-");
		for (int stop = 0; job.adventureFound && stop < NATIVE_IMPORT_ADVENTURE_STOPS; stop++)
		{
			const struct NativeImportAdventureTrack *track = &job.adventure.stops[stop];
			printf("stop %d retail=%d track=%s title=%s\n", stop, track->retailLevel, track->identity, track->title);
		}
		for (int i = 0; job.adventureFound && i < NATIVE_IMPORT_ADVENTURE_BOSSES; i++)
		{
			printf("boss %d retail=%d character=%s\n", i, job.adventure.bosses[i].character, job.adventure.bosses[i].identity);
		}
		CTR_TEST_CHECK(error == LNG_RESULT_OK && (count > 0 || job.characterCount > 0),
		               "a supplied patch imports recognized content into a disposable library");
		if (job.characterCount != 0)
		{
			ContentImport_Path(target, root, "characters");
			CTR_TEST_CHECK(NativeCharacterLibrary_Refresh(target) && NativeCharacterLibrary_Count() == job.characterCount,
			               "real imported characters are admitted by the runtime library");
			for (size_t i = 0; i < NativeCharacterLibrary_Count(); i++)
			{
				const struct NativeCharacterMetadata *entry = NativeCharacterLibrary_Get(i);
				printf("character=%s name=%s short_name=%s base=%s directory=%s\n", entry->identity, entry->name, entry->shortName, entry->base,
				       strrchr(entry->directory, '/') + 1);
				printf("boost_short=%s hurt_short=%s\n",
				       entry->shortVoices[0][0] ? "custom" : "fallback", entry->shortVoices[1][0] ? "custom" : "fallback");
				for (int role = 0; role < NATIVE_CHARACTER_SHORT_VOICES + NATIVE_CHARACTER_XA_VOICES; role++)
				{
					bool queued = role >= NATIVE_CHARACTER_SHORT_VOICES;
					int slot = queued ? role - NATIVE_CHARACTER_SHORT_VOICES : role;
					const char *path = queued ? entry->xaVoices[slot] : entry->shortVoices[slot];
					const char *extension = strrchr(path, '.');
					if (!extension || SDL_strcasecmp(extension, ".sfx")) { continue; }
					struct NativeCharacterVoiceSample sample = {0};
					uint64_t hash = 0;
					CTR_TEST_CHECK(NativeCharacterLibrary_ReadVoiceFile(path, &sample) && NativeHash_File(path, &hash),
					               "a published voice effect is readable by the runtime");
					printf("voice_hash %s %016llx\n", NativeCharacterLibrary_VoiceKey(slot, queued), (unsigned long long)hash);
					free(sample.data);
				}
				int lines = 0;
				for (int line = 0; line < NATIVE_CHARACTER_XA_VOICES; line++) { lines += entry->xaVoices[line][0] != '\0'; }
				for (int detail = 0; detail < NATIVE_CHARACTER_MODEL_DETAILS; detail++)
				{
					const char *model = NativeCharacterLibrary_ModelPath(entry, detail);
					printf("%s=%s%s", NativeCharacterLibrary_ModelKey(detail), model != NULL ? strrchr(model, '/') + 1 : "fallback",
					       detail + 1 < NATIVE_CHARACTER_MODEL_DETAILS ? " " : "\n");
				}
				const char *hi = NativeCharacterLibrary_ModelPath(entry, NATIVE_CHARACTER_MODEL_HI);
				const char *med = NativeCharacterLibrary_ModelPath(entry, NATIVE_CHARACTER_MODEL_MED);
				PatchTest_PrintTextures(hi);
				if (med && hi && strcmp(med, hi)) { PatchTest_PrintTextures(med); }
				const char *pose = NativeCharacterLibrary_ModelPath(entry, NATIVE_CHARACTER_MODEL_PODIUM_WIN);
				if (pose) { PatchTest_PrintTextures(pose); }
				if (entry->iconPixels[0])
				{
					unsigned short pixels[NATIVE_CHARACTER_ICON_WIDTH * NATIVE_CHARACTER_ICON_HEIGHT];
					CTR_TEST_CHECK(NativeCharacterLibrary_ReadIcon(entry, pixels), "the runtime decodes the published portrait");
				}
				printf("icon=%s lines=%d\n", entry->iconPixels[0] && strstr(entry->iconPixels, "/icon/pixels.bin") != NULL ? "custom" : "fallback", lines);
				if (argc == 5)
				{
					char expected[PATCH_PATH_BYTES];
					ContentImport_Path(expected, argv[4], "icon/pixels.bin");
					CTR_TEST_CHECK(PatchExtract_Different(entry->iconPixels, expected) == 0, "the imported icon pixels equal the independently extracted fixture");
					ContentImport_Path(expected, argv[4], "icon/palette.bin");
					CTR_TEST_CHECK(PatchExtract_Different(entry->iconClut, expected) == 0, "the imported icon palette equals the independently extracted fixture");
					CTR_TEST_CHECK(lines == NATIVE_CHARACTER_XA_VOICES, "all expected changed XA voice roles are imported");
					for (int line = 0; line < NATIVE_CHARACTER_XA_VOICES; line++)
					{
						char name[64];
						SDL_snprintf(name, sizeof(name), "audio/%s.xa", NativeCharacterLibrary_VoiceKey(line, true));
						ContentImport_Path(expected, argv[4], name);
						int equal = PatchTest_EqualXA(entry->xaVoices[line], expected);
						if (!equal) { printf("XA role %d\n", line); }
						CTR_TEST_CHECK(equal, "the imported voice matches the independently isolated XA channel");
					}
					for (int voice = 0; voice < NATIVE_CHARACTER_SHORT_VOICES; voice++)
					{
						char name[64];
						SDL_snprintf(name, sizeof(name), "audio/%s.sfx", NativeCharacterLibrary_VoiceKey(voice, false));
						ContentImport_Path(expected, argv[4], name);
						CTR_TEST_CHECK(PatchExtract_Different(entry->shortVoices[voice], expected) == 0,
						               "the imported short voice equals the independently extracted HOWL sample");
					}
				}
				for (int voice = 0; voice < NATIVE_CHARACTER_SHORT_VOICES; voice++)
				{
					if (entry->shortVoices[voice][0] == '\0') { continue; }
					struct NativeCharacterVoiceSample sample = {0};
					CTR_TEST_CHECK(NativeCharacterLibrary_ReadVoice(entry->directory, voice, &sample),
					               "the runtime reads each imported short voice");
					free(sample.data);
				}
			}
			NativeCharacterLibrary_Shutdown();
		}
		NativeCharacterImport_Destroy(job.characters);
		if (argc == 6)
		{
			char relative[PATCH_PATH_BYTES];
			SDL_snprintf(relative, sizeof(relative), "tracks/%s/track.ini", argv[4]);
			ContentImport_Path(target, root, relative);
			size_t bytes = 0;
			char *manifest = SDL_LoadFile(target, &bytes);
			CTR_TEST_CHECK(manifest != NULL && strstr(manifest, argv[5]) != NULL,
			               "the expected title is attached to the selected BIGFILE pair");
			SDL_free(manifest);
		}
	}
	else if (argc >= 5 && argc <= 7 && strcmp(argv[1], "--import-audio-live") == 0)
	{
		PatchTest_ImportAudioLive(root, argv[2], argv[3], argv[4], argc >= 6 ? argv[5] : NULL, argc == 7 ? argv[6] : "island1");
	}
	else if (argc == 3 && strcmp(argv[1], "--retail-live") == 0)
	{
		PatchTest_RetailLive(root, argv[2]);
	}
	else
	{
		PatchTest_Disc(root);
		PatchTest_RetailNames(root);
		PatchTest_Collect(root);
		PatchTest_AppendedMap(root);
		PatchTest_RecordedMotion();
		PatchTest_SharedRoad();
		PatchTest_TaggedLev();
		PatchTest_CompressedLev();
		PatchTest_OverlayTitles();
		PatchTest_OverlayProps();
		PatchTest_WeightedMotion();
		PatchTest_Appended(root);
	PatchTest_InstalledCopies(root);
		PatchTest_Adventure(root);
		PatchTest_MemoryPack(root);
		PatchTest_EmbeddedRacer(root);
		PatchTest_Swap(root);
		PatchTest_MixedCharacters(root);
		PatchTest_Author(root);
		PatchTest_Worker(root);
		PatchTest_Process();
		PatchTest_UnlimitedTitles();
		PatchTest_Music(root);
	}
	NativeDiscImage_Mount(NATIVE_DISC_IMAGE_BASE, NULL);
	NativeExternalFile_RemoveTree(root);
	CtrTestScratch_Remove("test-track-patch", NULL);
	return CtrTest_Summary();
}
