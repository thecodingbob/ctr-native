#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <platform/config/native_config.h>
#include <race_field_limits.h>
#include "native_config_internal.h"
#include <platform/native_assets.h>
#include <platform/native_path.h>
#include <platform/native_ini.h>
#include <platform/migrations/native_migrator.h>
#include <platform/text/native_language_disc.h>
#include <platform/text/native_text_runtime.h>
#include <text/namespace_Lng.h>

static const ConfigEnumValue kCrateRespawnValues[] = {
    {"0s", 0, 0}, {"0.5s", 1, 0}, {"1s", 2, 0},
    {"1.5s", 3, 0}, {"2s", 4, 0}, {"2.5s", 5, 0},
    {"3s", 6, 0}, {"3.5s", 7, 0}, {"4s", 8, 0},
    {"4.5s", 9, 0}, {"5s", 10, 0}, {"5.5s", 11, 0},
    {"6s", 12, 0}, {"6.5s", 13, 0}, {"7s", 14, 0},
    {"7.5s", 15, 0}, {"8s", 16, 0}, {"8.5s", 17, 0},
    {"9s", 18, 0}, {"9.5s", 19, 0}, {"10s", 20, 0},
    {"Never", CRATE_RESPAWN_NEVER, LNG_EXPANDED_CONFIG_NEVER},
};

static const ConfigEnumValue kMaskModeValues[] = {
    {"Normal", MASK_MODE_NORMAL, LNG_EXPANDED_CONFIG_NORMAL},
    {"Random", MASK_MODE_RANDOM, LNG_EXPANDED_RANDOM},
    {"Inverted", MASK_MODE_INVERTED, LNG_EXPANDED_CONFIG_INVERTED},
    {"All Uka", MASK_MODE_ALL_UKA, LNG_EXPANDED_CONFIG_ALL_UKA},
    {"All Aku", MASK_MODE_ALL_AKU, LNG_EXPANDED_CONFIG_ALL_AKU},
};

static const ConfigEnumValue kLanguageValues[] = {
    {"English", NATIVE_LANGUAGE_ENGLISH, 0}, {"French", NATIVE_LANGUAGE_FRENCH, 0}, {"German", NATIVE_LANGUAGE_GERMAN, 0},
    {"Italian", NATIVE_LANGUAGE_ITALIAN, 0}, {"Spanish", NATIVE_LANGUAGE_SPANISH, 0}, {"Dutch", NATIVE_LANGUAGE_DUTCH, 0},
};
static const ConfigEnumValue kRetailTextPriorityValues[] = {
    {"EXPANDED", RETAIL_TEXT_PRIORITY_EXPANDED, 0},
    {"ISO EU", RETAIL_TEXT_PRIORITY_ISO_EU, 0},
};
#define NUM_MASK_MODES (sizeof(kMaskModeValues) / sizeof(kMaskModeValues[0]))

static const ConfigEnumValue kBotSelectionModeValues[] = {
    {"Vanilla", BOT_SELECTION_PREDETERMINED, LNG_EXPANDED_CONFIG_VANILLA},
    {"R. unlocked", BOT_SELECTION_RANDOM_UNLOCKED, LNG_EXPANDED_CONFIG_RANDOM_UNLOCKED},
    {"R. all", BOT_SELECTION_RANDOM_ALL, LNG_EXPANDED_CONFIG_RANDOM_ALL},
};
static const ConfigEnumValue kRankListValues[] = {
    {"Vanilla", RANK_LIST_VANILLA, LNG_EXPANDED_CONFIG_VANILLA},
    {"Saphi-like", RANK_LIST_SAPHI, LNG_EXPANDED_CONFIG_SAPHI},
    {"Expanded", RANK_LIST_EXPANDED, LNG_EXPANDED_PROFILE_EXPANDED},
};

static const ConfigEnumValue kLoadingScreenValues[] = {
    {"Vanilla", LOADING_SCREEN_VANILLA, LNG_EXPANDED_CONFIG_VANILLA},
    {"No text", LOADING_SCREEN_NO_TEXT, LNG_EXPANDED_CONFIG_NO_TEXT},
    {"Fade", LOADING_SCREEN_FADE, LNG_EXPANDED_CONFIG_FADE},
};
#define NUM_BOT_SELECTION_MODES (sizeof(kBotSelectionModeValues) / sizeof(kBotSelectionModeValues[0]))

static const ConfigEnumValue kMenuAnimationSpeedValues[] = {
    {"Vanilla", MENU_ANIMATION_SPEED_VANILLA, LNG_EXPANDED_CONFIG_VANILLA},
    {"Fast", MENU_ANIMATION_SPEED_FAST, LNG_EXPANDED_CONFIG_FAST},
    {"Extra Fast", MENU_ANIMATION_SPEED_EXTRA_FAST, LNG_EXPANDED_CONFIG_EXTRA_FAST},
    {"Instant", MENU_ANIMATION_SPEED_INSTANT, LNG_EXPANDED_CONFIG_INSTANT},
};
#define NUM_MENU_ANIMATION_SPEEDS (sizeof(kMenuAnimationSpeedValues) / sizeof(kMenuAnimationSpeedValues[0]))

static const ConfigEnumValue kBossCutsceneValues[] = {
    {"Unskippable", BOSS_CUTSCENES_UNSKIPPABLE, LNG_EXPANDED_CONFIG_UNSKIPPABLE},
    {"Skippable", BOSS_CUTSCENES_SKIPPABLE, LNG_EXPANDED_CONFIG_SKIPPABLE},
    {"Skip", BOSS_CUTSCENES_SKIP, LNG_EXPANDED_CONFIG_SKIP},
};
#define NUM_BOSS_CUTSCENE_MODES (sizeof(kBossCutsceneValues) / sizeof(kBossCutsceneValues[0]))

static const ConfigEnumValue kFrameRateValues[] = {
    {"30", NATIVE_PRESENT_ORIGINAL, LNG_EXPANDED_CONFIG_FPS_30},
    {"60", NATIVE_PRESENT_60, LNG_EXPANDED_CONFIG_FPS_60},
    {"Auto", NATIVE_PRESENT_AUTO, LNG_EXPANDED_CONFIG_FPS_AUTO},
    {"Unlocked", NATIVE_PRESENT_UNLOCKED, LNG_EXPANDED_CONFIG_FPS_UNLOCKED},
};

static const ConfigEnumValue kAspectRatioValues[] = {
    {"4:3", 0, 0},
    {"16:9", 1, 0},
    {"16:10", 2, 0},
    {"21:9", 3, 0},
};
#define NUM_ASPECT_RATIOS (sizeof(kAspectRatioValues) / sizeof(kAspectRatioValues[0]))

static const ConfigEnumValue kRenderScaleValues[] = {
    {"Original", 1, LNG_EXPANDED_CONFIG_ORIGINAL},
    {"2X", 2, 0},
    {"3X", 3, 0},
    {"4X", 4, 0},
    {"Native", 0, LNG_EXPANDED_CONFIG_NATIVE},
};
#define NUM_RENDER_SCALES (sizeof(kRenderScaleValues) / sizeof(kRenderScaleValues[0]))

static const ConfigEnumValue kRendererValues[] = {
    {"Classic", RENDERER_CLASSIC, LNG_EXPANDED_CONFIG_CLASSIC},
    {"PGXP", RENDERER_PGXP, LNG_EXPANDED_CONFIG_PGXP},
    {"Native", RENDERER_NATIVE, LNG_EXPANDED_CONFIG_RENDERER_NATIVE},
};

NativeConfig g_config = {
#include "native_config_defaults.inc"
};

static const NativeConfig s_defaults = {
#include "native_config_defaults.inc"
};

#define CONFIG_SECTION(id, name, parent, label, type) const char CONFIG_SECTION_##id[] = name;
#include <platform/config/native_config_sections.inc>
#undef CONFIG_SECTION

const ConfigEntry g_configEntries[] = {
    {
        .section = CONFIG_SECTION_VIDEO,
        .key = "fullscreen",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_FULLSCREEN,
        .type = CFG_BOOL,
        .valuePtr = &g_config.fullscreen
    },
    {
        .section = CONFIG_SECTION_VIDEO,
        .key = "aspect_ratio",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_ASPECT_RATIO,
        .type = CFG_ENUM,
        .valuePtr = &g_config.aspectRatio,
        .enumValues = kAspectRatioValues,
        .numEnumValues = NUM_ASPECT_RATIOS
    },
    {
        .section = CONFIG_SECTION_VIDEO,
        .key = "frame_rate",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_FRAME_RATE,
        .type = CFG_ENUM,
        .valuePtr = &g_config.frameRate,
        .enumValues = kFrameRateValues,
        .numEnumValues = sizeof(kFrameRateValues) / sizeof(kFrameRateValues[0])
    },
    {
        .section = CONFIG_SECTION_VIDEO,
        .key = "vsync",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_VSYNC,
        .type = CFG_BOOL,
        .valuePtr = &g_config.vsync
    },
    {
        .section = CONFIG_SECTION_VIDEO,
        .key = "render_scale",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_RENDER_SCALE,
        .type = CFG_ENUM,
        .valuePtr = &g_config.renderScale,
        .enumValues = kRenderScaleValues,
        .numEnumValues = NUM_RENDER_SCALES
    },
    {
        .section = CONFIG_SECTION_VIDEO,
        .key = "smooth_scaling",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_SMOOTH_SCALING,
        .type = CFG_BOOL,
        .valuePtr = &g_config.smoothScaling
    },
    {
        .section = CONFIG_SECTION_GRAPHICS,
        .key = "renderer",
        .validateEnum = true,
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_RENDERER,
        .type = CFG_ENUM,
        .valuePtr = &g_config.requestedRenderer,
        .enumValues = kRendererValues,
        .numEnumValues = sizeof(kRendererValues) / sizeof(kRendererValues[0])
    },
    {
        .section = CONFIG_SECTION_GRAPHICS,
        .key = "increase_draw_distance",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_DRAW_DISTANCE,
        .type = CFG_BOOL,
        .valuePtr = &g_config.increaseDrawDistance
    },
    {
        .section = CONFIG_SECTION_GRAPHICS,
        .key = "disable_split_screen_lod",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_MULTIPLAYER_QUALITY,
        .type = CFG_BOOL,
        .valuePtr = &g_config.disableSplitScreenLod
    },
    {
        .section = CONFIG_SECTION_GRAPHICS,
        .key = "dithering",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_DITHERING,
        .type = CFG_BOOL,
        .valuePtr = &g_config.dithering
    },
    {
        .section = CONFIG_SECTION_GRAPHICS,
        .key = "texture_filtering",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_TEXTURE_FILTERING,
        .type = CFG_BOOL,
        .valuePtr = &g_config.textureFiltering
    },
    {
        .section = CONFIG_SECTION_GRAPHICS,
        .key = "anisotropic_filtering",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_ANISOTROPIC_FILTERING,
        .type = CFG_BOOL,
        .valuePtr = &g_config.anisotropicFiltering
    },
    {
        .section = CONFIG_SECTION_GRAPHICS,
        .key = "fxaa",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_FXAA,
        .type = CFG_BOOL,
        .valuePtr = &g_config.fxaa
    },
    {
        .section = CONFIG_SECTION_AUDIO,
        .key = "audio",
        .lngKey = LNG_EXPANDED_CONFIG_AUDIO,
        .type = CFG_ACTION,
        .availableDuringPause = true,
    },
    // The dedicated Audio screen edits these values directly. Keep them here for INI persistence.
    {
        .section = CONFIG_SECTION_AUDIO, .key = "fx_volume", .lngKey = LNG_EXPANDED_CONFIG_AUDIO,
        .type = CFG_INT, .valuePtr = &g_config.audioFxVolume,
        .min = 0, .max = CONFIG_AUDIO_VOLUME_MAX, .step = 1, .availableDuringPause = true,
    },
    {
        .section = CONFIG_SECTION_AUDIO, .key = "music_volume", .lngKey = LNG_EXPANDED_CONFIG_AUDIO,
        .type = CFG_INT, .valuePtr = &g_config.audioMusicVolume,
        .min = 0, .max = CONFIG_AUDIO_VOLUME_MAX, .step = 1, .availableDuringPause = true,
    },
    {
        .section = CONFIG_SECTION_AUDIO, .key = "voice_volume", .lngKey = LNG_EXPANDED_CONFIG_AUDIO,
        .type = CFG_INT, .valuePtr = &g_config.audioVoiceVolume,
        .min = 0, .max = CONFIG_AUDIO_VOLUME_MAX, .step = 1, .availableDuringPause = true,
    },
    {
        .section = CONFIG_SECTION_AUDIO, .key = "stereo", .lngKey = LNG_EXPANDED_CONFIG_AUDIO,
        .type = CFG_BOOL, .valuePtr = &g_config.audioStereo, .availableDuringPause = true,
    },
    {
        // No value backing: this row only exists so the options menu offers a
        // "Controls" section. MM_MenuProc_Config hands that section to
        // MM_MenuProc_Controls, which owns the screen, and the loader and saver
        // both skip CFG_ACTION entries.
        .section = CONFIG_SECTION_CONTROLS,
        .key = "controls",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_CONTROLS,
        .type = CFG_ACTION,
    },
    {
        .section = CONFIG_SECTION_LANGUAGE, .key = "audio", .lngKey = LNG_EXPANDED_CONFIG_AUDIO,
        .type = CFG_ENUM, .valuePtr = &g_config.voiceLanguage,
        .enumValues = kLanguageValues, .numEnumValues = sizeof(kLanguageValues) / sizeof(kLanguageValues[0]),
        .availableDuringPause = true,
    },
    {
        .section = CONFIG_SECTION_LANGUAGE, .key = "text", .lngKey = LNG_EXPANDED_CONFIG_TEXT,
        .type = CFG_ENUM, .valuePtr = &g_config.textLanguage,
        .enumValues = kLanguageValues, .numEnumValues = sizeof(kLanguageValues) / sizeof(kLanguageValues[0]),
        .availableDuringPause = true,
    },
    {
        .section = CONFIG_SECTION_LANGUAGE, .key = "retail_priority", .lngKey = LNG_EXPANDED_CONFIG_RETAIL_PRIORITY,
        .type = CFG_ENUM, .valuePtr = &g_config.retailTextPriority,
        .enumValues = kRetailTextPriorityValues, .numEnumValues = sizeof(kRetailTextPriorityValues) / sizeof(kRetailTextPriorityValues[0]),
        .availableDuringPause = true,
    },
    {
        .section = CONFIG_SECTION_LANGUAGE, .key = "export_active_language",
        .lngKey = LNG_EXPANDED_EXPORT_ACTIVE_LANGUAGE, .type = CFG_ACTION, .availableDuringPause = true,
    },
    {
        .section = CONFIG_SECTION_GENERAL,
        .key = "skip_intro",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_SKIP_INTROS,
        .type = CFG_BOOL,
        .valuePtr = &g_config.skipIntro
    },
    {
        .section = CONFIG_SECTION_GENERAL,
        .key = "skip_podium_ceremonies",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_SKIP_PODIUM,
        .type = CFG_BOOL,
        .valuePtr = &g_config.skipPodiumCeremonies
    },
    {
        .section = CONFIG_SECTION_GENERAL,
        .key = "expanded_modes",
        .lngKey = LNG_EXPANDED_CONFIG_EXPANDED_MODES,
        .type = CFG_BOOL,
        .valuePtr = &g_config.expandedModes
    },
    {
        .section = CONFIG_SECTION_GENERAL,
        .key = "engine_selection",
        .lngKey = LNG_EXPANDED_CONFIG_ENGINE_SELECTION,
        .type = CFG_BOOL,
        .valuePtr = &g_config.engineSelection
    },
    {
        .section = CONFIG_SECTION_GENERAL,
        .key = "extra_difficulty_levels",
        .lngKey = LNG_EXPANDED_CONFIG_EXTRA_DIFFICULTY,
        .type = CFG_BOOL,
        .valuePtr = &g_config.extraDifficultyLevels
    },
    {
        .section = CONFIG_SECTION_GENERAL,
        .key = "autosave",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_AUTOSAVE,
        .type = CFG_BOOL,
        .valuePtr = &g_config.autosave
    },
    {
        .section = CONFIG_SECTION_INTERFACE,
        .key = "remember_camera",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_REMEMBER_CAMERA,
        .type = CFG_BOOL,
        .valuePtr = &g_config.rememberCamera
    },
    {
        .section = CONFIG_SECTION_INTERFACE,
        .key = "loading_screen",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_LOADING_SCREEN,
        .type = CFG_ENUM,
        .valuePtr = &g_config.loadingScreen,
        .enumValues = kLoadingScreenValues,
        .numEnumValues = sizeof(kLoadingScreenValues) / sizeof(kLoadingScreenValues[0]),
    },
    {
        .section = CONFIG_SECTION_INTERFACE,
        .key = "menu_animation_speed",
        .lngKey = LNG_EXPANDED_CONFIG_MENU_ANIMATION_SPEED,
        .type = CFG_ENUM,
        .valuePtr = &g_config.menuAnimationSpeed,
        .enumValues = kMenuAnimationSpeedValues,
        .numEnumValues = NUM_MENU_ANIMATION_SPEEDS,
    },
    {
        .section = CONFIG_SECTION_INTERFACE,
        .key = "rank_list",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_RANK_LIST,
        .type = CFG_ENUM,
        .valuePtr = &g_config.rankList,
        .enumValues = kRankListValues,
        .numEnumValues = sizeof(kRankListValues) / sizeof(kRankListValues[0]),
    },
    {
        .section = CONFIG_SECTION_INTERFACE,
        .key = "show_reserves_meter",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_SHOW_RESERVES,
        .type = CFG_BOOL,
        .valuePtr = &g_config.showReservesMeter
    },
    {
        .section = CONFIG_SECTION_INTERFACE,
        .key = "live_pause_background",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_LIVE_PAUSE_BACKGROUND,
        .type = CFG_BOOL,
        .valuePtr = &g_config.livePauseBackground
    },
    {
        .section = CONFIG_SECTION_RACE,
        .key = "kart_count",
        .lngKey = LNG_EXPANDED_CONFIG_RACE_KART_COUNT,
        .type = CFG_INT,
        .valuePtr = &g_config.raceKartCount,
        .min = RACE_FIELD_CONFIG_MIN_RACERS,
        .max = RACE_FIELD_CONFIG_MAX_RACERS,
        .step = 1,
        .intSuffix = ""
    },
    {
        .section = CONFIG_SECTION_RACE,
        .key = "starting_position",
        .lngKey = LNG_EXPANDED_CONFIG_STARTING_POSITION,
        .type = CFG_INT,
        .valuePtr = &g_config.startingPosition,
        .dynamicMax = &g_config.raceKartCount,
        .min = 1, .max = RACE_FIELD_CONFIG_MAX_RACERS, .step = 1,
        .intSuffix = ""
    },
    {
        .section = CONFIG_SECTION_RACE,
        .key = "crate_respawn",
        .lngKey = LNG_EXPANDED_CONFIG_CRATE_RESPAWN,
        .type = CFG_ENUM,
        .valuePtr = &g_config.crateRespawnHalfSeconds,
        .enumValues = kCrateRespawnValues,
        .numEnumValues = sizeof(kCrateRespawnValues) / sizeof(kCrateRespawnValues[0]),
        .validateEnum = true
    },
    {
        .section = CONFIG_SECTION_RACE,
        .key = "bot_selection_mode",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_BOT_SELECTION,
        .type = CFG_ENUM,
        .valuePtr = &g_config.botSelectionMode,
        .enumValues = kBotSelectionModeValues,
        .numEnumValues = NUM_BOT_SELECTION_MODES
    },
    {
        .section = CONFIG_SECTION_RACE,
        .key = "auto_end_when_others_finish",
        .lngKey = LNG_EXPANDED_CONFIG_AUTO_END_RACES,
        .type = CFG_BOOL,
        .valuePtr = &g_config.autoEndRaceWhenOthersFinish
    },
    {
        .section = CONFIG_SECTION_MULTIPLAYER,
        .key = "extended",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_EXTENDED_MULTIPLAYER,
        .type = CFG_BOOL,
        .valuePtr = &g_config.extendedMultiplayer
    },
    {
        .section = CONFIG_SECTION_MULTIPLAYER,
        .key = "allow_oxide_station",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_OXIDE_MULTIPLAYER,
        .type = CFG_BOOL,
        .valuePtr = &g_config.allowOxideStationMultiplayer
    },
    {
        .section = CONFIG_SECTION_MULTIPLAYER,
        .key = "allow_race_tracks_in_battle",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_RACE_TRACKS_BATTLE,
        .type = CFG_BOOL,
        .valuePtr = &g_config.allowRaceTracksInBattle
    },
    {
        .section = CONFIG_SECTION_ADVENTURE,
        .key = "skip_hints",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_SKIP_HINTS,
        .type = CFG_BOOL,
        .valuePtr = &g_config.skipHints
    },
    {
        .section = CONFIG_SECTION_ADVENTURE,
        .key = "boss_cutscenes",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_BOSS_CUTSCENES,
        .type = CFG_ENUM,
        .valuePtr = &g_config.bossCutscenes,
        .enumValues = kBossCutsceneValues,
        .numEnumValues = NUM_BOSS_CUTSCENE_MODES
    },
    {
        .section = CONFIG_SECTION_ADVENTURE,
        .key = "expanded_options",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_EXPANDED_OPTIONS,
        .type = CFG_BOOL,
        .valuePtr = &g_config.expandedAdventureOptions
    },
    {
        .section = CONFIG_SECTION_ADVENTURE,
        .key = "save_anywhere",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_SAVE_ANYWHERE,
        .type = CFG_BOOL,
        .valuePtr = &g_config.saveAnywhere
    },
    {
        .section = CONFIG_SECTION_ADVENTURE,
        .key = "unlock_all_gates",
        .lngKey = LNG_EXPANDED_CONFIG_OPEN_GATES,
        .type = CFG_BOOL,
        .valuePtr = &g_config.unlockAllGates
    },
    {
        .section = CONFIG_SECTION_ADVENTURE,
        .key = "unlock_all_portals",
        .lngKey = LNG_EXPANDED_CONFIG_OPEN_PORTALS,
        .type = CFG_BOOL,
        .valuePtr = &g_config.unlockAllPortals
    },
    {
        .section = CONFIG_SECTION_UNLOCKS,
        .key = "all_characters",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_UNLOCK_CHARACTERS,
        .type = CFG_BOOL,
        .valuePtr = &g_config.unlockAllCharacters
    },
    {
        .section = CONFIG_SECTION_UNLOCKS,
        .key = "nitros_oxide",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_UNLOCK_OXIDE,
        .type = CFG_BOOL,
        .valuePtr = &g_config.unlockNitrosOxide
    },
    {
        .section = CONFIG_SECTION_UNLOCKS,
        .key = "cup_difficulties",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_UNLOCK_CUP_DIFFICULTIES,
        .type = CFG_BOOL,
        .valuePtr = &g_config.unlockCupDifficulties
    },
    {
        .section = CONFIG_SECTION_UNLOCKS,
        .key = "turbo_track",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_UNLOCK_TURBO_TRACK,
        .type = CFG_BOOL,
        .valuePtr = &g_config.unlockTurboTrack
    },
    {
        .section = CONFIG_SECTION_UNLOCKS,
        .key = "all_battle_arenas",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_UNLOCK_BATTLE_ARENAS,
        .type = CFG_BOOL,
        .valuePtr = &g_config.unlockAllBattleArenas
    },
    {
        .section = CONFIG_SECTION_VEHICLE,
        .key = "speed_stat_multiplier",
        .lngKey = LNG_EXPANDED_CONFIG_SPEED_MULTIPLIER,
        .type = CFG_INT,
        .valuePtr = &g_config.speedMultiplier,
        .min = 10,
        .max = 200,
        .step = 10
    },
    {
        .section = CONFIG_SECTION_VEHICLE,
        .key = "gravity_stat_multiplier",
        .lngKey = LNG_EXPANDED_CONFIG_GRAVITY_MULTIPLIER,
        .type = CFG_INT,
        .valuePtr = &g_config.gravityMultiplier,
        .min = 10,
        .max = 300,
        .step = 10
    },
    {
        .section = CONFIG_SECTION_VEHICLE,
        .key = "turn_stat_multiplier",
        .lngKey = LNG_EXPANDED_CONFIG_TURN_MULTIPLIER,
        .type = CFG_INT,
        .valuePtr = &g_config.turnMultiplier,
        .min = 10,
        .max = 400,
        .step = 10
    },
    {
        .section = CONFIG_SECTION_VEHICLE,
        .key = "jump_stat_multiplier",
        .lngKey = LNG_EXPANDED_CONFIG_JUMP_MULTIPLIER,
        .type = CFG_INT,
        .valuePtr = &g_config.jumpMultiplier,
        .min = 10,
        .max = 300,
        .step = 10
    },
    {
        .section = CONFIG_SECTION_VEHICLE,
        .key = "turbo_reserves_multiplier",
        .lngKey = LNG_EXPANDED_CONFIG_RESERVE_MULTIPLIER,
        .type = CFG_INT,
        .valuePtr = &g_config.reserveMultiplier,
        .min = 0,
        .max = 400,
        .step = 20
    },
    {
        .section = CONFIG_SECTION_WEAPONS,
        .key = "missile_speed_multiplier",
        .lngKey = LNG_EXPANDED_CONFIG_MISSILE_SPEED,
        .type = CFG_INT,
        .valuePtr = &g_config.missileSpeedMultiplier,
        .min = 20,
        .max = 500,
        .step = 20
    },
    {
        .section = CONFIG_SECTION_WEAPONS,
        .key = "bomb_speed_multiplier",
        .lngKey = LNG_EXPANDED_CONFIG_BOMB_SPEED,
        .type = CFG_INT,
        .valuePtr = &g_config.bombSpeedMultiplier,
        .min = 20,
        .max = 300,
        .step = 20
    },
    {
        .section = CONFIG_SECTION_WEAPONS,
        .key = "warpball_speed_multiplier",
        .lngKey = LNG_EXPANDED_CONFIG_WARPBALL_SPEED,
        .type = CFG_INT,
        .valuePtr = &g_config.warpballSpeedMultiplier,
        .min = 20,
        .max = 300,
        .step = 20
    },
    {
        .section = CONFIG_SECTION_WEAPONS,
        .key = "tnt_explosion_radius_multiplier",
        .lngKey = LNG_EXPANDED_CONFIG_TNT_RADIUS,
        .type = CFG_INT,
        .valuePtr = &g_config.tntExplosionRadiusMultiplier,
        .min = 50,
        .max = 600,
        .step = 50
    },
    {
        .section = CONFIG_SECTION_WEAPONS,
        .key = "bomb_explosion_radius_multiplier",
        .lngKey = LNG_EXPANDED_CONFIG_BOMB_RADIUS,
        .type = CFG_INT,
        .valuePtr = &g_config.bombExplosionRadiusMultiplier,
        .min = 50,
        .max = 600,
        .step = 50
    },
    {
        .section = CONFIG_SECTION_WEAPONS,
        .key = "clock_duration_multiplier",
        .lngKey = LNG_EXPANDED_CONFIG_CLOCK_DURATION,
        .type = CFG_INT,
        .valuePtr = &g_config.clockDurationMultiplier,
        .min = 20,
        .max = 250,
        .step = 10
    },
    {
        .section = CONFIG_SECTION_WEAPONS,
        .key = "allow_weapons_during_clock",
        .lngKey = LNG_EXPANDED_CONFIG_CLOCK_WEAPONS,
        .type = CFG_BOOL,
        .valuePtr = &g_config.allowWeaponsDuringClock
    },
    {
        .section = CONFIG_SECTION_MASKS,
        .key = "mode",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_MASK_MODE,
        .type = CFG_ENUM,
        .valuePtr = &g_config.maskMode,
        .enumValues = kMaskModeValues,
        .numEnumValues = NUM_MASK_MODES
    },
    {
        .section = CONFIG_SECTION_MASKS,
        .key = "protects_from_damage",
        .lngKey = LNG_EXPANDED_CONFIG_MASK_PROTECTION,
        .type = CFG_BOOL,
        .valuePtr = &g_config.maskProtectsFromDamage
    },
    {
        .section = CONFIG_SECTION_MASKS,
        .key = "damages_others",
        .lngKey = LNG_EXPANDED_CONFIG_MASK_DAMAGE,
        .type = CFG_BOOL,
        .valuePtr = &g_config.maskDamagesOthers
    },
    {
        .section = CONFIG_SECTION_MASKS,
        .key = "persists_after_oob",
        .lngKey = LNG_EXPANDED_CONFIG_MASK_PERSISTENCE,
        .type = CFG_BOOL,
        .valuePtr = &g_config.maskPersistsAfterOOB
    },
    {
        .section = CONFIG_SECTION_MASKS,
        .key = "duration_multiplier",
        .lngKey = LNG_EXPANDED_CONFIG_MASK_DURATION,
        .type = CFG_INT,
        .valuePtr = &g_config.maskDurationMultiplier,
        .min = 20,
        .max = 250,
        .step = 10
    },
    {
        .section = CONFIG_SECTION_MASKS,
        .key = "extra_speed_multiplier",
        .lngKey = LNG_EXPANDED_CONFIG_MASK_SPEED,
        .type = CFG_INT,
        .valuePtr = &g_config.maskExtraSpeedMultiplier,
        .min = 0,
        .max = 300,
        .step = 20
    },
    {
        .section = CONFIG_SECTION_CUSTOM_TRACKS,
        .key = "custom_tracks",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_CUSTOM_TRACKS,
        .type = CFG_ACTION,
    },
    {
        .section = CONFIG_SECTION_DEVELOPER_HACKS,
        .key = "developer_hacks_enabled",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_ENABLE_DEVELOPER,
        .type = CFG_BOOL,
        .valuePtr = &g_config.developerHacksEnabled,
    },
    {
        .section = CONFIG_SECTION_DEVELOPER_HACKS,
        .key = "omni_controller",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_OMNI_CONTROLLER,
        .type = CFG_BOOL,
        .valuePtr = &g_config.omniController,
    },
    {
        .section = CONFIG_SECTION_DEVELOPER_HACKS,
        .key = "one_lap_races",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_ONE_LAP,
        .type = CFG_BOOL,
        .valuePtr = &g_config.oneLapRaces,
    },
    {
        .section = CONFIG_SECTION_DEVELOPER_HACKS,
        .key = "tow_player_2",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_TOW_PLAYER,
        .type = CFG_BOOL,
        .valuePtr = &g_config.towPlayer2,
    },
    {
        .section = CONFIG_SECTION_DEVELOPER_HACKS,
        .key = "quick_race",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_QUICK_RACE,
        .type = CFG_BOOL,
        .valuePtr = &g_config.quickRace,
    },
    {
        .section = CONFIG_SECTION_DEVELOPER_HACKS,
        .key = "chaos_quick_race",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_CHAOS_TEST,
        .type = CFG_BOOL,
        .valuePtr = &g_config.chaosQuickRace,
    },
    {
        .section = CONFIG_SECTION_DEVELOPER_HACKS,
        .key = "skip_start_countdown",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_SKIP_COUNTDOWN,
        .type = CFG_BOOL,
        .valuePtr = &g_config.skipStartCountdown,
    },
    {
        .section = CONFIG_SECTION_DEVELOPER_HACKS,
        .key = "end_race_with_l3",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_END_RACE,
        .type = CFG_BOOL,
        .valuePtr = &g_config.endRaceWithL3,
    },
    {
        .section = CONFIG_SECTION_DEVELOPER_HACKS,
        .key = "win_race_with_r3",
        .availableDuringPause = true,
        .lngKey = LNG_EXPANDED_CONFIG_WIN_RACE,
        .type = CFG_BOOL,
        .valuePtr = &g_config.winRaceWithR3,
    },
};

const int g_numConfigEntries = sizeof(g_configEntries) / sizeof(g_configEntries[0]);

// Developer hacks are an umbrella switch: while developerHacksEnabled is off,
// every other option in the section is restored to its default so a hidden
// option can never silently alter gameplay.
static void NativeConfig_ResetDisabledDeveloperHacks(void)
{
    if (g_config.developerHacksEnabled)
    {
        return;
    }

    for (int i = 0; i < g_numConfigEntries; i++)
    {
        const ConfigEntry *e = &g_configEntries[i];

        if (strcmp(e->section, CONFIG_SECTION_DEVELOPER_HACKS) != 0)
        {
            continue;
        }

        // The gate itself is never reset.
        if (e->valuePtr == &g_config.developerHacksEnabled)
        {
            continue;
        }

        // Menu markers have no value to restore.
        if (e->type == CFG_ACTION || e->type == CFG_SUBSECTION)
        {
            continue;
        }

        // valuePtr points into g_config, so the same offset selects the
        // matching field of the immutable defaults.
        const size_t offset = (size_t)((const char *)e->valuePtr - (const char *)&g_config);

        if (e->type == CFG_BOOL)
        {
            *(bool *)e->valuePtr = *(const bool *)((const char *)&s_defaults + offset);
        }
        else
        {
            *(int *)e->valuePtr = *(const int *)((const char *)&s_defaults + offset);
        }
    }
}

static void NativeConfig_ClampDependentValues(void)
{
    if (g_config.raceKartCount < RACE_FIELD_CONFIG_MIN_RACERS)
    {
        g_config.raceKartCount = RACE_FIELD_CONFIG_MIN_RACERS;
    }
    if (g_config.raceKartCount > RACE_FIELD_CONFIG_MAX_RACERS)
    {
        g_config.raceKartCount = RACE_FIELD_CONFIG_MAX_RACERS;
    }
    if (g_config.startingPosition < 1)
    {
        g_config.startingPosition = 1;
    }
    else if (g_config.startingPosition > g_config.raceKartCount)
    {
        g_config.startingPosition = g_config.raceKartCount;
    }
}

void NativeConfig_ApplyDependencies(const ConfigEntry *changedEntry)
{
    if (changedEntry == NULL)
    {
        return;
    }

    if (changedEntry->valuePtr == &g_config.raceKartCount)
    {
        NativeConfig_ClampDependentValues();
    }
    if (changedEntry->valuePtr == &g_config.developerHacksEnabled)
    {
        NativeConfig_ResetDisabledDeveloperHacks();
    }
}

static bool NativeConfig_ParseLanguageOverride(const ConfigEntry *entry, const char *value, void *destination,
                                               ConfigParseMode mode, bool *result)
{
    if (entry->valuePtr != &g_config.textLanguage) { return false; }
    int slot = NativeTextRuntime_LanguageSlot(value);
    if (slot >= 0)
    {
        *(int *)destination = slot;
        *result = true;
        return true;
    }
    for (int i = 0; i < entry->numEnumValues; i++)
    {
        if (strcmp(value, entry->enumValues[i].name) == 0) { return false; }
    }
    if (mode == CONFIG_PARSE_STRICT) { return false; }
    char *end;
    long number = strtol(value, &end, 10);
    *(int *)destination = end != value && *end == '\0' && number >= 0 && number < NATIVE_TEXT_CUSTOM_FIRST &&
                          NativeTextRuntime_LanguageId((int)number) != NULL ? (int)number : NATIVE_LANGUAGE_ENGLISH;
    *result = true;
    return true;
}

static void *NativeConfig_ConfigDestination(const ConfigEntry *entry, void *context)
{
    size_t offset = (size_t)((const char *)entry->valuePtr - (const char *)&g_config);
    return (char *)context + offset;
}

ConfigLoadResult NativeConfig_ReadPresetDefaults(const char *path)
{
    NativeConfig candidate = g_config;
    ConfigLoadResult result = NativeConfig_ReadFile(path, &candidate, NativeConfig_ConfigDestination,
                                                     g_configEntries, g_numConfigEntries, CONFIG_PARSE_STRICT,
                                                     NativeConfig_ParseLanguageOverride, NULL);
    if (result == CONFIG_LOAD_OK)
    {
        g_config = candidate;
        NativeConfig_ClampDependentValues();
    }
    return result;
}

ConfigLoadResult NativeConfig_ApplyPresetFile(const char *path)
{
    ConfigLoadResult result = NativeConfig_ReadPresetDefaults(path);
    if (result == CONFIG_LOAD_OK)
    {
        NativeConfig_ResetDisabledDeveloperHacks();
    }
    return result;
}

static const char *NativeConfig_LanguageNameOverride(const ConfigEntry *entry, int value)
{
    if (entry->valuePtr == &g_config.textLanguage && value >= NATIVE_TEXT_CUSTOM_FIRST)
    {
        return NativeTextRuntime_LanguageId(value);
    }
    return NULL;
}

// Whether the file gave a value to any entry of the section.
static bool NativeConfig_AnyRead(const char *section, const bool *entryRead)
{
    for (int i = 0; i < g_numConfigEntries; i++)
    {
        if (entryRead[i] && strcmp(g_configEntries[i].section, section) == 0)
        {
            return true;
        }
    }
    return false;
}

static NativeConfig s_futureBaseline;

// Runtime language fallbacks are part of startup, not edits to a newer file.
void NativeConfig_FinishStartup(void)
{
    if (NativeMigrator_IsFuture()) { s_futureBaseline = g_config; }
}

ConfigLoadResult NativeConfig_Load(void)
{
    printf("[Config] Base:       %s\n", NativeAssets_GetBaseDir());
    char path[512];
    NativePath_Join(path, sizeof(path), NativeStr8_FromCString(NativeAssets_GetBaseDir()), NATIVE_STR8_LIT("config.ini"));
    bool entryRead[sizeof(g_configEntries) / sizeof(g_configEntries[0])] = {false};
    ConfigLoadResult result = NativeConfig_ReadFile(path, &g_config, NativeConfig_ConfigDestination, g_configEntries,
                                                    g_numConfigEntries, CONFIG_PARSE_COMPATIBLE,
                                                    NativeConfig_ParseLanguageOverride, entryRead);
    NativeConfig_ClampDependentValues();
    g_config.audioSaved = NativeConfig_AnyRead(CONFIG_SECTION_AUDIO, entryRead);
    if (result != CONFIG_LOAD_OK)
    {
        if (result == CONFIG_LOAD_INVALID) { NativeConfig_DisableSave(); }
        printf("[Config] Could not read config.ini (%s)\n", path);
        NativeConfig_ResetDisabledDeveloperHacks();
        return result;
    }

    if (g_config.frameRate < NATIVE_PRESENT_ORIGINAL || g_config.frameRate > NATIVE_PRESENT_UNLOCKED)
    {
        g_config.frameRate = NATIVE_PRESENT_ORIGINAL;
    }
    printf("[Config] config.ini opened OK\n");

    // Applied after the whole file is parsed so key order in config.ini does
    // not matter: developer hack options only take effect while the section is
    // enabled.
    NativeConfig_ResetDisabledDeveloperHacks();
    for (int i = 0; i < g_numConfigEntries; i++)
    {
        if (entryRead[i]) { return CONFIG_LOAD_OK; }
    }
    // A metadata-only file must still offer the first-run profile choice.
    return CONFIG_LOAD_NOT_FOUND;
}

static bool NativeConfig_WriteIni(FILE *file, const void *context)
{
    (void)context;
    if (!NativeMigrator_WriteVersion(file) || fputc('\n', file) == EOF) { return false; }
    const char *lastSection = NULL;

    for (int i = 0; i < g_numConfigEntries; i++)
    {
        const ConfigEntry *e = &g_configEntries[i];

        // Menu-only rows have no config.ini representation.
        if (e->type == CFG_ACTION || e->type == CFG_SUBSECTION)
        {
            continue;
        }

        if (lastSection == NULL || strcmp(e->section, lastSection) != 0)
        {
            if (lastSection != NULL && fputc('\n', file) == EOF)
            {
                return false;
            }
            if (!NativeIni_WriteSection(file, e->section))
            {
                return false;
            }
            lastSection = e->section;
        }

        if (!NativeConfig_WriteValue(file, e, e->valuePtr, NativeConfig_LanguageNameOverride))
        {
            return false;
        }
    }

    return true;
}

// Preserve unknown options and newer enum values when running an older build.
static bool NativeConfig_SaveFuture(const char *path)
{
    enum { COUNT = sizeof(g_configEntries) / sizeof(g_configEntries[0]) };
    struct NativeIniUpdate updates[COUNT];
    char numbers[COUNT][CONFIG_NUMBER_BYTES];
    size_t count = 0;
    for (int i = 0; i < COUNT; i++)
    {
        const ConfigEntry *e = &g_configEntries[i];
        if (e->type == CFG_ACTION || e->type == CFG_SUBSECTION) { continue; }
        const void *old = NativeConfig_ConfigDestination(e, &s_futureBaseline);
        if (!memcmp(old, e->valuePtr, e->type == CFG_BOOL ? sizeof(bool) : sizeof(int))) { continue; }
        const char *value = NativeConfig_FormatValue(e, e->valuePtr, NativeConfig_LanguageNameOverride, numbers[i]);
        updates[count++] = (struct NativeIniUpdate){e->section, e->key, value};
    }
    if (count && !NativeIni_Update(path, updates, count)) { return false; }
    s_futureBaseline = g_config;
    return true;
}

static bool s_saveDisabled;

bool NativeConfig_CanSave(void)
{
    return !s_saveDisabled;
}

void NativeConfig_DisableSave(void)
{
    s_saveDisabled = true;
}

void NativeConfig_Save(void)
{
    if (!NativeConfig_CanSave())
    {
        return;
    }
    char path[512];
    if (!NativePath_Join(path, sizeof(path), NativeStr8_FromCString(NativeAssets_GetBaseDir()), NATIVE_STR8_LIT("config.ini")) ||
        !(NativeMigrator_IsFuture() ? NativeConfig_SaveFuture(path) : NativeIni_Save(path, NativeConfig_WriteIni, NULL)))
    {
        fprintf(stderr, "[Config] Could not save config.ini\n");
    }
}
