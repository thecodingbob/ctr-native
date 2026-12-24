// SDL can accept a fullscreen request before the compositor changes the window
// flags, or the flags may never change. Only a new preference warrants a request.
static bool s_requestedFullscreen;
static bool s_fullscreenPending;

static bool Platform_IsFullscreen(void)
{
	return (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN) != 0;
}

static void Platform_InitFullscreen(void)
{
	// Window creation already requested the configured mode.
	s_requestedFullscreen = g_config.fullscreen;
	s_fullscreenPending = Platform_IsFullscreen() != s_requestedFullscreen;
}

static bool Platform_RequestFullscreen(bool fullscreen)
{
	if (!SDL_SetWindowFullscreen(g_window, fullscreen))
	{
		Platform_LogWarn(NATIVE_LOG_PREFIX "Fullscreen change failed: %s\n", SDL_GetError());
		g_config.fullscreen = s_requestedFullscreen;
		return false;
	}

	g_config.fullscreen = fullscreen;
	s_requestedFullscreen = fullscreen;
	s_fullscreenPending = true;
	SDL_GetWindowSize(g_window, &g_windowWidth, &g_windowHeight);
	Platform_UpdateCursorVisibility();
	NativeRenderer_ResetDevice();
	s_refreshDirty = true;
	return true;
}

static void Platform_SyncFullscreen(void)
{
	if (s_fullscreenPending && Platform_IsFullscreen() == s_requestedFullscreen)
	{
		s_fullscreenPending = false;
	}
	if (g_config.fullscreen != s_requestedFullscreen)
	{
		Platform_RequestFullscreen(g_config.fullscreen);
	}
}

static void Platform_HandleFullscreenToggle(void)
{
	// A second key press can reverse a pending change. Once settled, toggle
	// the actual mode so an external window change doesn't consume a press.
	bool fullscreen = s_fullscreenPending ? s_requestedFullscreen : Platform_IsFullscreen();
	if (Platform_RequestFullscreen(!fullscreen))
	{
		NativeConfig_Save();
	}
}
