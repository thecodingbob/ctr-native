#include "shared/ctr_test_disc.h"
#include <platform/native_disc_image.c>
#include <platform/native_rom_catalog.c>
// Simulate external changes to an open file, including on hosts that lock it.
static bool s_hideOptional;
static bool s_replaceOptional;
static bool s_failMount;

static enum NativeRomImportResult TestStartup_Poll(struct NativeRomCatalog *catalog)
{
	enum NativeRomImportResult result = NativeRomImport_Poll(catalog);
	if (result == ROM_IMPORT_ADDED || result == ROM_IMPORT_ALREADY_PRESENT)
	{
		struct NativeRomFile *file = &catalog->files[NATIVE_DISC_IMAGE_EUROPE];
		if (s_hideOptional) { *file = (struct NativeRomFile){.id = NATIVE_DISC_IMAGE_EUROPE}; }
		else if (s_replaceOptional) { file->crc32 ^= 1; }
	}
	return result;
}

static int TestStartup_Mount(enum NativeDiscImageId id, const char *path)
{
	if (s_failMount && id == NATIVE_DISC_IMAGE_EUROPE && path) { return 0; }
	return NativeDiscImage_Mount(id, path);
}

#define NativeRomImport_Poll TestStartup_Poll
#define NativeDiscImage_Mount TestStartup_Mount
#include <platform/native_rom_startup.c>
#undef NativeDiscImage_Mount
#undef NativeRomImport_Poll
#include <platform/native_assets.c>

static const char *s_choices[3];
static int s_dialogs;
static char s_output[2048];
static char s_root[768];

enum NativeFolderDialogResult NativeFileDialog_SelectStartupRom(void)
{
	if (s_dialogs >= (int)SDL_arraysize(s_choices)) { CtrTest_Bail("unexpected dialog retry"); }
	return s_choices[s_dialogs++] ? NATIVE_FOLDER_DIALOG_SELECTED : NATIVE_FOLDER_DIALOG_CANCELLED;
}

const char *NativeFolderDialog_Path(void)
{
	return s_choices[s_dialogs - 1];
}

static bool TestStartup_Run(const char *keys)
{
	char path[1024];
	snprintf(path, sizeof(path), "%sinput.txt", s_root);
	FILE *input = fopen(path, "w+b");
	snprintf(path, sizeof(path), "%soutput.txt", s_root);
	FILE *output = fopen(path, "w+b");
	if (!input || !output) { CtrTest_Bail("cannot open console fixtures"); }
	fputs(keys, input);
	rewind(input);
	s_dialogs = 0;
	bool result = NativeRom_Startup(NativeAssets_GetAssetDir(), input, output);
	rewind(output);
	size_t bytes = fread(s_output, 1, sizeof(s_output) - 1, output);
	s_output[bytes] = 0;
	fclose(input);
	fclose(output);
	return result;
}

static void TestStartup_Paths(void)
{
	CTR_TEST_SECTION("asset base and mandatory disc");
	char exe[1024], path[1024];
	snprintf(exe, sizeof(exe), "%sproject/build/debug", s_root);
	if (!SDL_CreateDirectory(exe)) { CtrTest_Bail("cannot create executable directory"); }
	CTR_TEST_CHECK(NativeAssets_Init(exe) && strstr(NativeAssets_GetAssetDir(), "/debug/assets"), "fresh install uses executable directory");
	snprintf(path, sizeof(path), "%sproject/build/assets", s_root);
	SDL_CreateDirectory(path);
	CTR_TEST_CHECK(NativeAssets_Init(exe) && strstr(NativeAssets_GetAssetDir(), "/build/assets"), "parent assets detected before first import");
	snprintf(path, sizeof(path), "%sproject/assets/ROMS", s_root);
	SDL_CreateDirectory(path);
	CTR_TEST_CHECK(NativeAssets_Init(exe) && strstr(NativeAssets_GetAssetDir(), "/project/assets"), "grandparent ROMS beats empty build assets");
	snprintf(path, sizeof(path), "%sproject/assets/", s_root);
	TestDisc_Create(path, "ctr-u.bin", 18, 'U', "BOOT=cdrom:/SCUS_944.26;1");
	snprintf(path, sizeof(path), "%sproject/build/assets/ROMS", s_root);
	SDL_CreateDirectory(path);
	CTR_TEST_CHECK(NativeAssets_Init(exe) && strstr(NativeAssets_GetAssetDir(), "/project/assets"),
	               "an empty build library cannot hide a legacy installation");
	snprintf(path, sizeof(path), "%sproject/build/assets/ROMS/folder.bin", s_root);
	SDL_CreateDirectory(path);
	CTR_TEST_CHECK(NativeAssets_Init(exe) && strstr(NativeAssets_GetAssetDir(), "/project/assets"),
	               "a directory ending in .bin is not an installed disc");
	SDL_RemovePath(path);
	snprintf(path, sizeof(path), "%sproject/build/assets/ROMS/installed.BIN", s_root);
	if (!SDL_SaveFile(path, "installed", 9)) { CtrTest_Bail("cannot create installed library"); }
	CTR_TEST_CHECK(NativeAssets_Init(exe) && strstr(NativeAssets_GetAssetDir(), "/build/assets"),
	               "an installed library wins over a different parent's legacy files");
	SDL_RemovePath(path);
	CTR_TEST_CHECK(NativeAssets_Init(exe) && strstr(NativeAssets_GetAssetDir(), "/project/assets"),
	               "removing the separate library restores the legacy base");
	snprintf(path, sizeof(path), "%sproject/assets/BIGFILE.BIG", s_root);
	if (!SDL_SaveFile(path, "override", 8)) { CtrTest_Bail("cannot create override"); }
	snprintf(path, sizeof(path), "%sproject/assets/SOUNDS", s_root);
	SDL_CreateDirectory(path);
	snprintf(path, sizeof(path), "%sproject/assets/SOUNDS/KART.HWL", s_root);
	if (!SDL_SaveFile(path, "override", 8)) { CtrTest_Bail("cannot create override"); }
	CTR_TEST_CHECK(!NativeAssets_Validate(), "extracted resources cannot replace the base disc");
	CTR_TEST_CHECK(!TestStartup_Run("") && !s_dialogs && strstr(s_output, "missing"), "EOF exits without using the old path");
	CTR_TEST_CHECK(!TestStartup_Run("no\n") && !s_dialogs, "only an empty line opens the picker");
	CTR_TEST_CHECK(!TestStartup_Run("\n") && s_dialogs == 1, "dialog cancellation exits without another prompt");
}

static enum NativeRomImportResult TestStartup_Add(const char *source)
{
	if (!NativeRomImport_Begin(NativeAssets_GetAssetDir(), source, ROM_IMPORT_ANY)) { CtrTest_Bail("cannot start import"); }
	for (;;)
	{
		enum NativeRomImportResult result = NativeRomLibrary_Poll();
		if (result == ROM_IMPORT_CONFIRM_MISMATCH) { NativeRomImport_Confirm(); }
		else if (result != ROM_IMPORT_WORKING) { return result; }
		SDL_Delay(1);
	}
}

static void TestStartup_SyncOptional(const char *us)
{
	CTR_TEST_SECTION("optional disc refresh while a base change is pending");
	u32 generation = NativeDiscImage_Generation();
	s_hideOptional = true;
	CTR_TEST_CHECK(TestStartup_Add(us) == ROM_IMPORT_ALREADY_PRESENT && !NativeDiscImage_Path(NATIVE_DISC_IMAGE_EUROPE) &&
	               NativeDiscImage_Generation() == generation + 1, "removed optional disc is unmounted");
	CTR_TEST_CHECK(TestStartup_Add(us) == ROM_IMPORT_ALREADY_PRESENT && NativeDiscImage_Generation() == generation + 1,
	               "an empty slot stays untouched");
	s_hideOptional = false;
	CTR_TEST_CHECK(TestStartup_Add(us) == ROM_IMPORT_ALREADY_PRESENT && NativeDiscImage_Path(NATIVE_DISC_IMAGE_EUROPE) &&
	               NativeDiscImage_Generation() == generation + 2, "returning disc is mounted again");

	s_replaceOptional = true;
	s_failMount = true;
	CTR_TEST_CHECK(TestStartup_Add(us) == ROM_IMPORT_MOUNT_FAILED && NativeDiscImage_Path(NATIVE_DISC_IMAGE_EUROPE) &&
	               NativeDiscImage_Generation() == generation + 2, "failed same-path replacement preserves the active disc");
	s_failMount = false;
	CTR_TEST_CHECK(TestStartup_Add(us) == ROM_IMPORT_ALREADY_PRESENT && NativeDiscImage_Generation() == generation + 3,
	               "a failed replacement is retried even when the catalog has not changed");
	CTR_TEST_CHECK(TestStartup_Add(us) == ROM_IMPORT_ALREADY_PRESENT && NativeDiscImage_Generation() == generation + 3,
	               "successful retry records the mounted checksum");
	s_replaceOptional = false;
	CTR_TEST_CHECK(NativeRomLibrary_RestartRequired() && strstr(NativeDiscImage_Path(NATIVE_DISC_IMAGE_BASE), "renamed.BIN"),
	               "optional refreshes preserve the active base and the pending restart");
}

static void TestStartup_Console(void)
{
	CTR_TEST_SECTION("console and import");
	char us[1024], pal[1024], unknown[1024], path[1024];
	TestDisc_Create(s_root, "renamed.BIN", 18, 'U', "BOOT=cdrom:/SCUS_944.26;1");
	TestDisc_Create(s_root, "europe.bin", 19, 'E', "BOOT=cdrom:/SCES_021.05;1");
	TestDisc_Create(s_root, "other.bin", 18, 'X', "BOOT=cdrom:/SLUS_999.99;1");
	snprintf(us, sizeof(us), "%srenamed.BIN", s_root);
	snprintf(pal, sizeof(pal), "%seurope.bin", s_root);
	snprintf(unknown, sizeof(unknown), "%sother.bin", s_root);
	s_choices[0] = us;
	CTR_TEST_CHECK(!TestStartup_Run("\n") && strstr(s_output, "checksum mismatch") && !NativeDiscImage_Path(NATIVE_DISC_IMAGE_BASE),
	               "EOF at import confirmation does not mount a disc");
	s_choices[0] = pal;
	s_choices[1] = unknown;
	s_choices[2] = us;
	CTR_TEST_CHECK(TestStartup_Run("\n\n\n\n") && s_dialogs == 3 && strstr(s_output, "not a Crash") &&
	               strstr(s_output, "checksum mismatch"), "retry PAL and unknown images, confirm modified base only once");
	const char *base = NativeDiscImage_Path(NATIVE_DISC_IMAGE_BASE);
	CTR_TEST_CHECK(base && strstr(base, "/ROMS/renamed.BIN") && !NativeDiscImage_Path(NATIVE_DISC_IMAGE_EUROPE), "mount imported BIN by path");
	CTR_TEST_CHECK(NativeAssets_Validate(), "extracted overrides still satisfy resource checks after mounting");
	CTR_TEST_CHECK(TestStartup_Add(pal) == ROM_IMPORT_ADDED && NativeDiscImage_Path(NATIVE_DISC_IMAGE_EUROPE),
	               "confirmed PAL mounts immediately");
	u32 generation = NativeDiscImage_Generation();
	CTR_TEST_CHECK(TestStartup_Add(pal) == ROM_IMPORT_ALREADY_PRESENT && NativeDiscImage_Generation() == generation,
	               "duplicate leaves mounted discs alone");
	TestDisc_Create(s_root, "earlier.bin", 18, 'A', "BOOT=cdrom:/SCUS_944.26;1");
	snprintf(path, sizeof(path), "%searlier.bin", s_root);
	CTR_TEST_CHECK(TestStartup_Add(path) == ROM_IMPORT_RESTART_REQUIRED && NativeRomLibrary_RestartRequired() &&
	               NativeDiscImage_Generation() == generation && strstr(base, "renamed.BIN"), "new preferred base deferred");
	TestStartup_SyncOptional(us);
	CtrTestScratch_Remove("test-rom-startup", "earlier.bin");
	NativeAssets_BuildIndex();
	CTR_TEST_CHECK(!NativeAssets_FindIndexedPath(NATIVE_STR8_LIT("ROMS/renamed.BIN")), "ROM library excluded from override index");
	NativeRom_UnmountAll();
	CTR_TEST_CHECK(!NativeDiscImage_Path(NATIVE_DISC_IMAGE_BASE) && !TestStartup_Run("x\n") && !s_dialogs &&
	               strstr(s_output, "checksum mismatch"), "installed mismatch must be confirmed again on next launch");
	snprintf(path, sizeof(path), "%sproject/assets/ROMS/PAL copy.bin", s_root);
	if (!SDL_CopyFile(pal, path)) { CtrTest_Bail("cannot copy PAL fixture"); }
	CTR_TEST_CHECK(TestStartup_Run("\r\n") && !s_dialogs && NativeDiscImage_Path(NATIVE_DISC_IMAGE_EUROPE),
	               "one ENTER mounts the modified base and optional PAL without a dialog");
	CTR_TEST_CHECK(strstr(NativeDiscImage_Path(NATIVE_DISC_IMAGE_BASE), "earlier.bin") && !NativeRomLibrary_RestartRequired(),
	               "restart mounts preferred base");
	NativeRom_UnmountAll();
}

int main(void)
{
	CtrTestScratch_Open(s_root, sizeof(s_root), "test-rom-startup", NULL);
	char path[1024];
	snprintf(path, sizeof(path), "%sproject", s_root);
	NativeExternalFile_RemoveTree(path);
	TestStartup_Paths();
	TestStartup_Console();
	NativeAssets_ClearIndex();
	NativeExternalFile_RemoveTree(path);
	CtrTestScratch_Remove("test-rom-startup", "renamed.BIN");
	CtrTestScratch_Remove("test-rom-startup", "europe.bin");
	CtrTestScratch_Remove("test-rom-startup", "other.bin");
	CtrTestScratch_Remove("test-rom-startup", "input.txt");
	CtrTestScratch_Remove("test-rom-startup", "output.txt");
	return CtrTest_Summary();
}
