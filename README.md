# uae3DSng

Work-in-progress port of [UAE4All2](https://github.com/rsn8887/uae4all2) (the Vita/Switch flavour of the
UAE-based Amiga emulator) to the Nintendo 3DS, built on the platform layer of
[uae3DS](https://github.com/badda71/uae3DS).

Tested on a New 3DS (floppy and WHDLoad games run at full speed). **Not tested on an Old 3DS**: it should install and start, but is expected to be much slower
(an estimate, never measured). See [PORTING.md](PORTING.md) for status, design, what was verified, known gaps and milestones.

Build (devkitARM + libctru + the portlibs below; on Windows use the devkitPro MSYS2 shell):

    pacman -S --needed 3ds-dev 3ds-sdl_image 3ds-sdl_gfx 3ds-libpng 3ds-zlib 3ds-libjpeg-turbo
    make release            # clean release build (-O3, link-time optimization; LTO=0 turns that off); builds UAE3DS_SDL first
    make release DIAG=1     # optimized, with the log file / crash dumps built in (for bug reports)
    # `make` alone is the dev build: -O0, diagnostics included. Run `make clean` when you switch.

`fatal error: SDL_rotozoom.h: No such file or directory` means `3ds-sdl_gfx` is missing. The `.cia` step at the end needs
`bannertool` and `makerom` in the PATH; the `.3dsx` is built before them.

## WHDLoad games (.lha)

*Memory and Disk Options → "WHDLoad Games (.lha)..."* installs a WHDLoad archive into **one Amiga disk image** on the SD card and starts it
(the image is mounted as a hard file, `WHDGame:`, a startup sequence runs the game's `.slave`). Tested on a New 3DS (installs in seconds, the game runs at 50 fps). Why an image and not a
folder of files: the first version extracted the archive into a folder, and on a real New 3DS that took 3 minutes for 639 files (3.8 MB) plus about a minute
to find the `.slave` and 6 more minutes of loading inside the emulator: every create/stat/open of a file on the 3DS SD card is slow once a folder holds hundreds of files.
One big file is written at full speed and opened once. On the SD card, under `3ds/uae3DSng/`:

* `whdload/C/WHDLoad` – the WHDLoad program. If you have none there, the copy built into the app (WHDLoad 20.1, `romfs/whdload`) is put there when you
  start a game; a file you put there yourself is never replaced (use it for another version; delete it to get the built-in one back).
  WHDLoad is © Bert Jahn, all rights reserved, see `romfs/whdload/WHDLoad-NOTICE.txt`.
* `kickstarts/` – your Kickstart ROMs as for floppies. The ones WHDLoad needs are copied to `whdload/Devs/Kickstarts` under their WHDLoad names at every start
  (`kick13.rom` → `kick34005.A500`, `kick31.rom` → `kick40068.A1200`, ...), together with any `.rtb`, `.pat` and `.key` files found there. A file that already has the WHDLoad name
  (`kick40068.A1200`) is used in preference to a generic name (`kick31.rom`, which may be another revision of 3.1: WHDLoad then says "invalid kickstart image"), and a copy that
  differs from the file in `kickstarts/` is replaced.
  The Kickstart relocation tables WHDLoad needs for those ROMs (`kick34005.A500.RTB` and friends, © Bert Jahn like WHDLoad, see `romfs/whdload/WHDLoad-NOTICE.txt`)
  are built into the app (`romfs/whdload/Kickstarts`) and copied to `whdload/Devs/Kickstarts` when missing; a table of your own in `kickstarts/` replaces the built-in one.
  The Kickstart ROMs themselves are not included, you have to supply them.
* WHDLoad games need the A1200 setup (Kickstart 3.1, 2 MB chip, 4 MB fast RAM, AGA): put `kick31.rom` into `kickstarts/`. Kickstart 1.2/1.3 (the A500 preset) does not mount the game disk, so when you start
  a game with such a setup, the settings are switched to the A1200 setup automatically (and you are told). A Kickstart from 2.0 on is left as you set it.
* A game lands in `whdload/<archive name>.hdf` (an OFS disk image, 2 MB + 3 % larger than the game so savegames fit) with a small `<archive name>.whd` next to it that
  names the `.slave`. Both files belong together; delete both to remove a game. The image is also a normal hard file: it can be opened with Amiga tools (volume `WHDGame`).
  Folders `whdload/<name>/` from the first version (games extracted into a folder) are no longer used: install the game again and delete the folder.
  Amiga file names are at most 30 characters long: a longer name inside an archive is shortened in the middle and keeps its extension
  (`FateGatesOfDawnUncensored.slave` → `FateGatesOfDawnUncensore.slave`).
* To uninstall a game, select it in the *WHDLoad Games* list and press **X** (asked first): its `.hdf` and its `.whd` are deleted.
  A game that is loaded in the running emulator cannot be deleted: start another game or eject the hard
  disk and reset first. Saved games inside the image go with it.
* **Favourites:** press **Y** on a game in the list to mark it (`*`) or unmark it; favourites are listed first. They are kept in `whdload/favorites.txt` (one game name per line).
* **Options:** many slaves have settings you give on the WHDLoad command line (`CUSTOM1=1`, `QUITKEY=$5D`, `NOCACHE`, ...). Press **L** on a game: the 3DS keyboard asks for
  them (empty = none); they are shown under the list and added to the command line after `PRELOAD` every time the game starts. They are stored per game as an
  `options=` line in `whdload/<name>.whd` (you can also edit that file) and survive installing the same archive again.
* Starting a game sets "HD Dir" to the `whdload` folder (boots from it) and hard file 0 to the game's image, ejects the floppies and resets. Your current
  CPU/chipset/memory/Kickstart settings are kept (except the automatic switch from Kickstart 1.x to the A1200 setup described above), so pick the machine the game
  needs before you start it. Hard file 0 is overwritten by this.

## New, empty hard drive

*Memory and Disk Options → "Create new HD file..."* makes a new, empty, **already formatted** hard drive on the SD card, so you do not have to partition or format anything on the Amiga.
Pick a **size** (10, 20, 50, 100, 200, 500 or 1000 MB) and the **volume name** (the 3DS keyboard asks; it is the name of the disk on the Amiga, e.g. `Work:`), then *Create*. The drive
is the file `3ds/uae3DSng/hdf/<volume name>.hdf` (a number is added to the file name if that file already exists: an existing drive is never overwritten) and goes into the first free
*HD File* line (when all four are used, into the one you selected last). Writing it takes a while on a big size (the SD card sets the speed): the progress screen has **B = cancel**,
and a cancelled or failed drive is deleted again. The SD card must have room for the whole file.

The drive is there after the next reset. *Boot HD* must not be *off* (*Dir* or *File1*), and like the WHDLoad games the drive needs Kickstart 2.0 or newer to be mounted (the A1200 setup).
It is an OFS volume, the same kind of image as the WHDLoad games, and can be used with any Amiga tool.

## Credits

* [UAE4All2](https://github.com/rsn8887/uae4all2) (rsn8887's Vita/Switch fork of Chui's UAE4All, GPL, see `COPYING.uae4all2`) is the emulator; the 68k core is FAME.
* [uae3DS](https://github.com/badda71/uae3DS) (badda71) provides the 3DS platform layer (`UAE3DS_SDL`, bottom screen, banner, icon).
* WHDLoad © Bert Jahn (all rights reserved, not covered by uae3DSng's licence) is built into the app and copied to the SD card, see `romfs/whdload/WHDLoad-NOTICE.txt`; the Kickstart relocation tables are his too.
* [Lhasa](https://github.com/fragglet/lhasa) © Simon Howard (ISC licence, `src/3ds/lhasa/COPYING.md`) reads the `.lha` archives.

The 3D model in the CIA banner is based on "Commodore Amiga 500 || Computer" by [dark_igorek](https://sketchfab.com/dark_igorek) on Sketchfab,
licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); it was converted and modified for use as a 3DS banner.
