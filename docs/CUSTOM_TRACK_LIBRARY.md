# Custom track library: developer reference

For installation, supported modes and troubleshooting, see the
[player guide](features/CUSTOM_TRACKS.md). The Custom Content menu, the Xdelta job and
transaction shared with characters, the decoder and the live diagnostics are in
the [custom content reference](CUSTOM_CONTENT.md).

## Library and identity

`platform/custom-tracks/native_track_library.c` scans immediate subdirectories of
`assets/tracks/`. Each track requires `track.lev` and `track.vrm`. Local music (`track.sca` or the pair
`track.xa` and `track-final.xa`),
`preview.png` or `preview.jpg`, `minimap.bin` and `track.ini` are optional. Missing metadata falls back to the
directory name for the title and `local:<directory name>` for the identity.
The manifest accepts `id`, `title`, `author`, `music`, `relic_sapphire`,
`relic_gold`, `relic_platinum` and `trackrom_lod` (`on`/`off`, absent for Auto;
the older `high_detail` is read as an alias) and `minimap`
(`original`, `detailed` or `simple`; absent or unrecognised means `original`) once each; unknown or duplicate keys
are rejected. `music` is `custom` for the track's local music or
`retail:<level ID>` for one of the 18 retail music selections. Missing or invalid
selections fall back to local music when present, otherwise Crash Cove; invalid
explicit selections are corrected when the registry is published. Mode hints
and selection eligibility are determined by the application. Identities must
be unique. `.ctr-disabled` marks a disabled track.

Importing a track whose manifest has no `id` writes `track:<LEV hash>-<VRM hash>`, so the
same files get the same identity from any patch or folder. Installed tracks and manifests with
an `id` keep theirs, because saves, Adventures, Cups and records refer to it. The content
identity covers only the LEV and the VRM: one different byte makes another track, while the
title, author, music and preview do not count. `native_hash.h` holds the 64-bit FNV-1a shared
with the record keys.

Relic times use `M:SS:HH` or `MM:SS:HH` (hundredths), with seconds from 00 to
59. Missing values default to sapphire `3:00:00`, gold `2:30:00`, and platinum
`2:00:00`. Each value is independent; malformed explicit values reject the manifest.

`NativeTrackLibrary_Refresh` replaces the registry. Metadata pointers borrowed
from it are invalid after refresh; runtime IDs are assigned in scan order and
must not be persisted or used as retail table indices. Custom IDs range from
`0x100` to `0x7fff`. High scores and ghosts use the stable identity plus hashes
of both LEV and VRM, not the runtime ID. One-lap debug races do not persist
three-lap records. Record files also store the custom character of each entry
([character references](CUSTOM_CHARACTERS_IMPLEMENTATION.md#records-and-ghosts)).

The scan checks file presence and derives mode hints from the LEV, but does not
certify that a track is playable. Folder import and on-demand reads check LEV
pointer-map bounds and a minimum level header, and VRM image bounds. These are
not comprehensive gameplay or asset validation.

## Preview images

`platform/custom-tracks/native_track_preview.c` owns the preview files and the
texture that shows them. `preview.png`, which the game writes at 640x480, takes
precedence over `preview.jpg`. Files are written through `preview.tmp` and
renamed, so a failed save keeps the previous image. Track selection and the
preview page share one full colour texture; `NativeTrackPreview_IsCurrent` tells a
caller that another load has replaced its image.

Generation and acquisition run the executable again as a helper process, because
loading a level replaces the engine state that the menu is using:

| Argument | Window | View |
|---|---|---|
| `--capture-preview <track folder>` | hidden, unpaced | start line |
| `--acquire-preview <track folder>` | visible | chosen with a free camera |

The helper reads only that folder, boots straight into a scene-only Time Trial
(`game/230/custom-tracks/MM_TrackPreviewCapture.c`, camera and menu in
`MM_TrackPreviewAcquire.c`), skips track audio, never saves settings and exits.
Exit status 10 means saved and 0 means cancelled by the player; anything else is
a failure. One helper runs at a time. An unattended one is stopped after 60
seconds.

An import review generates missing previews in the background. The page's own
requests take priority, discarding stops the helper first, and installation waits,
because the staged folder cannot be moved while a helper is using it.

## Minimaps

`platform/custom-tracks/native_track_minimap.c` generates, stores and loads
minimaps; `native_track_map.c` decodes a track's own map from its LEV and VRM.
A decoded map needs both visible and transparent pixels. An empty image or
an opaque rectangle triggers the generated fallback on import.
Neither track file is modified, so record identities are unaffected.

The generator reads the ground quadblocks and restart point links. The game
supplies the slow terrain rule. `minimap.bin` holds both styles with their
quarter turn and the world rectangle under each image, and is limited to the
size of the largest retail race maps (95x94). It is written through
`minimap.bin.tmp`, installed with the track, and an unreadable file is treated as
absent.

`game/UI/UI_CustomMap.c` owns the shared host texture used by menus and HUD;
`TrackMapImage_IsCurrent` tells a caller that another upload has replaced its
image. `UI_MapProjection.c` places world positions on a minimap. At level load
`UI_CustomMap.c` prepares the chosen generated map and its `struct UIMap`
projection, which `UI_Map_Metadata` returns instead of the level's metadata. If
the file cannot be used, the level's own map is drawn.

## Import and runtime

`NativeTrackImport_Directory` (`platform/custom-tracks/import/folder/track_folder_import.c`)
validates a folder and prepares it as a candidate; folder and Xdelta imports then
share the review and transaction of the
[custom content reference](CUSTOM_CONTENT.md#xdelta-import).

The Xdelta detector (`platform/custom-tracks/import/xdelta/track_attempt_*.c`) compares the
18 retail 1P circuit LEV/VRM pairs and the four LOD pairs of each battle arena in
the extracted discs, and prepares pairs with a changed LEV through the same
importer; a changed VRM alone only retextures the retail level. Patches such as
CTR Unlimited store custom circuits in arena slots. Nothing in a LEV reliably
separates a circuit from an arena, so a modified arena is also offered and can be
excluded in review. An arena candidate plays its arena's song: retail when it
matches a retail song, otherwise a generated SCA. Retail music therefore covers
the battle arenas as well as the circuits. CTR Unlimited and mods built on it add
a non-retail `HOOKSC.BIN` to the disc
(`platform/custom-tracks/import/xdelta/track_ctr_unlimited_arenas.c`); its seven-pointer table titles the arena
candidates, which stay untitled when the file is missing. That
mod adds bot paths and item crates at runtime from each level's restart points;
its LEVs hold neither, so imported tracks have no bots or crates. For recognized
custom loaders it also follows their
BIGFILE index arrays to such pairs in the circuit and arena groups, whose LOD
slots can hold independent tracks. Byte-identical pairs are prepared once.
Attempts only find pairs and note the BIGFILE VRM file each was found in; a pair
a later attempt finds again gains that file. Two steps then complete every prepared
track whichever attempt found it (`track_complete.c`): titles and music, each trying
its sources in order until one answers. Titles come from `HOOKSC.BIN` (arenas), an
`ALL.BIN` loader, the LEGO-style menu of `ADVC.BIN` and the `ADVC.BIN` menu that
indexes its names through an order table. Music levels come from the `ADVC.BIN`
menu's jump table, which stores the level each selection starts, then from the arena
and slot assumptions. When no level can be established, music is skipped rather
than taken from an unrelated slot. A last strategy, `TrackAttempt_AppendedEntries`,
covers patches that add entries after the retail ones and load them with code of
their own: each appended entry is classified by content (a valid VRM, or a LEV
that is not a racer model), and a LEV takes the unclaimed VRM before or after it.
In a regular sorted relocation table, mid-detail texture references tagged
with bit 1 point to a single layout. The importer expands each distinct layout
into four distance slots, preserving animated references (bit 0) and low-detail
textures. It rejects unmapped references and incomplete single layouts.
For these levels, a shared uncompressed face mask may leave a whole checkpoint
without visible road. The importer enables textured ground at such checkpoints,
excluding triggers, walls and kill planes. It leaves per-area masks untouched.

For empty instance lists with consecutive RM18, RM20 and RM21 data, the
importer binds the versioned model keys to the recorded transforms. It
converts half-rate quaternion samples to matrices, keeps the kart-relative
poses, and pairs the two actor clips with their recorded frame selectors.
Negative frame numbers hide the model. The RM21 sequence cycles through
its takes with a 90-tick interval. A unique ordered route can also supply
the floating guide. These are visual instances only.

The resulting LEV uses ordinary InstDefs and the existing model, clip and
visibility machinery. The extension at 0x154 describes one motion channel
per definition. The loader checks channel ranges before playback. The
simulation updates the transforms once per tick, relative to player one
for the follower and guide, with no overlay code executed at runtime.

For a single track queued directly as a VRM followed by the preceding LEV,
the importer looks for a menu title next to the boss mode label and checks
it against the executable, allowing the latter to omit apostrophes.
It can use a unique replacement circuit sequence and instrument bank from
KART.HWL when the retail music tables still match. Menu music is excluded.
For appended LEVs with bit 31 set in the relocation map size, the importer
expands 16-bit byte deltas (0xffff introduces a 32-bit delta). When absolute
PS1 texture pointers reference single layouts, it repeats each mid-detail
layout across all four distance slots. When a loader selects between two
LEV/VRM pairs, the importer can match them to name overrides in a menu overlay.
For compressed courses, the importer checks for two map icons immediately
after the map projection in the first spawn table. These can replace stale
hub icons. If the level has no icon lookup and an empty spawn table, an RC
entry following the VRM can provide both records and the projection when
its instance offset matches the level. The importer keeps the new bindings
only if the original map decodes from the paired VRM. Menus and races then
use the usual icon IDs 3 and 4.

For levels with a shared visibility record and a pool of hidden placeholders,
the importer checks overlays for a placement table followed by the same ordered
model addresses and scales. It writes level instances and precomputes the
nearest objects per area within the original pool budget, giving priority to
marked landmarks. Matching external banks can supply packed deltas or direct
vertices. The importer interprets placement selectors per model. In-range
pose indices keep their fixed variants. Values beyond the frame range are
treated as millisecond offsets into a retail animation loop. External banks
with only zero selectors loop from the start. For direct-vertex banks with
matching motion channels and a shared period, the importer interpolates
the poses forward and backward at the retail tick rate. If the overlay also
references matching angle-dependent height curves and vertex weights, each
placement gets a separate animation with the rotation and vertical displacement
baked into its vertices. Unsupported layouts keep the shared pose sequence.
The original overlay's movement
paths, firing schedules and interactions are not reproduced.
On custom tracks without camera-search surfaces, the camera uses
the driver's visibility list for level objects.

Some tracks store checkpoint quad indices in the opening camera slot.
The loader skips the fly-in for these tracks. When the same level supplies
a validated four-area sky table, single-player races select the skybox, glow
and background colors by the quad under the driver. While airborne, the
driver's checkpoint supplies the quad.

With increased draw distance, Native filters its usual set of visible
surfaces by area for each viewport. Both sides of a crossing include the
two road quads linked by consecutive checkpoints. The local visibility list
can also expose the adjoining passage without drawing the whole next area.
At standard distance only surfaces missing from every visibility list in
the active area are added to the local list. Ordinary tracks retain their
usual visibility rules.

If the level has no mapped song, the importer looks for a unique pair of
root XA files named after at least three initial characters of the title,
with suffixes `N.XA` and `F.XA`. A prefix shared by both titles is ambiguous.
The importer keeps channel zero from every eighth sector (37.8 kHz, stereo,
4-bit ADPCM). Missing or unsupported pairs leave the usual fallback in place.

A LEV without an adjacent VRM is skipped. Tracks loaded from disc files
other than the BIGFILE are not found. When a patch
adds BIGFILE entries but nothing is recognized, the import reports unsupported
custom code instead of a generic empty result.

The main-menu track details screen can update metadata and music, toggle the
disabled marker, or delete the track directory. In the pause menu only the
enabled state can be changed. Records and ghosts are stored separately from the
track directory. Review and detail screens preview the selected music; changes
to metadata and music are persisted in `track.ini`.

The game queues custom LEV and VRM files through the normal level-loading
callbacks. Split-screen uses the imported 1P assets. Custom music is loaded
from optional SCA files with runtime SPU and sample compatibility checks; an
incompatible or missing bank falls back to game audio. Preview and minimap
loading are independent and optional.

XA music uses two raw files, `track.xa` for normal laps and `track-final.xa`
for the final lap. A complete pair takes precedence over an SCA bank.
Each sector retains its Form 2
subheader and occupies 2336 bytes. The mixer decodes one sector at a time
independently of voice playback. The final-lap tempo change selects the
second stream. Both streams loop and follow the music volume setting. At load
time the mixer measures up to ten seconds of the normal stream and reduces
both streams by the same amount if the RMS exceeds 3000 in signed 16-bit PCM.
