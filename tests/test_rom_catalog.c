#include "shared/ctr_test_disc.h"
#include <platform/native_disc_image.c>
#include <platform/native_rom_catalog.c>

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
		CTR_TEST_CHECK(stream && NativeRom_Checksum(stream, &crc) && crc == SDL_crc32(0, bytes, count),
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
	CTR_TEST_CHECK(NativeRom_Scan(&catalog, assets), "scan synthetic discs");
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

	const char *names[] = {"Z.bin", "my disc.BiN", "eu.BIN", "A.bin", "A.cue"};
	for (size_t i = 0; i < SDL_arraysize(names); i++)
	{
		snprintf(path, sizeof(path), "%s%s", dir, names[i]);
		SDL_RemovePath(path);
	}
	CTR_TEST_CHECK(NativeRom_Scan(&catalog, assets) && base->status == NATIVE_ROM_MISSING && pal->status == NATIVE_ROM_MISSING,
	               "refresh clears removed discs");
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
