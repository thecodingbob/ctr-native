#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <shared/ctr_test_scratch.h>
#include <platform/migrations/native_migrator.h>
#include <platform/native_external_file.h>
#include <platform/migrations/migration.h>

static char root[512], assets[640];

static const char *Path(const char *relative)
{
	static char path[1024];
	snprintf(path, sizeof(path), "%s%s", root, relative);
	return path;
}

static void Write(const char *relative, const char *text)
{
	if (!SDL_SaveFile(Path(relative), text, strlen(text))) { CtrTest_Bail("cannot write migration fixture"); }
}

static bool Exists(const char *relative)
{
	SDL_PathInfo info;
	return SDL_GetPathInfo(Path(relative), &info);
}

static bool Contains(const char *relative, const char *text)
{
	char *contents = SDL_LoadFile(Path(relative), NULL);
	bool found = contents && strstr(contents, text);
	SDL_free(contents);
	return found;
}

static void Reset(void)
{
	if (!NativeExternalFile_RemoveTree(root) || !SDL_CreateDirectory(assets)) { CtrTest_Bail("cannot reset fixture"); }
}

static void TestDetection(void)
{
	const char *files[] = {"config.ini", "controls.ini", "camera.ini", "profile.ini"};
	for (unsigned int combination = 0; combination < (1u << SDL_arraysize(files)); combination++)
	{
		Reset();
		for (size_t i = 0; i < SDL_arraysize(files); i++)
		{
			if (combination & (1u << i)) { Write(files[i], "; original\n"); }
		}
		Write("assets/ctr-u.bin", "disc");
		CTR_TEST_CHECK(NativeMigrator_Run(root, assets), "all combinations of user INIs are supported");
		CTR_TEST_CHECK(Exists("assets/ctr-u.bin") == !combination, "only a fresh install skips the legacy move");
		CTR_TEST_CHECK(Exists("config.ini.bak") == !!(combination & 1), "only existing configs are backed up");
		CTR_TEST_CHECK(Exists("config.ini") == !!combination, "first startup alone does not write settings");
		CTR_TEST_CHECK(NativeMigrator_EnsureVersion() && Contains("config.ini", "version = 4.0.0"), "secondary save stamps fresh install");
		CTR_TEST_CHECK(NativeMigrator_Run(root, assets) && !Exists("config.ini.bak-2"), "repeat startup skips migration");
	}
}

static void TestVersionFastPath(void)
{
	Reset();
	// A line beyond the metadata reader's limit exposes any unnecessary reads.
	char tail[4096];
	memset(tail, 'x', sizeof(tail) - 1);
	tail[sizeof(tail) - 1] = '\0';
	char ini[sizeof(tail) + 128];
	snprintf(ini, sizeof(ini), "[Meta]\nversion = 4.0.0\n[Extra]\ntext = %s\n", tail);
	Write("config.ini", ini);
	Write("assets/ctr-u.bin", "leave in place");
	CTR_TEST_CHECK(NativeMigrator_Run(root, assets) && !Exists("config.ini.bak") && Exists("assets/ctr-u.bin"),
	               "a current version ends metadata reads immediately");
	CTR_TEST_CHECK(NativeMigrator_Run(root, assets) && !NativeMigrator_IsFuture(), "repeat startup remains current");
	snprintf(ini, sizeof(ini), "[Meta]\nversion = 4.10\n[Extra]\ntext = %s\n", tail);
	Write("config.ini", ini);
	CTR_TEST_CHECK(NativeMigrator_Run(root, assets) && NativeMigrator_IsFuture(),
	               "a newer release also skips the body without losing future-save protection");
}

static void TestOptions(void)
{
	const struct { const char *legacy, *expected; } pgxp[] = {
		{"Off", "Classic"}, {"Geometry", "Native"}, {"Perspective", "Native"},
		{"0", "Classic"}, {"1", "Native"}, {"2", "Native"},
	};
	for (size_t i = 0; i < SDL_arraysize(pgxp); i++)
	{
		Reset();
		char ini[512];
		snprintf(ini, sizeof(ini), "; comment\n[Graphics]\npgxp = %s\nfullscreen = true\n[General]\nrace_kart_count = 3\n"
		         "race_kart_count = 7\nextended_multiplayer = true\n[Unknown]\ncustom = keep", pgxp[i].legacy);
		Write("config.ini", ini);
		CTR_TEST_CHECK(NativeMigrator_Run(root, assets) && Contains("config.ini.bak", ini), "original backed up intact");
		char renderer[64];
		snprintf(renderer, sizeof(renderer), "renderer = %s", pgxp[i].expected);
		CTR_TEST_CHECK(Contains("config.ini", renderer) && !Contains("config.ini", "pgxp"),
		               "disabled PGXP selects Classic and enabled PGXP selects Native");
		CTR_TEST_CHECK(Contains("config.ini", "[Video]\nfullscreen = true") && Contains("config.ini", "[Race]\nkart_count = 7") &&
		               Contains("config.ini", "[Multiplayer]\nextended = true"), "section changes retain last value");
		CTR_TEST_CHECK(Contains("config.ini", "; comment") && Contains("config.ini", "custom = keep") &&
		               !Contains("config.ini", "autosave") && !Contains("config.ini", "frame_rate"), "partial config stays partial");
	}
	Reset();
	Write("config.ini", "[Race]\nkart_count = 8\n[General]\nrace_kart_count = 9\n[Graphics]\npgxp = Geometry\nrenderer = Classic\n");
	CTR_TEST_CHECK(NativeMigrator_Run(root, assets) && Contains("config.ini", "kart_count = 8") &&
	               Contains("config.ini", "renderer = Classic") && !Contains("config.ini", "race_kart_count"), "modern keys win in either order");
	const char *invalid[] = {"version = 4.", "version = 3.12.0\nversion = 3.12", "version = ", "version = 4.0x"};
	for (size_t i = 0; i < SDL_arraysize(invalid); i++)
	{
		Reset();
		char ini[128];
		snprintf(ini, sizeof(ini), "[Meta]\n%s\n", invalid[i]);
		Write("config.ini", ini);
		CTR_TEST_CHECK(!NativeMigrator_Run(root, assets) && !Exists("config.ini.bak") && Contains("config.ini", ini),
		               "invalid metadata stops before changes");
	}
}

static void TestReusableRules(void)
{
	static const struct Rename renames[] = {{"One", "first", "Two", "second"}};
	static const struct ValueMapping values[] = {{"old", "new"}, {"other", "alternative"}};
	static const struct Remap remaps[] = {
		{{"One", "mode", "One", "mode"}, values, SDL_arraysize(values)},
		{{"One", "choice", "Two", "selection"}, values, SDL_arraysize(values)},
	};
	const struct Migration step = {
		.release = "4.3.0",
		.renames = renames, .renameCount = SDL_arraysize(renames),
		.remaps = remaps, .remapCount = SDL_arraysize(remaps),
	};
	Reset();
	Write("config.ini", "[One]\nfirst = unchanged\nmode = old\nchoice = other\n");
	const struct Migration *steps[] = {&Migration400, &step};
	Write("assets/ROMS", "block the first step");
	Write("assets/ctr-u.bin", "disc");
	CTR_TEST_CHECK(!Migration_RunSteps(root, assets, "4.3", steps, SDL_arraysize(steps)) &&
	               !Contains("config.ini", "version"), "a failed step prevents later transformations");
	SDL_RemovePath(Path("assets/ROMS"));
	CTR_TEST_CHECK(Migration_RunSteps(root, assets, "4.3", steps, SDL_arraysize(steps)) &&
	               Exists("assets/ROMS/ctr-u.bin") &&
	               Contains("config.ini", "second = unchanged") && Contains("config.ini", "mode = new") &&
	               Contains("config.ini", "selection = alternative") && Contains("config.ini", "version = 4.3.0"),
	               "a later release can remap in place or change a key and its value together");
	Write("config.ini", "[Meta]\nversion = 4.0\n[One]\nmode = other\n");
	CTR_TEST_CHECK(Migration_RunSteps(root, assets, "4.2", steps, SDL_arraysize(steps)) &&
	               Contains("config.ini", "version = 4.0\n") && Contains("config.ini", "mode = other"),
	               "a release with no applicable steps leaves metadata and options alone");
	CTR_TEST_CHECK(Migration_RunSteps(root, assets, "4.10", steps, SDL_arraysize(steps)) &&
	               Contains("config.ini", "mode = alternative"), "release components compare numerically");
}

static void TestAssetErrors(void)
{
	Reset();
	Write("config.ini", "[Meta]\nversion = 3.12.0\n");
	if (!SDL_RemovePath(assets)) { CtrTest_Bail("cannot replace assets directory"); }
	Write("assets", "not a directory");
	CTR_TEST_CHECK(!NativeMigrator_Run(root, assets) && Contains("config.ini", "3.12.0"),
	               "an unusable assets path does not advance the version");
	SDL_RemovePath(assets);
	CTR_TEST_CHECK(NativeMigrator_Run(root, assets) && Contains("config.ini", "4.0.0"),
	               "a genuinely missing assets directory needs no moves");
}

#if !defined(_WIN32)
static void TestPosixDiscs(void)
{
	Reset();
	Write("config.ini", "[Meta]\nversion = 3.12.0\n");
	Write("disc.bin", "original");
	Write("assets/ctr-u.cue", "cue");
	Write("assets/ctr-e.bin", "eu");
	Write("disc.cue", "partner");
	if (symlink("../disc.bin", Path("assets/ctr-u.bin")) || symlink("../disc.cue", Path("assets/ctr-e.cue")))
	{
		CtrTest_Bail("cannot create relative disc links");
	}
	CTR_TEST_CHECK(NativeMigrator_Run(root, assets) && Contains("assets/ctr-u.bin", "original") &&
	               Exists("assets/ctr-u.cue") && Exists("assets/ctr-e.bin") && Contains("assets/ctr-e.cue", "partner") &&
	               !Exists("assets/ROMS"), "a relative link in either half leaves both files in place");
	unlink(Path("assets/ctr-u.bin"));
	unlink(Path("assets/ctr-e.cue"));

	Reset();
	Write("config.ini", "[Meta]\nversion = 3.12.0\n");
	Write("assets/ctr-u.bin", "us");
	Write("assets/CTR-U.BIN", "other");
	Write("assets/ctr-u.cue", "correct");
	Write("assets/CTR-U.CUE", "different");
	Write("assets/Ctr-E.bin", "one");
	Write("assets/CTR-E.BIN", "two");
	CTR_TEST_CHECK(NativeMigrator_Run(root, assets) && Contains("assets/ROMS/ctr-u.bin", "us") &&
	               Contains("assets/ROMS/ctr-u.cue", "correct") && Contains("assets/CTR-U.BIN", "other") &&
	               Contains("assets/CTR-U.CUE", "different"), "exact legacy names win over case variants");
	CTR_TEST_CHECK(Exists("assets/Ctr-E.bin") && Exists("assets/CTR-E.BIN"),
	               "ambiguous variants without an exact match stay in place");

	Reset();
	Write("config.ini", "[Meta]\nversion = 3.12.0\n");
	Write("assets/ctr-u.bin", "us");
	if (geteuid() != 0)
	{
		if (chmod(assets, 0) != 0) { CtrTest_Bail("cannot restrict test directory"); }
		bool migrated = NativeMigrator_Run(root, assets);
		if (chmod(assets, 0700) != 0) { CtrTest_Bail("cannot restore test directory"); }
		CTR_TEST_CHECK(!migrated && Contains("config.ini", "3.12.0") && Exists("assets/ctr-u.bin"),
		               "an unreadable assets directory keeps migration pending");
	}
	if (symlink("loop", Path("loop"))) { CtrTest_Bail("cannot create looping path"); }
	CTR_TEST_CHECK(!NativeMigrator_Run(root, Path("loop/assets")) && Contains("config.ini", "3.12.0"),
	               "a failed directory lookup is distinct from a missing directory");
	unlink(Path("loop"));
	CTR_TEST_CHECK(NativeMigrator_Run(root, assets) && Contains("assets/ROMS/ctr-u.bin", "us"),
	               "restoring access retries the pending move");
}
#endif

static void TestDiscs(void)
{
	Reset();
	Write("config.ini", "[Meta]\nversion = 3.12.0\n");
	Write("assets/ctr-u.bin", "us");
	Write("assets/ctr-u.CUE", "cue");
	Write("assets/ctr-e.bin", "eu");
	Write("assets/ROMS", "blocked");
	CTR_TEST_CHECK(!NativeMigrator_Run(root, assets) && Contains("config.ini", "3.12.0") && Exists("assets/ctr-u.bin"),
	               "a blocked destination preserves source and version");
	SDL_RemovePath(Path("assets/ROMS"));
	CTR_TEST_CHECK(NativeMigrator_Run(root, assets) && Contains("assets/ROMS/ctr-u.bin", "us") &&
	               Contains("assets/ROMS/ctr-u.CUE", "cue") && Contains("assets/ROMS/ctr-e.bin", "eu") &&
	               !Exists("assets/ctr-u.bin") && !Exists("assets/ctr-u.CUE") && !Exists("assets/ctr-e.bin"), "move both images and optional cue");
	Write("config.ini", "[Meta]\n");
	Write("assets/ctr-u.bin", "other");
	Write("assets/ctr-u.CUE", "other cue");
	CTR_TEST_CHECK(NativeMigrator_Run(root, assets) && Contains("assets/ctr-u.bin", "other") &&
	               Contains("assets/ROMS/ctr-u.bin", "us") && Exists("assets/ctr-u.CUE"), "collision leaves both pairs untouched");
	Reset();
	SDL_CreateDirectory(Path("assets/ROMS"));
	Write("assets/ROMS/ctr-u.cue", "moved");
	Write("assets/ctr-u.bin", "remaining");
	Write("profile.ini", "");
	CTR_TEST_CHECK(NativeMigrator_Run(root, assets) && Contains("assets/ROMS/ctr-u.bin", "remaining") &&
	               Contains("assets/ROMS/ctr-u.cue", "moved"), "resume between cue and bin moves");
}

int main(void)
{
	CtrTestScratch_Open(root, sizeof(root), "migration-tests", NULL);
	snprintf(assets, sizeof(assets), "%sassets", root);
	TestDetection();
	TestVersionFastPath();
	TestOptions();
	TestReusableRules();
	TestAssetErrors();
#if !defined(_WIN32)
	TestPosixDiscs();
#endif
	TestDiscs();
	NativeExternalFile_RemoveTree(root);
	return CtrTest_Summary();
}
