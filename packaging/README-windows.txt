Crash Team Racing Expanded Windows x86 {{VERSION}} build

Game assets are not included.

First launch:
Run crash_team_racing_expanded.exe from the extracted folder.
Press Enter at the console prompt and select your NTSC-U retail CTR BIN.
The game copies it to assets/ROMS/ with any same-name CUE next to it.
You can also put the BIN in assets/ROMS/ before launch. Any filename works.
Files directly under assets/ are ignored and are not migrated automatically.

If the disc ID matches but the checksum differs, press Enter to try loading
the image anyway. Any other input exits. Use Options > ROMs > Add to import
an optional PAL-EU BIN for additional voices and retail text.

The disc image must be the common single-track raw PSX BIN layout:
MODE2/2352 sectors, with the data track starting at byte 0.
A cooked 2048-byte ISO does not preserve the XA/STR sector data needed for
audio and video playback.

Extracted asset override:

Extracted files are optional and mostly useful for development, modding, and
debugging. If present, they override files from the mounted NTSC-U disc.

Windows requirements:
- Windows x86 or x86_64
- OpenGL 3.3 capable GPU/driver

No MSYS2 install is required to run this release build.

Local patch import:
- Open Options > Custom Content > Import > Xdelta patch.
- The game reads BIGFILE entries directly. The standalone xdelta3 decoder
  is included in assets/tools for offline use. See assets/tools/README.txt.

The Vanilla and Expanded presets are in resources/presets. The game saves
your settings in config.ini and controls.ini next to the executable.
