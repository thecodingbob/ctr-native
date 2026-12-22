#!/usr/bin/env bash
# Package the current Linux x86 build for release.

set -euo pipefail

# Resolve the version the way the build does: an explicit argument wins,
# otherwise the nearest release tag. Tag names carry a "v" that is not part of
# the version itself.
if [[ $# -ge 1 ]]; then
    VERSION="$1"
else
    VERSION="$(git describe --tags --match 'v[0-9]*' --abbrev=0 2>/dev/null || echo "0.0.0-dev")"
fi
VERSION="${VERSION#v}"

BUILD_DIR="${BUILD_DIR:-build}"
DIST_DIR="${DIST_DIR:-dist}"
PACKAGE_NAME="crash-team-racing-expanded-v-${VERSION//./-}-linux-x86"
BINARY_PATH="${BUILD_DIR}/crash_team_racing_expanded"

if [[ ! -x "${BINARY_PATH}" ]]; then
    echo "ERROR: missing executable: ${BINARY_PATH}" >&2
    echo "Run ./build.sh first." >&2
    exit 1
fi

STAGING="$(mktemp -d)"
trap 'rm -rf -- "$STAGING"' EXIT
PACKAGE_DIR="${STAGING}/${PACKAGE_NAME}"
mkdir -p "${DIST_DIR}"

cmake -DPLATFORM=linux "-DDESTINATION=$PACKAGE_DIR" -P cmake/PackageResources.cmake
cp "${BINARY_PATH}" "${PACKAGE_DIR}/"
install -m 644 packaging/ctr-expanded.desktop "${PACKAGE_DIR}/"
install -m 755 packaging/install-launcher.sh "${PACKAGE_DIR}/"

cat >"${PACKAGE_DIR}/README.txt" <<EOF
Crash Team Racing Expanded Linux x86 ${VERSION} build

Game assets are not included.

First launch:
Run ./crash_team_racing_expanded in a terminal in the extracted folder.
Press Enter at the console prompt and select your NTSC-U retail CTR BIN.
The game copies it to assets/ROMS/ with any same-name CUE next to it.
You can also put the BIN in assets/ROMS/ before launch. Any filename works.
Files directly under assets/ are ignored and are not migrated automatically.

If the disc ID matches but the checksum differs, press Enter to try loading
the image anyway. Any other input exits. Use Options > ROMs > Add to import
an optional PAL-EU BIN for additional voices and retail text.

Optional application menu shortcut:
Run ./install-launcher.sh from the extracted folder without sudo.
The shortcut opens a terminal for ROM prompts. Keep it open while playing.
Run the installer again after updating the game or moving the folder.
To uninstall the shortcut, remove the .desktop file printed by the script.

The disc image must be the common single-track raw PSX BIN layout:
MODE2/2352 sectors, with the data track starting at byte 0.
A cooked 2048-byte ISO does not preserve the XA/STR sector data needed for
audio and video playback.

Extracted asset override:

Extracted files are optional and mostly useful for development, modding, and
debugging. If present, they override files from the mounted NTSC-U disc.

assets/
  BIGFILE.BIG
  SOUNDS/KART.HWL
  TEST.STR
  XA/
    ENG.XNF
    ENG/EXTRA/S00.XA ... S05.XA
    ENG/GAME/S00.XA ... S20.XA
    MUSIC/S00.XA ... S01.XA

XA files must preserve CD-XA sector data. Use 2336-byte Mode2/Form2 sector data
or 2352-byte raw sectors. 2048-byte cooked XA extractions are not suitable.

Local Xdelta patch import works offline with the included x86-64 xdelta3.
See assets/tools/README.txt for details.

Linux requirements:
- x86_64 Linux capable of running 32-bit/i386 binaries
- 32-bit glibc 2.34 or newer
- 32-bit OpenGL/Mesa or vendor OpenGL driver
- OpenGL 3.3 capable GPU/driver
- 32-bit X11 or Wayland runtime libraries
- 32-bit ALSA/PulseAudio/PipeWire runtime libraries

If the game does not launch, run it from a terminal and include:
- distro/version
- GPU/driver
- terminal output
- output of: ldd ./crash_team_racing_expanded
EOF

chmod +x "${PACKAGE_DIR}/crash_team_racing_expanded"

tar -czf "${DIST_DIR}/${PACKAGE_NAME}.tar.gz" -C "$STAGING" "$PACKAGE_NAME"
(
    cd "${DIST_DIR}"
    sha256sum "${PACKAGE_NAME}.tar.gz" >"${PACKAGE_NAME}.tar.gz.sha256"
)

echo "Wrote ${DIST_DIR}/${PACKAGE_NAME}.tar.gz"
echo "Wrote ${DIST_DIR}/${PACKAGE_NAME}.tar.gz.sha256"
