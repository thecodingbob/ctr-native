#include "shared/ctr_test_disc.h"
#include <platform/native_disc_image.c>
static int s_binOpens;
static bool s_blockPal;
static char s_lastBin[NATIVE_DISC_IMAGE_PATH_MAX];

static SDL_IOStream *TestRom_Open(const char *path, const char *mode)
{
	const char *extension = strrchr(path, '.');
	if (extension && !SDL_strcasecmp(extension, ".bin"))
	{
		s_binOpens++;
		if (s_blockPal && SDL_strstr(path, "eu.BIN")) { return NULL; }
		SDL_strlcpy(s_lastBin, path, sizeof(s_lastBin));
	}
	return SDL_IOFromFile(path, mode);
}

#define SDL_IOFromFile TestRom_Open
#include <platform/native_rom_catalog.c>
#undef SDL_IOFromFile

static void TestRom_Checksums(void)
{
	CTR_TEST_SECTION("whole-image CRC32");
	static u8 bytes[65536 + 31];
	for (size_t i = 0; i < sizeof(bytes); i++) { bytes[i] = (u8)(i * 13 + 7); }
	for (size_t tail = 0; tail < 8; tail++)
	{
		size_t count = sizeof(bytes) - tail;
		SDL_IOStream *stream = SDL_IOFromConstMem(bytes, count);
		u32 crc;
		CTR_TEST_CHECK(stream && NativeRom_Checksum(stream, &crc, NULL, NULL) && crc == SDL_crc32(0, bytes, count),
		               "block and tail processing match SDL CRC32");
		SDL_CloseIO(stream);
	}
	CTR_TEST_CHECK(NativeRom_Verify(NATIVE_DISC_IMAGE_BASE, 0x9a742438u) == NATIVE_ROM_VERIFIED, "US retail checksum");
	CTR_TEST_CHECK(NativeRom_Verify(NATIVE_DISC_IMAGE_EUROPE, 0x2a98762fu) == NATIVE_ROM_VERIFIED &&
	               NativeRom_Verify(NATIVE_DISC_IMAGE_EUROPE, 0xf21229a3u) == NATIVE_ROM_VERIFIED, "both PAL checksums");
	CTR_TEST_CHECK(NativeRom_Verify(NATIVE_DISC_IMAGE_BASE, 0x2a98762fu) == NATIVE_ROM_MISMATCH, "checksums are region specific");
}

static void TestRom_Priority(void)
{
	CTR_TEST_SECTION("deterministic selection");
	struct NativeRomCatalog catalog = {0};
	struct NativeRomFile bad = {.id = NATIVE_DISC_IMAGE_BASE, .status = NATIVE_ROM_MISMATCH, .path = "a.bin"};
	struct NativeRomFile good = {.id = NATIVE_DISC_IMAGE_BASE, .status = NATIVE_ROM_VERIFIED, .path = "Z.bin"};
	struct NativeRomFile first = {.id = NATIVE_DISC_IMAGE_BASE, .status = NATIVE_ROM_VERIFIED, .path = "b.bin"};
	CTR_TEST_CHECK(NativeRom_Consider(&catalog, &bad) && NativeRom_Consider(&catalog, &good), "verified beats an earlier filename");
	CTR_TEST_CHECK(!NativeRom_Consider(&catalog, &bad), "a mismatch cannot displace a verified copy");
	CTR_TEST_CHECK(NativeRom_Consider(&catalog, &first) && !NativeRom_Consider(&catalog, &good), "alphabetical order ignores case");
	CTR_TEST_CHECK(!strcmp(catalog.files[NATIVE_DISC_IMAGE_BASE].path, "b.bin"), "the selected path is owned by the catalog");
}

static void TestRom_Cache(const char *assets, const char *dir, struct NativeRomCatalog *catalog)
{
	CTR_TEST_SECTION("incremental ROM cache");
	char cache[1024], path[1024], renamed[1024];
	snprintf(cache, sizeof(cache), "%s%s", dir, ROM_CACHE_NAME);
	snprintf(path, sizeof(path), "%snew.bin", dir);
	snprintf(renamed, sizeof(renamed), "%srenamed.BIN", dir);
	SDL_PathInfo info = {0};
	CTR_TEST_CHECK(SDL_GetPathInfo(cache, &info), "cold scan creates a cache");
	Uint64 initialSize = info.size;
	s_binOpens = 0;
	CTR_TEST_CHECK(NativeRom_Scan(catalog, assets) && s_binOpens == 0, "warm scan opens no BIN, including duplicates and unknown IDs");
	TestDisc_Create(dir, "new.bin", 19, 'N', "BOOT=cdrom:/SCES_021.05;1");
	CTR_TEST_CHECK(NativeRom_Scan(catalog, assets) && s_binOpens == 1 && strstr(s_lastBin, "/new.bin"),
	               "adding a file opens only the new BIN");
	CTR_TEST_CHECK(SDL_GetPathInfo(cache, &info) && info.size > initialSize, "new BIN has a persistent record");
	s_binOpens = 0;
	TestDisc_Create(dir, "new.bin", 25, 'C', "BOOT=cdrom:/SCUS_944.26;1");
	CTR_TEST_CHECK(NativeRom_Scan(catalog, assets) && s_binOpens == 1 && strstr(s_lastBin, "/new.bin"),
	               "changing one BIN opens only that file");
	s_binOpens = 0;
	CTR_TEST_CHECK(SDL_RenamePath(path, renamed) && NativeRom_Scan(catalog, assets) && s_binOpens == 1 &&
	               strstr(s_lastBin, "/renamed.BIN"), "renaming invalidates just the new path");
	s_binOpens = 0;
	CTR_TEST_CHECK(SDL_RemovePath(renamed) && NativeRom_Scan(catalog, assets) && s_binOpens == 0 &&
	               SDL_GetPathInfo(cache, &info) && info.size == initialSize, "removal prunes only the obsolete record");
	size_t size = 0;
	u8 *bytes = SDL_LoadFile(cache, &size);
	if (!bytes || size <= sizeof(ROM_CACHE_VERSION)) { CtrTest_Bail("cannot read cache fixture"); }
	struct RomCacheRecord record;
	if (size < sizeof(ROM_CACHE_VERSION) + sizeof(record)) { CtrTest_Bail("incomplete cache fixture"); }
	u8 *first = bytes + sizeof(ROM_CACHE_VERSION);
	memcpy(&record, first, sizeof(record));
	record.modified--;
	record.digest = RomCache_Digest(&record);
	memcpy(first, &record, sizeof(record));
	CTR_TEST_CHECK(SDL_SaveFile(cache, bytes, size) && NativeRom_Scan(catalog, assets) && s_binOpens == 1 &&
	               strstr(s_lastBin, "/A.bin"), "a timestamp change alone invalidates just one BIN");
	s_binOpens = 0;
	first[0] ^= 1;
	CTR_TEST_CHECK(SDL_SaveFile(cache, bytes, size) && NativeRom_Scan(catalog, assets) && s_binOpens == 1 &&
	               strstr(s_lastBin, "/A.bin"), "one damaged record leaves all other BINs cached");
	SDL_free(bytes);
	s_binOpens = 0;
	CTR_TEST_CHECK(SDL_SaveFile(cache, "old", 3) && NativeRom_Scan(catalog, assets) && s_binOpens == 4,
	               "unusable cache is rebuilt from the four BINs");
	s_binOpens = 0;
	CTR_TEST_CHECK(NativeRom_Scan(catalog, assets) && s_binOpens == 0, "rebuilt cache is reusable");
	CTR_TEST_CHECK(catalog->files[NATIVE_DISC_IMAGE_EUROPE].status == NATIVE_ROM_MISMATCH &&
	               !strcmp(NativeRom_Filename(&catalog->files[NATIVE_DISC_IMAGE_BASE]), "my disc.BiN"),
	               "warm scan restores both regional choices and the mismatch status");
	CTR_TEST_CHECK(SDL_RemovePath(cache) && SDL_CreateDirectory(cache), "block the cache destination");
	CTR_TEST_CHECK(NativeRom_Scan(catalog, assets) && s_binOpens == 4 &&
	               catalog->files[NATIVE_DISC_IMAGE_EUROPE].status == NATIVE_ROM_MISMATCH,
	               "an unwritable cache never prevents discovery");
	CTR_TEST_CHECK(SDL_RemovePath(cache) && NativeRom_Scan(catalog, assets), "restore the cache after a write failure");
}

static void TestRom_Scan(void)
{
	CTR_TEST_SECTION("catalog discovery");
	char assets[768], dir[800], path[1024];
	CtrTestScratch_Open(assets, sizeof(assets), "test-rom-catalog", NULL);
	snprintf(dir, sizeof(dir), "%sROMS/", assets);
	struct NativeRomCatalog catalog = {0};
	struct NativeRomFile *base = &catalog.files[NATIVE_DISC_IMAGE_BASE];
	struct NativeRomFile *pal = &catalog.files[NATIVE_DISC_IMAGE_EUROPE];
	const char *us = "BOOT = cdrom:\\SCUS_944.26;1";
	TestDisc_Create(assets, "ctr-u.bin", 18, 'U', us);
	CTR_TEST_CHECK(NativeRom_Scan(&catalog, assets) && base->status == NATIVE_ROM_MISSING, "ignore old paths without ROMS");
	if (!SDL_CreateDirectory(dir)) { CtrTest_Bail("cannot create ROMS"); }

	TestDisc_Create(dir, "Z.bin", 18, 'U', us);
	TestDisc_Create(dir, "my disc.BiN", 18, 'U', us);
	TestDisc_Create(dir, "eu.BIN", 19, 'E', "BOOT=cdrom:/sces_021.05;1");
	TestDisc_Create(dir, "A.bin", 18, 'X', "BOOT=cdrom:/SLUS_999.99;1");
	TestDisc_Create(dir, "A.cue", 18, 'U', us);
	u32 generation = NativeDiscImage_Generation();
	s_binOpens = 0;
	s_blockPal = true;
	CTR_TEST_CHECK(NativeRom_Scan(&catalog, assets) && s_binOpens == 4, "cold scan opens each BIN just once");
	CTR_TEST_CHECK(base->status == NATIVE_ROM_MISMATCH && pal->status == NATIVE_ROM_MISSING,
	               "an unreadable PAL does not hide the usable base");
	s_blockPal = false;
	s_binOpens = 0;
	CTR_TEST_CHECK(NativeRom_Scan(&catalog, assets) && s_binOpens == 1 && SDL_strstr(s_lastBin, "eu.BIN"),
	               "only the failed image is retried when it becomes readable");
	CTR_TEST_CHECK(base->status == NATIVE_ROM_MISMATCH && !strcmp(NativeRom_Filename(base), "my disc.BiN"),
	               "select the first known BIN by name even without a verified copy");
	CTR_TEST_CHECK(pal->status == NATIVE_ROM_MISMATCH && !strcmp(NativeRom_Filename(pal), "eu.BIN"),
	               "PAL remains independent of the base disc");
	CTR_TEST_CHECK(NativeDiscImage_Generation() == generation, "discovery never changes mounted images");
	struct NativeRomFile file;
	snprintf(path, sizeof(path), "%sA.bin", dir);
	CTR_TEST_CHECK(NativeRom_Identify(path, &file) == NATIVE_ROM_UNKNOWN && !file.crc32 && !NativeRom_Consider(&catalog, &file),
	               "unknown executable is skipped before checksum");
	snprintf(path, sizeof(path), "%sabsent.bin", dir);
	CTR_TEST_CHECK(NativeRom_Identify(path, &file) == NATIVE_ROM_IO_ERROR, "missing source is not a checksum mismatch");
	CTR_TEST_CHECK(!NativeRom_Scan(&catalog, "") && pal->status == NATIVE_ROM_MISMATCH, "failed refresh preserves the snapshot");

	TestRom_Cache(assets, dir, &catalog);
	const char *names[] = {"Z.bin", "my disc.BiN", "eu.BIN", "A.bin", "A.cue"};
	for (size_t i = 0; i < SDL_arraysize(names); i++)
	{
		snprintf(path, sizeof(path), "%s%s", dir, names[i]);
		SDL_RemovePath(path);
	}
	CTR_TEST_CHECK(NativeRom_Scan(&catalog, assets) && base->status == NATIVE_ROM_MISSING && pal->status == NATIVE_ROM_MISSING,
	               "refresh clears removed discs");
	snprintf(path, sizeof(path), "%s%s", dir, ROM_CACHE_NAME);
	SDL_PathInfo info;
	CTR_TEST_CHECK(!SDL_GetPathInfo(path, &info), "removing the final BIN clears the cache");
	SDL_RemovePath(dir);
	CtrTestScratch_Remove("test-rom-catalog", "ctr-u.bin");
}

int main(void)
{
	TestRom_Checksums();
	TestRom_Priority();
	TestRom_Scan();
	return CtrTest_Summary();
}
