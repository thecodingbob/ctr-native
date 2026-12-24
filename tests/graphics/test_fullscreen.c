#include <shared/ctr_test.h>
#include <stdbool.h>

static struct
{
	bool fullscreen;
} g_config;
static bool reported, requested, refuse, s_refreshDirty;
static int requests, resets, saves, warnings;

#define SDL_WINDOW_FULLSCREEN 1
#define SDL_GetWindowFlags(window) reported
#define SDL_SetWindowFullscreen(window, mode) Request(mode)
#define SDL_GetWindowSize(window, width, height) ((void)0)
#define Platform_UpdateCursorVisibility() ((void)0)
#define NativeRenderer_ResetDevice() (++resets)
#define NativeConfig_Save() (++saves)
#define Platform_LogWarn(...) (++warnings)

static bool Request(bool fullscreen)
{
	requests++;
	requested = fullscreen;
	return !refuse;
}

#include <platform/graphics/native_fullscreen.c>

static void Start(bool preference, bool actual)
{
	g_config.fullscreen = preference;
	reported = actual;
	requests = resets = saves = warnings = 0;
	refuse = s_refreshDirty = false;
	Platform_InitFullscreen();
}

static void RunFrames(void)
{
	for (int i = 0; i < 2000; i++)
	{
		Platform_SyncFullscreen();
	}
}

static void TestUnchangedFlags(bool fullscreen)
{
	Start(fullscreen, !fullscreen);
	RunFrames();
	CTR_TEST_CHECK(requests == 0 && resets == 0, "window creation already requested the mode");

	Start(!fullscreen, !fullscreen);
	g_config.fullscreen = fullscreen;
	RunFrames();
	CTR_TEST_CHECK(requests == 1 && requested == fullscreen, "request the menu change once despite stale flags");
	CTR_TEST_CHECK(resets == 1 && s_refreshDirty, "refresh presentation once for the accepted request");

	Platform_HandleFullscreenToggle();
	RunFrames();
	CTR_TEST_CHECK(requests == 2 && requested != fullscreen && saves == 1, "hotkey reverses a pending menu change");
}

int main(void)
{
	CTR_TEST_SECTION("persistent mismatch in either direction");
	TestUnchangedFlags(true);
	TestUnchangedFlags(false);

	CTR_TEST_SECTION("window manager changes");
	Start(false, false);
	Platform_HandleFullscreenToggle();
	reported = true;
	Platform_SyncFullscreen();
	reported = false;
	RunFrames();
	CTR_TEST_CHECK(requests == 1, "external exit does not trigger a retry");
	Platform_HandleFullscreenToggle();
	CTR_TEST_CHECK(requests == 2 && requested, "one hotkey press re-enters fullscreen after an external exit");

	CTR_TEST_SECTION("immediate request failure");
	Start(false, false);
	refuse = true;
	g_config.fullscreen = true;
	RunFrames();
	CTR_TEST_CHECK(requests == 1 && warnings == 1 && !g_config.fullscreen, "failed menu change restores the setting");
	Platform_HandleFullscreenToggle();
	CTR_TEST_CHECK(!saves && !resets && !s_refreshDirty, "failed hotkey leaves settings and renderer alone");
	refuse = false;
	Platform_HandleFullscreenToggle();
	CTR_TEST_CHECK(g_config.fullscreen && saves == 1, "the next key press can retry");
	return CtrTest_Summary();
}
