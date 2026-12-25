# Options and configuration

Open **Options** from the main menu or any race/battle/Adventure pause menu.
Both entry points use the same screen. During a pause, unavailable settings
remain visible and selectable, with their current values in gray; confirm and
Left/Right do not change them.

Edit unavailable settings from the main menu.

`Triangle` or `Start` goes back one screen. Leaving Options returns to the
calling menu and its selected row. The game stays paused until you resume from
the pause menu.

Configuration changes apply at runtime and are saved when leaving Options.
They are persisted in `config.ini` in the asset base directory.

## Upgrading from 3.12

Install the new executable and its matching `resources/` folder together.
Keep your settings in place. If any of `config.ini`, `profile.ini`, `controls.ini`
or `camera.ini` exists, the first launch of 4.0 checks `[Meta]` in `config.ini`.
An absent version means all pending updates apply. With no settings files,
the game starts fresh and uses the normal disc picker.

- Look for the original settings in `config.ini.bak` beside `config.ini`.
  Existing backups are kept with numbered filenames. To retry with the old
  settings, close the game and copy the backup over `config.ini`.
- Renamed settings keep their values. An existing setting under the new
  name takes priority. The old `pgxp` setting selects **Classic** for
  `Off` or `0` and **Native** for `Geometry`, `Perspective`, `1` or `2`. New
  settings such as frame rate and autosave follow the active profile.
- The game moves `assets/ctr-u.bin` and `assets/ctr-e.bin` and their matching
  CUE files directly into `assets/ROMS/`. If a destination already exists,
  the original pair stays in place. Check both files before resolving a
  conflict manually. Extracted files alone still require an NTSC-U image.

The version marker prevents repeat moves. Releases without migration steps
can be skipped. A newer settings version is accepted and kept on save.
Memory card saves remain in place. Quick states and replay checkpoints from
3.12 use an incompatible format and must be recorded again.

## ROMs

Open **Options → ROMs** from the main menu or while paused. The required NTSC-U
disc appears first, followed by the optional PAL-EU disc. Each entry shows its
filename or **Missing** in gray. A red filename means the disc ID matches but the
checksum differs. Highlight the entry to see the warning.

Choose **Add** at the bottom and select a [raw BIN](../../README.md#installation).
Expanded copies the image into `assets/ROMS/`. A CUE in the same folder with the
same base name is copied automatically. For example, selecting `Europe.bin` also
imports `Europe.cue` if present. Keep the game open until the import finishes.

- An unknown disc is rejected. For a checksum mismatch, choose **Confirm Import**
  to proceed or **Cancel** to leave the files untouched. An installed NTSC-U with
  a mismatched checksum requires confirmation in the console at each launch.
- A duplicate image is skipped. If a different file already uses the same name,
  the importer reports a conflict and leaves the existing files in place.
- If several images match an entry, a verified checksum wins. Ties go to the
  first filename in alphabetical order, ignoring case.
- A newly preferred NTSC-U takes effect on restart. The current session keeps
  using the original disc. Readable [PAL-EU languages](LANGUAGE.md#optional-european-disc)
  become available immediately, even during a pause.

If you copy files into `assets/ROMS/` yourself, restart the game to refresh the list.

## Configuration profiles

On first launch, choose a profile.

- **Vanilla**: original PS1-like experience
- **Expanded**: native resolution, quality-of-life improvements and extra modes

You can change it later under **Options > Active Profile** in the main menu. With existing settings, you can
keep them and use the profile for missing values only, or apply its preset.
Applying a preset changes only the options it lists. The dash marks the active
profile, even if individual settings have since changed.

At startup, the game loads the built-in settings, applies the selected preset,
then reads `config.ini`. Explicit values in `config.ini` take precedence.
The game then applies any dependencies between options. Saving Options writes
all settings to `config.ini`.

Cancelling the initial choice selects Expanded.

The section names below match the headers in `config.ini`. The menu groups them as follows.

- **System** — Video, Graphics, Audio, Controls and Language
- **Game** — General, Interface, Race, Multiplayer, Adventure and Unlocks
- **Modifiers** — Vehicle, Weapons and Masks

## Video

| Key              | Values                                 | Description                                                                                           |
|------------------|----------------------------------------|-------------------------------------------------------------------------------------------------------|
| `fullscreen`     | `true` / `false`                       | Borderless fullscreen on startup                                                                      |
| `aspect_ratio`   | `4:3`, `16:9`, `16:10`, `21:9`         | Display aspect ratio                                                                                  |
| `frame_rate`     | `30`, `60`, `Auto`, `Unlocked`         | Select the presentation rate independently of the simulation                                          |
| `vsync`          | `true` / `false`                       | Synchronize presentation to the display refresh; applies immediately, gameplay timing stays unchanged |
| `render_scale`   | `Original`, `2X`, `3X`, `4X`, `Native` | Internal render resolution; Native follows the presentation viewport                                  |
| `smooth_scaling` | `true` / `false`                       | Use linear filtering when presenting scaled output                                                    |

## Graphics

| Key                        | Values                      | Description                                                                           |
|----------------------------|-----------------------------|---------------------------------------------------------------------------------------|
| `renderer`                 | `Classic`, `PGXP`, `Native` | Track renderer and subpixel precision                                                 |
| `increase_draw_distance`   | `true` / `false`            | Extends viewing, model LOD, and texture detail distances to 4x the original distances |
| `disable_split_screen_lod` | `true` / `false`            | Use full-detail tracks, models, and effects in split-screen                           |
| `dithering`                | `true` / `false`            | Enable color dithering                                                                |
| `texture_filtering`        | `true` / `false`            | Enable bilinear filtering for PSX textures                                            |
| `anisotropic_filtering`    | `true` / `false`            | Hardware anisotropy up to 16x for minification. Close-ups follow `texture_filtering`. |
| `fxaa`                     | `true` / `false`            | Apply FXAA to the 3D scene before drawing the HUD, menus and text.                    |

PGXP combines subpixel motion with perspective-correct textures.
The `Native` renderer offers smooth subpixel motion and perspective-correct textures
in single-player and split-screen for up to four players.

## Audio

The **Audio** section contains the original effects/music/voice volume sliders
and mono/stereo setting. Left/Right adjusts volumes; confirm switches mono/stereo.
Previews stop when leaving Audio. In the main menu, Music uses the menu's existing
music as feedback. The `[Audio]` section stores `fx_volume`, `music_volume`, `voice_volume` and `stereo`.

## Controls

Input bindings, deadzones, stick sensitivity, player assignment and per-player vibration are kept
separately in `controls.ini` in the asset base and edited from **Options > System > Controls**. See
[the controls guide](CONTROLS.md).

## Language

Choose text and voice languages independently under **Options > System > Language**.
See the [language player guide](LANGUAGE.md) for setup and custom translations.

## General

| Key                       | Values           | Description                                                                                                                                                                                                                                                                                                                                                                   |
|---------------------------|------------------|-------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `skip_intro`              | `true` / `false` | Skip boot intros and go straight into main menu                                                                                                                                                                                                                                                                                                                               |
| `skip_podium_ceremonies`  | `true` / `false` | Skip post-event podium ceremonies                                                                                                                                                                                                                                                                                                                                             |
| `expanded_modes`          | `true` / `false` | Offer standalone Relic Race, CTR Challenge and Crystal Challenge events in Arcade, **Custom** cups in Cup selection (create, edit, play or delete them; saved in the `custom-cups/` folder next to `config.ini`), and the **Regular / Chaos** choice with its [rules setup](CHAOS.md) when starting Arcade, VS and Battle. Adventure offers Chaos through `expanded_options`. |
| `engine_selection`        | `true` / `false` | Choose an engine class independently of the character with L1/R1 during character selection. Available classes are Balanced, Acceleration, Speed, Turn and Maxed Out; Adventure profiles save each player's selection.                                                                                                                                                        |
| `extra_difficulty_levels` | `true` / `false` | Offer Super Hard and Ultra Hard in Arcade and Adventure setup                                                                                                                                                                                                                                                                                                                 |
| `autosave`                | `true` / `false` | Save Adventure progress to its own slot on entering a hub, and new cup wins without asking. A notice confirms each save. Start a new Adventure or load one first; other slots are never overwritten.                                                                                                                                                                          |

## Interface

| Key                     | Values                                        | Description                                                                                                                          |
|-------------------------|-----------------------------------------------|--------------------------------------------------------------------------------------------------------------------------------------|
| `remember_camera`       | `true` / `false`                              | Remember each player's L2 camera choice between races and game sessions, in `camera.ini`.                                            |
| `loading_screen`        | `Vanilla` / `No text` / `Fade`                | Choose the checkered flag with or without loading text, or a fade to black for loading transitions.                                  |
| `menu_animation_speed`  | `Vanilla` / `Fast` / `Extra Fast` / `Instant` | Speed of menu slide and fly-in transitions: `Fast` is 200% and `Extra Fast` is 400% of vanilla; `Instant` turns menu animations off. |
| `rank_list`             | `Vanilla` / `Saphi-like` / `Expanded`         | 1P standings. Vanilla shows the top four. Saphi-like shows everyone in one column up to four karts, then two staggered columns. Expanded marks you with an arrow and shows up to eight racers. Above eight, it keeps the top three and five positions around you. Both new layouts dim distant rivals. Boss races keep the original layout. |
| `show_reserves_meter`   | `true` / `false`                              | Show the in-game reserves meter                                                                                                      |
| `live_pause_background` | `true` / `false`                              | Renders the paused 3D scene instead of the original static pause image                                                               |

## Race

| Key                           | Values                               | Description                                                                                                                                                                                       |
|-------------------------------|--------------------------------------|---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `kart_count`                  | `2`–`16`                             | Request a total field size including humans in ordinary Arcade and Adventure races and cups. The eligible bot roster and the starting grid can reduce the field; human players are never removed. |
| `starting_position`           | `1`–`kart_count` (default `1`) | Choose player one's Arcade grid position. In cups this applies only to the first race. Smaller fields use the last available position if needed. Adventure keeps its own grid. |
| `crate_respawn`               | `0s`–`10s` in 0.5s steps, then `Never` | Delay before weapon and fruit crates regrow. The default is `1s`. Zero starts the 16-tick growth immediately. Time crates stay single-use. |
| `bot_selection_mode`          | `Vanilla` / `R. unlocked` / `R. all` | Choose the normal Arcade and Adventure bot roster; boss races and the Purple Gem Cup remain fixed                                                                                                 |
| `auto_end_when_others_finish` | `true` / `false`                     | End the race once every other racer has arrived                                                                                                                                                   |

## Multiplayer

| Key                           | Values           | Description                                                                                              |
|-------------------------------|------------------|----------------------------------------------------------------------------------------------------------|
| `extended`                    | `true` / `false` | Allow 3P/4P Arcade races and use the configured field in multiplayer. Otherwise 2P is capped at 6 karts. |
| `allow_oxide_station`         | `true` / `false` | Allow selecting Oxide Station in multiplayer                                                             |
| `allow_race_tracks_in_battle` | `true` / `false` | Add race tracks to the Battle mode track selector                                                        |

## Adventure

| Key                  | Values                               | Description                                                                                                                                                                                                                                                                                                                 |
|----------------------|--------------------------------------|-----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `skip_hints`         | `true` / `false`                     | Skip mask hints in adventure mode                                                                                                                                                                                                                                                                                           |
| `boss_cutscenes`     | `Unskippable` / `Skippable` / `Skip` | Control boss introduction and key-award cutscenes                                                                                                                                                                                                                                                                           |
| `expanded_options`   | `true` / `false`                     | Offer [difficulty selection](ADVENTURE_DIFFICULTY.md), extended character selection, [2P co-op](2P_ADVENTURE.md), [Chaos](CHAOS.md) and [custom Adventures](CUSTOM_ADVENTURES.md) (randomize or customize destinations, rewards, requirements and bosses, and keep or share them as TOML files) when creating an Adventure. |
| `save_anywhere`      | `true` / `false`                     | Allows to save/load anywhere in the adventure mode hubs by pressing select or the equivalent key                                                                                                                                                                                                                            |
| `unlock_all_gates`   | `true` / `false`                     | Opens all adventure wood gates bypassing the key requirements                                                                                                                                                                                                                                                               |
| `unlock_all_portals` | `true` / `false`                     | Unlock all warp pads and boss garages                                                                                                                                                                                                                                                                                       |

## Unlocks

| Key                 | Values           | Description                                                          |
|---------------------|------------------|----------------------------------------------------------------------|
| `all_characters`    | `true` / `false` | Unlock all standard characters                                       |
| `nitros_oxide`      | `true` / `false` | Add Nitros Oxide to the character select menu                        |
| `cup_difficulties`  | `true` / `false` | Unlock all available cup difficulties without changing save progress |
| `turbo_track`       | `true` / `false` | Unlock Turbo Track without changing save progress                    |
| `all_battle_arenas` | `true` / `false` | Unlock all battle arenas without changing save progress              |

## Vehicle

| Key                         | Values               | Description                                                                                                              |
|-----------------------------|----------------------|--------------------------------------------------------------------------------------------------------------------------|
| `speed_stat_multiplier`     | `10`–`200` (percent) | Kart top-speed multiplier                                                                                                |
| `gravity_stat_multiplier`   | `10`–`300` (percent) | Kart gravity multiplier. The lower the value, the more you'll spend in the air when jumping or dropping.                 |
| `turn_stat_multiplier`      | `10`–`400` (percent) | Kart turn-rate multiplier. Higher values makes turning easier.                                                           |
| `jump_stat_multiplier`      | `10`–`300` (percent) | Kart jump-height multiplier                                                                                              |
| `turbo_reserves_multiplier` | `0`–`400`  (percent) | Reserve accumulation multiplier. The higher the value, the more reserve your kart will get when executing a turbo drift. |

## Weapons

| Key                                | Values               | Description                           |
|------------------------------------|----------------------|---------------------------------------|
| `missile_speed_multiplier`         | `20`–`500` (percent) | Missile speed multiplier              |
| `bomb_speed_multiplier`            | `20`–`300` (percent) | Bomb speed multiplier                 |
| `warpball_speed_multiplier`        | `20`–`300` (percent) | Warpball speed multiplier             |
| `tnt_explosion_radius_multiplier`  | `50`–`600` (percent) | TNT/Nitro explosion radius multiplier |
| `bomb_explosion_radius_multiplier` | `50`–`600` (percent) | Bomb explosion radius multiplier      |
| `clock_duration_multiplier`        | `20`–`250` (percent) | Clock slowdown duration multiplier    |
| `allow_weapons_during_clock`       | `true` / `false`     | Allow weapon usage while clocked      |

## Masks

| Key                      | Values                                                   | Description                           |
|--------------------------|----------------------------------------------------------|---------------------------------------|
| `mode`                   | `Normal` / `Random` / `Inverted` / `All Uka` / `All Aku` | Mask assignment mode                  |
| `protects_from_damage`   | `true` / `false`                                         | Mask makes driver immune to damage    |
| `damages_others`         | `true` / `false`                                         | Mask damages other drivers on contact |
| `persists_after_oob`     | `true` / `false`                                         | Mask stays active after falling OOB   |
| `duration_multiplier`    | `20`–`250` (percent)                                     | Mask weapon duration multiplier       |
| `extra_speed_multiplier` | `0`–`300` (percent)                                      | Mask extra speed multiplier           |

## Developer Hacks

The options in this section are normally hidden, and they can be enabled via an in-game cheat code.
Hold `L1` and `R1` and then press `↓` `→` `X` `↓` to do so.
These are meant to speed up testing during development.

`developer_hacks_enabled` is an umbrella switch. While it is `false` the section is hidden *and* every
other option in it is restored to its default value, so a hidden option cannot silently alter gameplay.
Setting the other options to `true` in `config.ini` therefore has no effect until this key is also `true`.

| Key                       | Values           | Description                                                                                                                                                                                                        |
|---------------------------|------------------|--------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `developer_hacks_enabled` | `true` / `false` | Controls the visibility of the section and gates every other option in it. Once enabled, set it back to false to hide the menu and reset the rest of the section to its defaults                                   |
| `omni_controller`         | `true` / `false` | Mirrors player 1's device input to every controller slot, for testing 4 controllers as a single player                                                                                                             |
| `one_lap_races`           | `true` / `false` | Forces every race to a single lap. Extends the 1-lap cheat code, which only covers Arcade and Versus, to all races with no exception                                                                               |
| `tow_player_2`            | `true` / `false` | Holds the Adventure co-op partner kart right behind the lead racer. `select` toggles the tow in-race                                                                                                               |
| `quick_race`              | `true` / `false` | `R3` in the main menu skips the menus and starts a 1P arcade race in Crash Cove as Crash, on the easiest difficulty and the default lap count.                                                                     |
| `chaos_quick_race`        | `true` / `false` | `Start` on a Chaos effect during save creation launches a 1P Adventure race as Crash in Crash Cove with only that effect, 5s duration and a 10s interval trigger.                                                  |
| `skip_start_countdown`    | `true` / `false` | Skips the traffic light countdown and the start-line fly-in, so every race goes the instant the level appears. Applies to restarts too.                                                                            |
| `end_race_with_l3`        | `true` / `false` | `L3` in-race ends any event, including battle and Crystal Challenge, as it currently stands, so the podium and results can be checked without playing it out.                                                      |
| `win_race_with_r3`        | `true` / `false` | `R3` in-race wins: first place and all CTR letters in races, every crystal in Crystal Challenge. Racers who already finished keep their places. Battle is not covered. Times set this way can be saved as records. |

[Back to the README](../../README.md)
