#include "shared/ctr_test_disc.h"
#include <platform/native_disc_image.c>
#include <platform/native_external_file.h>
#include <platform/native_rom_import.h>

static bool s_blockBin;
static int s_binOpens;
static bool s_cancelScan;
static int s_scanReads;
static SDL_IOStream *s_scanStream;

static bool TestImport_Publish(char *temporary, const char *path)
{
	if (s_blockBin && SDL_strcasestr(path, ".bin"))
	{
		if (!SDL_SaveFile(path, "other", 5)) { CtrTest_Bail("cannot simulate a concurrent install"); }
	}
	return NativeExternalFile_PublishNew(temporary, path);
}

static SDL_IOStream *TestImport_Open(const char *path, const char *mode)
{
	if (SDL_strcasestr(path, ".bin")) { s_binOpens++; }
	SDL_IOStream *stream = SDL_IOFromFile(path, mode);
	if (s_cancelScan && SDL_strstr(path, "/ROMS/A.bin")) { s_scanStream = stream; }
	return stream;
}

// Disc parsing is included above the hook. Only the checksum loop reads this stream here.
static size_t TestImport_Read(SDL_IOStream *stream, void *data, size_t size)
{
	size_t count = SDL_ReadIO(stream, data, size);
	if (s_cancelScan && stream == s_scanStream && ++s_scanReads == 1)
	{
		NativeRomImport_Cancel();
	}
	return count;
}

#define NativeExternalFile_PublishNew TestImport_Publish
#define SDL_IOFromFile TestImport_Open
#define SDL_ReadIO TestImport_Read
#include <platform/native_rom_catalog.c>
#undef SDL_ReadIO
#undef SDL_IOFromFile
#undef NativeExternalFile_PublishNew

static struct NativeRomCatalog s_catalog;
static char s_assets[800], s_source[1024], s_target[1024], s_partner[1024];
static const char s_usBoot[] = "BOOT=cdrom:/SCUS_944.26;1";

static enum NativeRomImportResult TestImport_Wait(void)
{
	Uint64 start = SDL_GetTicks();
	enum NativeRomImportResult result;
	while ((result = NativeRomImport_Poll(&s_catalog)) == ROM_IMPORT_WORKING)
	{
		if (SDL_GetTicks() - start > 10000) { CtrTest_Bail("ROM import timed out"); }
		SDL_Delay(1);
	}
	return result;
}

static enum NativeRomImportResult TestImport_Start(const char *path, enum NativeRomImportScope scope)
{
	if (!NativeRomImport_Begin(s_assets, path, scope)) { CtrTest_Bail("cannot start ROM worker"); }
	return TestImport_Wait();
}

static enum NativeRomImportResult TestImport_Accept(const char *path)
{
	if (TestImport_Start(path, ROM_IMPORT_ANY) != ROM_IMPORT_CONFIRM_MISMATCH)
	{
		CtrTest_Bail("synthetic disc should need confirmation");
	}
	NativeRomImport_Confirm();
	return TestImport_Wait();
}

static bool TestImport_Contents(const char *path, const char *expected)
{
	size_t size;
	void *bytes = SDL_LoadFile(path, &size);
	bool same = bytes && size == strlen(expected) && !memcmp(bytes, expected, size);
	SDL_free(bytes);
	return same;
}

static void TestImport_Validation(const char *dir)
{
	CTR_TEST_SECTION("recognition and confirmation");
	SDL_PathInfo info;
	TestDisc_Create(dir, "My Disc.BIN", 18, 'X', "BOOT=cdrom:/SLUS_999.99;1");
	CTR_TEST_CHECK(TestImport_Start(s_source, ROM_IMPORT_ANY) == ROM_IMPORT_UNKNOWN, "unknown disc rejected");
	TestDisc_Create(dir, "My Disc.BIN", 18, 'E', "BOOT=cdrom:/SCES_021.05;1");
	CTR_TEST_CHECK(TestImport_Start(s_source, ROM_IMPORT_BASE_ONLY) == ROM_IMPORT_WRONG_REGION, "startup only accepts the base");
	TestDisc_Create(dir, "My Disc.BIN", 18, 'U', s_usBoot);
	CTR_TEST_CHECK(TestImport_Start(s_source, ROM_IMPORT_BASE_ONLY) == ROM_IMPORT_CONFIRM_MISMATCH,
	               "warn before copying a recognized modified image");
	CTR_TEST_CHECK(!NativeRomImport_Begin(s_assets, s_source, ROM_IMPORT_ANY), "a pending choice owns the worker");
	NativeRomImport_Cancel();
	CTR_TEST_CHECK(TestImport_Wait() == ROM_IMPORT_CANCELLED && !SDL_GetPathInfo(s_assets, &info),
	               "declined import creates no directory or files");
	CTR_TEST_CHECK(TestImport_Start(s_source, ROM_IMPORT_ANY) == ROM_IMPORT_CONFIRM_MISMATCH, "retry after cancellation");
	NativeRomImport_Shutdown();
	CTR_TEST_CHECK(NativeRomImport_Poll(&s_catalog) == ROM_IMPORT_IDLE, "shutdown releases a pending confirmation");

	TestImport_Start(s_source, ROM_IMPORT_ANY);
	TestDisc_Create(dir, "My Disc.BIN", 18, 'Y', s_usBoot);
	NativeRomImport_Confirm();
	CTR_TEST_CHECK(TestImport_Wait() == ROM_IMPORT_IO_ERROR && !SDL_GetPathInfo(s_target, &info),
	               "changing source bytes after confirmation aborts publication");
}

static void TestImport_Install(const char *dir)
{
	CTR_TEST_SECTION("BIN and CUE publication");
	char cue[1024], cache[1024];
	snprintf(cue, sizeof(cue), "%sMy Disc.CuE", dir);
	snprintf(cache, sizeof(cache), "%s/ROMS/%s", s_assets, ROM_CACHE_NAME);
	SDL_PathInfo info;
	if (!SDL_SaveFile(cue, "partner", 7) || !SDL_SaveFile(s_partner, "old", 3)) { CtrTest_Bail("cannot create CUE fixtures"); }
	CTR_TEST_CHECK(TestImport_Accept(s_source) == ROM_IMPORT_COLLISION && TestImport_Contents(s_partner, "old") &&
	               !SDL_GetPathInfo(s_target, &info), "CUE collision preserves existing file and prevents BIN installation");
	SDL_RemovePath(s_partner);
	s_blockBin = true;
	CTR_TEST_CHECK(TestImport_Accept(s_source) == ROM_IMPORT_IO_ERROR && TestImport_Contents(s_target, "other") &&
	               !SDL_GetPathInfo(s_partner, &info) && !SDL_GetPathInfo(cache, &info), "late BIN collision rolls back CUE and skips cache");
	s_blockBin = false;
	CTR_TEST_CHECK(TestImport_Accept(s_source) == ROM_IMPORT_COLLISION && TestImport_Contents(s_target, "other"),
	               "an existing different BIN is never overwritten");
	SDL_RemovePath(s_target);

	CTR_TEST_CHECK(TestImport_Accept(s_source) == ROM_IMPORT_ADDED && TestImport_Contents(s_partner, "partner") &&
	               TestImport_Contents(cue, "partner") && SDL_GetPathInfo(s_source, &info), "mixed-case CUE copied and originals retained");
	struct NativeRomFile *base = &s_catalog.files[NATIVE_DISC_IMAGE_BASE];
	CTR_TEST_CHECK(base->status == NATIVE_ROM_MISMATCH && !strcmp(NativeRom_Filename(base), "My Disc.BIN"),
	               "catalog receives installed path and mismatch status");
	s_binOpens = 0;
	CTR_TEST_CHECK(NativeRom_Scan(&s_catalog, s_assets) && !s_binOpens && base->status == NATIVE_ROM_MISMATCH,
	               "installed image is immediately cached");
	CTR_TEST_CHECK(TestImport_Accept(s_target) == ROM_IMPORT_ALREADY_PRESENT && TestImport_Contents(s_partner, "partner"),
	               "selecting an installed file is harmless");
	SDL_RemovePath(s_partner);
	CTR_TEST_CHECK(TestImport_Accept(s_source) == ROM_IMPORT_ADDED && TestImport_Contents(s_partner, "partner"),
	               "reimporting the matching BIN can supply a missing CUE");
	char another[1024];
	snprintf(another, sizeof(another), "%sother.bin", dir);
	TestDisc_Create(dir, "other.bin", 18, 'Y', s_usBoot);
	CTR_TEST_CHECK(TestImport_Accept(another) == ROM_IMPORT_ALREADY_PRESENT, "same image under another name is not copied");
	TestDisc_Create(dir, "other.bin", 19, 'E', "BOOT=cdrom:/SCES_021.05;1");
	CTR_TEST_CHECK(TestImport_Accept(another) == ROM_IMPORT_ADDED &&
	               s_catalog.files[NATIVE_DISC_IMAGE_EUROPE].status == NATIVE_ROM_MISMATCH, "PAL installs without a CUE");
	s_binOpens = 0;
	CTR_TEST_CHECK(NativeRom_Scan(&s_catalog, s_assets) && !s_binOpens, "both cache entries survive a second import");
	SDL_RemovePath(another);
	SDL_RemovePath(cue);
}

static void TestImport_Refresh(const char *dir)
{
	CTR_TEST_SECTION("cancellation and duplicate detection without cache records");
	char roms[1024], cache[1024], source[1024], target[1024];
	snprintf(roms, sizeof(roms), "%s/ROMS/", s_assets);
	snprintf(cache, sizeof(cache), "%s/ROMS/%s", s_assets, ROM_CACHE_NAME);
	snprintf(source, sizeof(source), "%srenamed.bin", dir);
	snprintf(target, sizeof(target), "%s/ROMS/renamed.bin", s_assets);
	TestDisc_Create(roms, "A.bin", 64, 'A', s_usBoot);
	TestDisc_Create(roms, "B.bin", 18, 'B', s_usBoot);
	if (!SDL_CopyFile(s_target, source)) { CtrTest_Bail("cannot create duplicate"); }

	size_t oldSize, newSize;
	void *before = SDL_LoadFile(cache, &oldSize);
	if (!before) { CtrTest_Bail("missing warm cache"); }
	s_binOpens = 0;
	s_cancelScan = true;
	enum NativeRomImportResult result = TestImport_Accept(source);
	s_cancelScan = false;
	s_scanStream = NULL;
	CTR_TEST_CHECK(result == ROM_IMPORT_CANCELLED && s_scanReads == 1 && s_binOpens == 2,
	               "cancel stops the first CRC after one block and skips the next BIN");
	CTR_TEST_CHECK(!strcmp(NativeRom_Filename(&s_catalog.files[NATIVE_DISC_IMAGE_BASE]), "My Disc.BIN"),
	               "cancel leaves the previous catalog active");
	void *after = SDL_LoadFile(cache, &newSize);
	CTR_TEST_CHECK(after && oldSize == newSize && !memcmp(before, after, oldSize), "cancel leaves the disk cache intact");
	SDL_free(before);
	SDL_free(after);

	if (!SDL_RemovePath(cache) || !SDL_CreateDirectory(cache)) { CtrTest_Bail("cannot disable cache"); }
	SDL_PathInfo info;
	CTR_TEST_CHECK(TestImport_Accept(source) == ROM_IMPORT_ALREADY_PRESENT && !SDL_GetPathInfo(target, &info) &&
	               !strcmp(NativeRom_Filename(&s_catalog.files[NATIVE_DISC_IMAGE_BASE]), "A.bin"),
	               "a non-winning installed copy still prevents a duplicate without a cache");
	SDL_RemovePath(source);
}

int main(void)
{
	char dir[768];
	CtrTestScratch_Open(dir, sizeof(dir), "test-rom-import", NULL);
	snprintf(s_assets, sizeof(s_assets), "%sassets", dir);
	snprintf(s_source, sizeof(s_source), "%sMy Disc.BIN", dir);
	snprintf(s_target, sizeof(s_target), "%s/ROMS/My Disc.BIN", s_assets);
	snprintf(s_partner, sizeof(s_partner), "%s/ROMS/My Disc.CuE", s_assets);
	NativeExternalFile_RemoveTree(s_assets);
	TestImport_Validation(dir);
	TestImport_Install(dir);
	TestImport_Refresh(dir);
	NativeRomImport_Shutdown();
	NativeExternalFile_RemoveTree(s_assets);
	CtrTestScratch_Remove("test-rom-import", "My Disc.BIN");
	return CtrTest_Summary();
}
