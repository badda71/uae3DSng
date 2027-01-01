# uae3DSng – porting notes

Port of the Switch/Vita flavour of **UAE4All2** (`rsn8887/uae4all2`) to the Nintendo 3DS, reusing the
platform layer of **uae3DS** (`badda71/uae3DS`: SDL 1.2 fork for 3DS, bottom-screen UI).

> **Status: runs on a New 3DS (tested on hardware).** Boots to Kickstart, runs games from ADF at a steady
> 50 fps (including while loading), sound works (direct DSP output), menus and quit work. Not done yet:
> bottom-screen UI/keyboard (`uae3ds.cpp` and `autofire.cpp` of uae3DS were removed in the release clean-up, see git history), Old 3DS
> testing, real 3DS-specific menus, CIA/icon. Details of what was found on hardware are in the sections below
> and under [Verification](#verification).

## Provenance (git history is the changelog)

| commit | content |
|---|---|
| `75f98b6` | pristine `rsn8887/uae4all2 @ 44955a2`, `src/psp2` and `src/switch` removed |
| `d0a4c79` | pristine `badda71/uae3DS @ 8f1ddcf`: `UAE3DS_SDL`, `src/3ds`, `quirc`, `romfs`, `meta` |
| later | all uae3DSng changes |

`git diff 75f98b6 HEAD -- src ':!src/3ds' ':!src/quirc'` = every change made to the uae4all2 sources.

## Why this base, and why this layering

* The Switch build is `rsn8887/uae4all2`, not `lubomyr/uae4all2` (which has no Switch code and uses a
  Guichan GUI for which no 3DS library exists). rsn8887's build uses the plain-SDL "gp2x" text menu.
* uae4all2 is SDL **1.2**-style code (Switch only adds a thin SDL2 shim), which matches the
  `UAE3DS_SDL` fork one-to-one. `UAE3DS_SDL` is reused unchanged, as a sublibrary like in uae3DS.
* The core (FAME 68k core in C, custom chips, AGA/OCS/ECS, 68020, HDF, WHDLoad) is untouched. NEON
  (`USE_ARMNEON`, `USE_ARMV7`) stays undefined; the ARM11 has no NEON. `neon_helper.s` and the
  NetBSD `memcpy.s`/`memset.s` were not built (newlib's versions are used) and have been removed.

## Layers added for 3DS (`src/3ds`)

| file | role |
|---|---|
| `input3ds.h/.cpp` | `PAD_*` = libctru HID masks (replaces `psp2_input.h`); `input3ds_button/axis` = look-alikes of `SDL_JoystickGetButton/Axis` reading hid; `N3DS_PollEvent` = 3DS version of Vita's `PSP2_PollEvent` (synthesizes the key events the gp2x menus expect while `inside_menu`); `input3ds_init` unbinds the SDL driver's default hid→key mapping so buttons are not typed into the Amiga |
| `video3ds.h/.cpp` | `SDL_SetVideoModeScaling/Bilinear/Sync` (called by the Vita/Switch display code) on top of the fork's `N3DS_SetScalingDirect/N3DS_SetYOffset`. Converts the 960×544 destination rect to scale factors for the 400×240 top screen – **first approximation**, tune on hardware |
| `uibottom.h/.cpp` | bottom screen (from uae3DS): background, status bar (drive/power LEDs with track number or fps, message line) and the touch keyboard (slides in/out, sticky Shift/Ctrl/Alt/Amiga keys); touching outside the keyboard is a synaptics-style touchpad (move, tap = click, double-tap-and-drag). Drawn by the SDL fork's video thread via `SDL_RequestCall`. Differences to uae3DS: the touchscreen is read with `hidTouchRead` once per emulated frame (not via the driver's SDL mouse events, which scale with the SDL surface size), keys go to `record_key()` as Amiga key codes, mouse motion/left button go to `lastmx/lastmy/buttonstate`, the keyboard slide is time based (no worker thread). `gui_set_message()` (a no-op upstream) feeds the message line. Not ported yet: `uae3ds.cpp` (button→key mapping UI, QR/wifi helpers), `autofire.cpp`, turbo toggle |

Face buttons follow the physical position (as the Switch port does): A=circle(right), B=cross(bottom),
X=triangle(top), Y=square(left). In menus A=confirm, B=back (Nintendo layout; Vita default is reversed).

## Change inventory in the uae4all2 sources

* **Mechanical pass**: every `defined(__PSP2__) || defined(__SWITCH__)` (and negated forms) got
  `|| defined(__3DS__)` — 215 sites (no `sync/chmod/mmap/soundcard`, in-process zlib/minizip
  decompression instead of `system()`, `snprintf` temp names, 16-byte alignment, …).
  Reviewed in the core/system files; **not individually reviewed in the menu files**.
* **Reverted for 3DS** (Vita-only plumbing): `psp2shell` debug output, `SDL_PollEvent → PSP2_PollEvent`
  (now `N3DS_PollEvent`).
* `sysconfig.h`: includes `input3ds.h`+`video3ds.h` instead of `psp2_input.h`.
* `gui.cpp`: `gui_handle_events()` reads the pad through `JOY_BTN/JOY_AXIS/JOY_UPDATE` macros (hid on
  3DS, SDL joysticks elsewhere); `gui_init()` calls `input3ds_init()`.
* `od-joy.cpp`: `init/close_joystick()` – one built-in "joystick", no SDL handles.
* `sdlgfx.cpp`: SDL mouse events ignored on 3DS (the fork reports touches as *absolute* mouse events).
* `main.cpp`, `gp2x/gp2x.cpp`: `romfsInit()`, `osSetSpeedupEnable(true)`, `launchDir = sdmc:/3ds/uae3DSng`
  with `roms saves conf kickstarts thumbs tmp` created at start-up.
* `zfile.cpp`: minizip include for 3DS. `menu_display.cpp`/`menu_config.cpp`: Switch shader set
  (none / sharp-bilinear / bilinear / point) used for 3DS. `SDL_ttf.h` includes removed (nothing calls `TTF_*`).
* `Makefile`: explicit source list (dirs `src src/3ds src/gp2x src/gp2x/menu src/m68k
  src/m68k/fame`) with `EXCLUDE_FILES`; defines mirror rsn8887's Switch CMake minus SDL2/64-bit.
* `romfs/data/`: `window.bmp` (the tile of the window pattern) and `colors.txt` (menu colours), the only files of uae4all2's menu graphics that the 3DS menu loads. The text fonts and
  backgrounds of the other ports (`text*.bmp`, `background*.bmp`, 327 KB), the pristine copy `upstream-data/` and the code that loaded them were removed in the release clean-up (git history).

## Build

devkitARM + libctru, and `pacman -S 3ds-sdl_image 3ds-sdl_gfx 3ds-libpng 3ds-zlib` (+ libjpeg that
`3ds-sdl_image` pulls in). Then `make release` (builds `UAE3DS_SDL` first). Kickstarts go to
`sdmc:/3ds/uae3DSng/kickstarts/` as `kick12.rom kick13.rom kick20.rom kick31.rom kickcustom.rom`.
Three kinds of build (run `make clean` when switching): `make release` = the clean release (-O3, no diagnostics code), `make release DIAG=1` =
optimized with the diagnostics (log file, crash dumps, speed lines; for bug reports), `make` = the dev build (-O0 -ggdb, diagnostics included).
See "Release and diagnostics builds" below.

Release builds (with and without `DIAG=1`) use link-time optimization (`-flto`, Makefile `LTO`, default 1). The speed effect has not been
measured on the device; `make release LTO=0` builds without it for a comparison, and is also the first thing to try if a release build
misbehaves where the dev build does not (LTO can expose latent bugs, e.g. two files declaring the same symbol with different types; GCC
reports those as `-Wlto-type-mismatch` / `-Wodr` in the link step). The static library `UAE3DS_SDL` is built without it.

**Profile-guided optimization (experiment, off by default, effect not measured).** Two steps, `make clean` before each, same sources and
toolchain for both (a changed function loses its profile, `-Wcoverage-mismatch`, which is kept a warning; expected for the two quit
functions that write the profile in the training build):
1. `make release PGO=generate` (CI artifact `uae3DSng-pgo-train`, menu title "PGO training"): play the games in one session, then choose
   Quit in the menu. It writes `sdmc:/3ds/uae3DSng/uae3DSng.pgo` (`src/3ds/pgo3ds.cpp`) before shutting down and shows the result in a
   box. A second session overwrites the file. The build is slower.
2. `python3 tools/pgo_unpack.py uae3DSng.pgo` puts the `.gcda` files into `pgo/`; `make release PGO=use` optimizes with them (menu
   title with the version suffix `-PGO`). The profile in `pgo/` is committed, so CI builds this too (artifact `uae3DSng-pgo-use`).

There are no profile files on the device: the counters sit in their own section (`-fprofile-info-section`) and are serialised with
`__gcov_info_to_gcda`. `-fprofile-partial-training` keeps code that the training never ran optimized as usual rather than for size.
Value profiling is off (`-fno-profile-values`): the first training build crashed on the New 3DS with a data abort on the drawing thread.
The dump shows an access through the hardware thread pointer register: devkitARM's `libgcov` is not built with `-mtp=soft`, and its
indirect-call profiler keeps thread-local data (identified from the code and arguments at the crash address, not from symbols).

## Verification

**CI build (GitHub Actions, `.github/workflows/build.yml`)**: `devkitpro/devkitarm` container
(devkitARM r68 / GCC 16.1, libctru 2.7.1), `make release` and `make release DIAG=1` (two jobs). All sources compile, `UAE3DS_SDL` builds,
`uae3DSng.elf` links and `uae3DSng.3dsx` is produced (with romfs). The `.cia`/`.3ds` steps fail in CI only
because `bannertool` and `makerom` are not in the image. Build outputs are uploaded as the
`uae3DSng-release` and `uae3DSng-diagnostics` artifacts of each run. First real-toolchain findings were fixed in-tree:
`<sys/mman.h>` does not exist in newlib (`menu_load.cpp`), and an unused `-DGCCCONSTFUNC="..."` define broke
devkitPro's C rule through shell quoting (removed).

Before CI existed (kept for reference; the helper `tools/hostcheck/` of the second item was a sandbox tool with host include paths hard-coded and was removed in the release clean-up, it is in git history):

1. `make -n` against a stub devkitARM: the Makefile selects 52 C++ + 2 C files, excludes the intended
   ones, and passes the ARM11 flags and all defines. Real flags/rules of `3ds_rules` were not exercised.
2. `tools/hostcheck/check.sh` (removed, see above): clang **syntax-only** pass, 32-bit target, against the **real libctru
   headers** (clone of `devkitPro/libctru`, HEAD 2026-11-14) and `UAE3DS_SDL` SDL 1.2 headers.
   All 52 C++ and 2 C files pass. Limits: glibc instead of newlib headers (stubbed where they differ),
   no `SDL_image/SDL_rotozoom` real headers (small stubs), no code generation, no linking.

**Not verified:** running (boot, video, audio, input, UI), performance, memory use, any behaviour.
Runtime risks I already know of are listed below; expect more once it runs on hardware.

## Audio, timing, shutdown (found on hardware)

* **Audio** (`src/3ds/sound3ds.cpp`, replaces upstream's `sound_sdl_new.cpp`, which was removed): upstream paces the emulator by
  blocking it on a semaphore until the SDL audio callback consumed a buffer. On 3DS the SDL audio thread never
  reached the callback (log: `callbacks=0` while the DSP's frame callback kept running), so the emulator
  froze after Reset and Quit hung joining that thread. The 3DS build now drives the DSP (ndsp) directly:
  samples are written into linear-memory slots and finished slots are queued on DSP channel 0 from
  `finish_sound_buffer()`; nothing ever waits (too far behind = drop a buffer, underrun = brief silence).
  The log has `audio[...]` lines with the slot states (0 free, 1 queued, 2 playing, 3 done) and ndsp state.
  Root cause of the SDL path not working is not known (uae3DS uses the same driver successfully).
* **Speed**: with audio no longer pacing the emulator, `sdlgfx.cpp` uses a real frame limiter on 3DS (sleep until
  `next_synctime`, clamped to 2 frames). Upstream only slept when more than a whole frame ahead, which assumes
  audio pacing and made the game run too fast once audio was off.
  Upstream also restarts the schedule from "now" whenever a frame ends >15 ms late, so every slow frame (SD read,
  heavy scene) permanently loses time. Hardware log showed windows at 32-44 fps although the average emulation
  cost was well under 20 ms/frame; the 3DS limiter now catches up through up to 4 frames of lateness.
  The `speed:` log line reports fps, limiter slack, worst frame, frames >35 ms and time spent reading the ADF.
  Hardware log of that build: while loading, ~1000 ADF reads per 5 s took ~2.5 ms each (an fseek+fread of one 512-byte
  sector on the SD card) = half of all wall time, with frames up to 180 ms. `zfile.cpp` therefore keeps the whole
  floppy image (<= 2 MB) in RAM on 3DS; writes still go through to the file.
* **Hard disks**: hardfiles mount through the WinUAE boot ROM (`filesys_bootrom.cpp`, `#include`d by `filesys.cpp`). The
  boot code looks the volume's DosType up in `FileSystem.resource`, which only exists from Kickstart 2.0 on, so an
  FFS-formatted HDF is not mounted under Kickstart 1.3 (hardware log: the filesys traps all run, no drive appears).
  `filesys_dev_bootfilesys` now logs `hardfile unit N: DosType ...` and whether a handler was found.
  Crash diagnostics: the first illegal instruction that is not the Kickstart's MOVEC probe dumps registers, stack, vectors,
  the last 24 native traps and the last 16 hardfile requests to the log (illegal-instruction lines are throttled, a runaway CPU
  produced 5000 synced log writes). `uaehf.device` now returns `IOERR_BADLENGTH/BADADDRESS` for bad requests instead of
  silently "succeeding", and no longer rejects odd data pointers (the copy is byte-wise).
  `crashdiag_frame()` (once per frame) logs exec's version/free memory once, appends Amiga free chip/other memory to every `speed:` line,
  and reports the frame in which ExecBase/the exception vectors get overwritten (hardware log: 1 MB chip-only machine, Format on a 25 MB
  HDF, then low memory trashed and the CPU ran off into the rtarea strings).
  (The CI step that resolved crash addresses from `tools/crashaddrs.txt` was removed in the release clean-up; `arm-none-eabi-addr2line -e uae3DSng.elf <addr>` does the same by hand.) Lesson: diagnostics must read Amiga memory through FAME's map
  (`m68k_fetch`), not `get_long()`: `kickmem_lget()` does not mask and crashed the host while the ROM overlay was mapped at 0.
  **SDL fork leak (fixed):** every `SDL_SetVideoMode()` in `UAE3DS_SDL/src/video/n3ds/SDL_n3dsvideo.c` allocated the spritesheet texture
  (`C3D_TexInit`, linear memory: 1 MB for the 1024x512 menu mode) plus a semaphore and an event without freeing the previous ones. The menu
  switches modes 3x per round trip, so after ~33 calls the 26 MB of linear memory was gone, the texture pointer was NULL, the transfer went to
  address 0 and the top screen went black with a frozen emulator (hardware log: 11 mode switches at start/selection + 9 menu trips).
  The log now shows `linear free N KB` on every `init_text`/`update_display`/`speed:` line; it must stay flat across menu trips.
  `TRAP: exter_int_helper` (~100/s with a HD mounted) is no longer logged: each log line is a synced SD write and it cost 10-20 fps.
  **Low-memory write watch:** the 1 MB-chip freeze is not RAM exhaustion (hardware log: 695 KB chip free at the moment of the crash). exec's
  vectors and ExecBase pointer were overwritten by the first block of an executable (`000003f3 00000000 00000005 ...` = HUNK_HEADER at
  address 0), i.e. something copied file data to address 0 (a Read() into a NULL buffer?) a frame before the CPU ran off. FAME reaches chip RAM
  through direct page pointers, so `map_zone()` installs *write-only* handlers (`famec_SetWriteHandlers`) on the page(s) mapping chip offset 0;
  every write to chip offset 0..7 (and to the mirror above the real chip RAM, e.g. 0x100000.. with 1 MB) logs a short `lowwrite:` line, and
  the first few hits from different PCs that are in user mode (or >300 frames after the reset) get a full dump: registers, ThisTask name
  and CLI command name, exec free chunks, DosPacket candidates (ACTION_READ arg2 = buffer), stack and the native trap/hardfile history.
  Reads/fetches stay direct, so the cost is small. First version armed itself on stale exec data left from the previous Kickstart and
  spent its log budget on boot writes (Kickstart's chip-size test writes 0xF2D4B689 to 0x100000 and checks address 0; exec sets the ExecBase
  pointer) - hence the supervisor/300-frame rule. If the frame check reports a trash but the watch saw no later hit, it was not the CPU
  (DMA or native code). Hardware result so far: the A1200 profile (2 MB chip + 8 MB fast, AGA) completes the same install, the A500 profile
  (1 MB chip only, ECS) trashes address 0 at the same point every time (identical registers) - the speed line now shows the largest free
  chip chunk to judge the failed-allocation theory (an installer using a NULL from AllocMem would do exactly this on a real machine too).
  **Root cause of the A500-profile freeze (hardware log, 2nd watch build):** the hit was the `DF1:` handler process running its ROM copy loop
  for an `ACTION_READ` packet with `arg2 = 0` (buffer) and `arg3 = 290000` (length) - a program asked DOS to read 290000 bytes into address 0,
  i.e. it used the NULL result of a failed allocation (largest free chip chunk was 696 KB, so the request must have wanted something the
  machine lacks - most likely MEMF_FAST; the A1200 profile has 8 MB fast RAM and works). A real A500 without fast RAM would trash its vectors the
  same way. To confirm, `filesys.cpp` wraps exec's AllocMem (-198) and AllocVec (-684) with guest stubs in the rtarea (`alloctrace_*`,
  patched into the jump table by `filesys_diagentry` on every boot) and logs every failed or >=150000-byte request: size, flags, result,
  caller, running task and CLI command. The lowwrite dump also names the task that sent a DosPacket (reply port -> mp_SigTask).
  **Confirmed (3rd hardware log):** `AllocMem: size 296960 flags 00010005 FAST CLEAR -> 00000000 *** FAILED ***, task 'Install'` ~6 s before the
  trash, and the DosPacket's sender is the same task: the installer asks for 290 KB of *fast* RAM, gets NULL on the chip-only A500 profile and
  passes it to Read(). Not an emulator bug - a real A500 without fast/slow RAM crashes the same way; with fast or slow RAM (slow RAM counts as
  fast for AllocMem) or the A1200 profile it works. UX: when the vector table gets trashed the emulator now shows a **Guru Meditation** banner on the *main* screen (src/3ds/guru.cpp: black box, flashing
  red border, red 8x8-font text, integer-scaled to the screen width; drawn over the picture right before each flip, so nothing in the emulated machine is touched).
  A click of the left mouse button reboots the Amiga, like a dead-end alert. The alert number is synthetic - `8000_0004` (CPU exception 4, illegal
  instruction), the real machine's exact exception is unknowable - and the second number is the address of the task that was running at the last good
  frame, so it can be matched against the log. The log also names the last failed allocation (`lowmem: last failed allocation: 290K by 'Install'`).
  Deliberately no bottom-screen message: a real Amiga shows nothing there, and a program that handles a failed AllocMem gracefully must not look like a crash.
  The write watch ignores writes that do not change anything (the ROM's `CLR.L 0` at boot) and goes quiet after the trash. Also: the `chipmem_*` bank accessors
  always mask now (they only did with `SAFE_MEMORY_ACCESS`, so native accesses to the mirror at 0x100000..0x1FFFFF of a 1 MB machine ran
  past the host buffer).
* **Menus**: every file that polls events in the menus must use `N3DS_PollEvent` (via `#define SDL_PollEvent`), otherwise
  no button reaches it. `menu_memory_disk.cpp` and `menu_fileinfo.cpp` were missing it (Memory/Disk menu froze).
* **Quit**: `app_exiting` is set before `SDL_Quit()` so the audio thread's `WaitAudio()` returns.
* `Illegal instruction: 4e7b at 00fc0564` in the log is Kickstart 1.3 probing for a 68010 (MOVEC) - expected.
* Debug log (diagnostics builds only, see "Release and diagnostics builds"): `sdmc:/3ds/uae3DSng/uae3DSng.log` (+ `stdout.log`), flushed per line; `write_log()` maps to it.

## Menu, display, status line (hardware feedback, round 3)

* **Menu = 400x240, 1:1.** It used to be an 854x480 surface (the Vita's), pixel-doubled in software by `SDL_SoftStretch`, uploaded as a
  1024x512 texture and scaled down to ~0.42x/0.44x by the GPU. Now `menu_screen_width/height` = 400x240, `MENU_ZOOM` = 1 (the 427x240
  `text_screen` of the Vita becomes 400x240 and is blitted, not stretched) and the driver shows it unscaled (`video3ds_set_native`, same as
  uae3DS's menu). Nothing of the menu can be cut off any more.
* **Select -> menu took 2-3 s.** The log showed `init_text: SetVideoMode(854,480)` twice, 3.0 s apart: `goMenu()` and `run_mainMenu()` both call
  `init_text()`, and each call ran 10x `FillRect+SDL_Flip` (a Vita flip-chain clean-up) on whatever surface was up, then freed the surface and
  called `SDL_SetVideoMode` again (the driver rebuilds its render targets and video thread every time). Now: `init_text()` does nothing when the
  menu mode is already up, one clearing flip instead of 10 (4 in `update_display()`), and the surface is 6x smaller.
* **Blitter "Improved" had no effect.** Not wired wrong, but only applied at an Amiga reset: `currprefs.immediate_blits` is copied from
  `changed_prefs` in `customreset()` only, and the blitter checks `currprefs.immediate_blits` *before* `blitter_in_partial_mode`, so with
  "Immediate" active (the A500/A1200 preset default) choosing "Improved" did nothing until a reset. `UpdateChipsetSettings()` now sets
  `blitter_partial_wanted` + `changed_prefs.immediate_blits` and calls `blitter_sync_mode()`, which applies both as soon as no blit is in flight
  (else `hsync_handler` retries); the log shows `blitter: improved mode`. The emulation code itself is unchanged from upstream.
* **File dialogs.** 3DS L = `SDLK_RSHIFT` = page-up in the lists; in the HD-directory dialog it now selects the directory (SELECT still does).
  Button names follow the physical positions (`input3ds.h`: Square=Y, Triangle=X, Cross=B, Circle=A) like the Switch port: titles say "X = Info",
  the Controls / Autofire entries say Y/X/B/A.
* **Status line.** The emulator's own status line (idle %, power LED + fps, HD LED, one LED + track per drive) is no longer drawn into the top
  screen (`#ifndef __3DS__` in `drawing.cpp`); `uibottom.cpp` draws the same on the bottom screen when the "Status Line" option is on (default on
  for the 3DS). Messages ("Saved", ...) cover the whole bar for their duration.
* **Round 4.** (a) Savestate thumbnails were sized for the Vita's 2x menu surface (`132*2` px high, centred at `2*(y+66)`); `SS_ZOOM` is 1 on the
  3DS now. (b) The "Menu Background" option is gone; the menu always uses uae3DS's `romfs:/bg_top.png` (400x240, loaded with `IMG_Load`, no
  tiled/moving variant). The bottom screen already used uae3DS's `bg_bot.png` + `kbd1/kbd2.png`, with no option. (c) The "Status Line" option is gone: the
  bottom-screen status bar is always on (the config key `showstatus` is still read/written for compatibility but ignored). (d) File dialogs: the
  Vita pseudo root (`/` listing `ux0:`/`uma0:`) is not used on the 3DS; `menuLoadLoop()` replaces any directory that does not start with `sdmc:`
  (an old `adfdir.conf` containing `/`, `ux0:/...`) by `sdmc:/`, `..` never leaves `sdmc:/` ("sdmc:" without the slash is relative to the
  device's cwd), a vanished directory falls back to `sdmc:/`, and the HD-dir path no longer becomes `sdmc://name`.
* **Round 5.** (a) Savestate menu: the screenshot (PNG, up to 640x240) was decoded + scaled with SDL_gfx on *every* left/right key repeat and
  drawn as a 32 bit RGBA surface (alpha blit per frame). Now the picture is only decoded once the cursor has rested on a slot for 140 ms,
  shrunk with an area-average loop into a 16 bit display-format surface (plain copy when drawing); the timings go to the log
  (`savestate thumbnail: decode .. ms, shrink .. ms`). (b) The top-screen virtual keyboard is gone: `src/vkbd`, the 48 `vkbd*.bmp`,
  `USE_UAE4ALL_VKBD` and everything under it (Start no longer opens it), the "Keyb. Lang./Style" options. `vkbdlanguage=`/`vkbdstyle=` stay in
  the config file as unused keys because the file is read positionally. (c) Menus use uae3DS's 8x8 font (`romfs:/8x8font.bmp`, glyph `(c-32)`
  at `(c&15)*8,(c>>4)*8`, white on black = colour key): cells are `MENU_CW` = 8 px wide, text lines were 7 px apart (`MENU_RH`, 6 px since round 9) (glyph rows 0-6, row 7 only
  descenders), `MENU_X0` centres a 44-column grid, the file dialog is 48 columns wide. The "Menu Font" option and `text*.bmp` are unused on
  the 3DS. (d) Blur: the Vita->3DS mapping of the requested picture rectangle was proportional to 960x544, which gave 0.94 x 1.0 for the default 320x240
  picture and so GPU_LINEAR. `SDL_SetVideoModeScaling` now maps by *aspect only*: Shader "1:1" = scale 1 (hires: 0.5 x 1, exactly 2:1),
  Shader "Fit height" = uniform `240 / lines`; scales within 0.5 % of 1 snap to 1, and the driver selects GPU_NEAREST unless the scale is
  really different from 1 (tolerance 0.001). BILINEAR/POINT were removed from the 3DS shader list (a saved 2/3 becomes 1).
* **Round 6 (menu look).** The menu font is black (the font bitmap's two palette entries are swapped at load, white is the colour key) on the light grey
  window pattern; the title is black on the frame. The frame/shadow colours are constant (`menu_win1_color`/`menu_win0_color` in `romfs/data/colors.txt`;
  the code that made them pulse, `update_window_color()`, was removed in the release clean-up). On the 3DS `text_screen` is a transparent *layer* (colour key magenta,
  software surface): `text_draw_background()` clears it and forgets the window, the first `text_draw_window()` of a screen only records x/y/width/title,
  and `text_flip()` (-> `menu_compose()`) draws background, then the window with the height of the text that was written (`write_text*()`/bars call
  `text_force_extent()`), centered horizontally and vertically (dx/dy), then the layer at (dx, dy). A second `text_draw_window()` in the same screen (message
  box) is drawn into the layer unchanged. The file dialog forces its nominal height (`text_force_extent`), the savestate thumbnail is drawn after the
  layer at `y + dy`.
* **Round 7 (speed while the Amiga uses files).** The log from the round-6 build showed 2,583 `TRAP: filesys_handler` lines: one per DOS packet of the
  directory file system (thousands while a game loads). Every `write_log()` was `fflush` + `fsync`, and an `fsync` on the SD card takes 10..90 ms: the
  frames in which the Amiga accessed files ran at 28..47 fps with 130..430 ms hitches, frames without file access were fine (49.6 fps, worst frame 20 ms,
  spare time the same as in the pre-round-3 builds). Changes: (1) `autoconf.cpp` logs each trap only its first 3 times; (2) `log3ds` has a lazy mode:
  while frames are emulated, lines are written but not synced, and `log3ds_tick()` (called per frame from `flush_block`) syncs at most every 2 s, only when
  the limiter has >= 6 ms of idle time to hide it in (the limiter's 4-frame catch-up covers the rest; forced after 10 s). `init_text()` (menu) and
  `do_leave_program()` switch back to sync-every-line, so start-up, menu and shutdown breadcrumbs stay crash-safe. (3) Savestate thumbnails are read with
  one `read()` into memory and decoded with `IMG_Load_RW`: libpng's many small stdio reads cost several ms each on uncached SD sectors (1.8 s for a slot
  that was not in the OS cache, 0.15 s for a fresh one). New diagnostics: the `speed:` line has `flip avg/max` (time in `SDL_Flip` per frame), the log has
  one `menu:` line per menu visit (average/maximum time of a menu pass, of which compose and `SDL_Flip`), and the thumbnail line shows the file size.
* **Round 8 (A500 vs. A1200: why the emulated Amiga is faster, and what it costs the 3DS).** The user noticed that choosing A1200 instead of A500 makes a
  big difference to how fast the emulated Amiga is. That comes from the menu's *Preset System Setup*, not from the port: `setSystem()` (menu_main.cpp) sets
  A500 = 1 MB chip, Kickstart 1.x, OCS/ECS, 68000, **CPU speed 7 MHz**; A1200 = 2 MB chip, 8 MB fast, Kickstart 3.x, **AGA**, 68020 flag, **CPU speed
  14 MHz**. The FAME core is 68000-only and the "CPU speed" setting only multiplies the cycles it gets per emulated time slice (`famec.cpp`:
  `io_cycle_counter = cycles << mainMenu_CPU_speed`), so A1200 executes twice as many instructions per frame, plus it has fast RAM. The price is host time
  (spare time of the frame limiter in the 3DS logs): idle Workbench 64 % spare on A500, 55 % on A1200; the CPU-bound `Num` program ran with 13..15 % spare at
  a steady 50 fps on A1200 (the A500 run is not comparable: its 1.1 MB allocation failed, so it did less work). For the next log the `speed:` line starts
  with the model (`[AGA, cpu 14 MHz]`) and splits the busy time of an average frame into `emu` (emulated CPU + chipset + sound + disk), `draw`
  (`finish_drawing_frame`: bitplanes to screen, average and max) and `flip`; the `config:` line shows the CPU speed. That shows how much headroom is left, e.g.
  whether *Misc > CPU Speed = 28 MHz* could hold 50 fps for CPU-heavy programs, and whether `draw` (C line conversion, no NEON on ARM11) matters at all.
* **Round 9 (menu tweaks).** (1) Text rows are `MENU_RH` = 6 px apart instead of 7 (menu.h; all row arithmetic in menu.cpp, the file dialog's window extent and
  the savestate thumbnail position use it). Menu items are two rows apart, so they are 12 px apart instead of 14; the highlight bars of `write_text_inv()` are now
  `2*MENU_RH-2` = 10 px high (was 12) so that the bars of neighbouring items keep their 2 px gap, popup windows (`h*8` units of the old 7 px rows) are scaled by
  6/7. Two text rows directly below each other would now overlap by one pixel row (glyph rows 0-6); the menus only put text on every second row. (2) Text that
  would run over the right edge of the window it is written into is cut one column before the frame (`fit_text()` in `write_text()`/`write_text_inv()`,
  using the columns of the last `text_draw_window()`; it matters for long file names in the DF0..DF3 lines and the hard-file lines). (3) The file dialog no
  longer lists `..` in `sdmc:/` (it only led back to the same directory); an empty root keeps one `..` entry so that the list is never empty.
* **Round 10 (CIA metadata, banner, banner audio).** CIA metadata: product code `CTR-P-UANG`, unique ID `0x049645` (the old `0x049644` may collide with an installed
  uae3DS), publisher `badda71`, long description "Amiga 500/1200 emulator for the New 3DS (based on uae4all2 and uae3DS)". `meta/banner.cgfx` (spinning 3D banner, the
  HOME menu does the rotating; `BANNER_IMAGE` in the Makefile, bannertool gets `-ci` for a `.cgfx`) and `meta/audio.wav` (2.4 s, 44.1 kHz stereo 16-bit) are supplied
  by badda71; the banner model is credited in README.md. `meta/banner.png` is no longer used by the build. **The banner has not been seen on hardware yet.**
* **Round 11 (default mouse buttons).** Without custom controls, L = left mouse button and R = right mouse button (they were swapped, a Vita convention); the New 3DS
  ZL button is a second right mouse button (`triggerL2`/`triggerR2` are now polled on the 3DS too; both read 0 on an Old 3DS). The default of custom preset 1 follows
  the same convention (`menu_config.cpp`). Saved configs keep their stored mapping. (ZL/ZR in the custom controls menu: see "ZL / ZR" below.)
* **Round 12 (Control Config legend).** The line under More Options -> Control Config 1..4 fell through to the Pandora text on the 3DS ("A=Autofire X=Fire Y=Space B=2nd"),
  while the buttons really follow the physical positions (Y=Autofire B=Fire X=Space A=2nd, as on the Switch). Only the legend was wrong; `set_joyConf()` and the button polling were right.
* **Round 12 (menu title).** The main menu window was titled "UAE4All Pandora" on the 3DS (it had no branch of its own in `menu_main.cpp`). It now reads "uae3DSng <version>",
  taken from `VERSION3DS`, i.e. the `VERSION_MAJOR/MINOR/MICRO` in the Makefile (micro is shown only if non-zero).
* **Round 12 (display redesign).** The 400x240 top screen made Preset Width/Height, Displayed Lines, Vertical Position and Shader pointless, so they are gone from
  the Display menu (3DS only; the Vita/Switch code is untouched). The emulator now always renders the whole PAL window, 320x256 lores (`moveY` 18 = Amiga line 44
  .. 299; *changed in Round 18: 320x286, lines 26..311, `moveY` 0*; `video3ds_fix_window()` forces the old preset/lines/width variables to that, also after loading a config), and the GPU places it (`src/3ds/video3ds.cpp`,
  `video3ds_apply_display()` -> `N3DS_SetScalingDirect`/`N3DS_SetYOffset`, so a change is instant and costs no re-render). *Mode*: **1:1** (default; sharp, the
  middle 240 of the 256 lines are visible), **Fit height** (256 lines = 94 %), **Fit width** (125 %, 192 lines visible), **Custom** (*Zoom* 50..200 %, 100 % = 1:1,
  *Vertical Pan* in screen pixels, 0 = centered, positive = picture lower, limited so that the picture's edge stays on the screen; always centered horizontally).
  Only exactly 100 % is drawn with GPU_NEAREST, everything else smooth. **Start + DPad** adjusts it while playing: left/right = zoom in **1 %** steps, up/down =
  pan 1 px, with auto-repeat that speeds up (nothing for 0.4 s, 12/s, from 1 s 25/s, from 2 s once per frame); a short readout ("Zoom 105%   Pan -3") goes to the
  status bar of the bottom screen; the DPad/circle pad do not reach the game while Start is held. The first adjustment from another mode switches to Custom
  at the zoom that was on the screen (menu and gesture alike). The old Start+R+DPad (vertical position / quick-switch resolutions) is gone on the 3DS; Start+L
  (custom control set) is unchanged. Nothing in the port bound Start to Reset. Config file: three new lines `displaymode=`, `zoom=`, `vpan=` at the end (older
  files do not have them: 1:1, except an old fit-height file with >= 250 lines becomes Fit height); the old positional keys (`shader`, `presetModeId`, `moveX/Y`,
  `displayedLines`, `screenWidth`, `cutLeft/Right`) stay in the file but their values are ignored. The Guru banner is drawn on the first *visible* line
  (`video3ds_visible_top()`); savestate thumbnails are the whole render window (320x286 since Round 18). Not reachable any more: lines outside the render window, hires. Also fixed:
  the "Frameskip" label of the Display menu sat on top of the digits.
* **Round 13 (Guru false positive, menu spacing).** A trackloader game (Shadow of the Beast, hardware log 13:02) "crashed" after minutes of play: the **Guru Meditation**
  banner appeared and the game's fire button (left mouse button) rebooted the Amiga. The game was alive all the time (50 fps, still loading from disk behind the
  banner): it takes over the machine and writes its own data over the exception vectors 08..10 (the same three words `0005164c 00059770 0000190c` on the A500 and A1200 profiles,
  the level-3 vector at 0x6c points to its own handler), which `crashdiag_frame()` took for trashed exec structures. The 8-byte write watch cannot see those
  writes (hence "3 writes" in the log). Now the trash is only logged (as before); the banner needs the *runaway signature* as well: >= 20 illegal-instruction exceptions
  within a window of 50 frames (a runaway CPU with garbage vectors raises thousands, a game that took over raises none). The genuine case (Install reading into a NULL
  buffer, ExecBase pointer -> 0) still shows the banner a frame or two after the trash. The log line `lowmem: N illegal instructions in this window of 50 frames;
  Guru Meditation banner shown / only if it floods` tells which case a log is. Also: the "(in game: Start + DPad = zoom / pan)" hint of the Display menu sits on the
  same 2-row grid as the other items now (it was one row below "Vertical Pan").
* **Round 14 (Shadow of the Beast, second hardware log).** The banner after a real runaway (A1200 profile, `Beast I (a).adf`: `jsr $500.w` into garbage, 126 illegal
  instructions in a second) is correct, but the machine used to run on behind it (garbage interrupts, noise, `DSKDAT written` - a runaway CPU could even write to the
  ADF). The banner now **halts the machine** like a dead-end alert: CPU in STOP with the interrupt mask at 7 (re-applied every frame), audio DMA off; a click still
  reboots. The per-run `config:` line now prints the model of *this* run (`cpu_level N (core was M)`; the old `cpu` value was the previous run's model, which looked
  like a lagging core but is not: `uae4all_reset()` switches the jump table right after the line) and a new `config: DF0 '...' DF1 '...'` line, and every disk
  insertion logs `disk: DFn '<file>' inserted, <size> bytes` (an ADF is 901120 bytes), so a log can be matched to the disks without guessing. What the log shows
  about the game: Disk1 (then Disk2 swapped in through the menu) runs for minutes in the A500 profile; in the A1200 profile it hooks different vectors (it goes the
  OS-friendly way: level-3 vector stays on the ROM handler) and is much more fragile - an old trackloader written for Kickstart 1.x.
* **Round 15 (hang snapshot).** Three of the four Shadow of the Beast combinations do not crash but *hang* (static picture, no disk reads), and the log cannot
  say where the CPU waits. Opening the menu during a game now writes a `snapshot:` block to the log (`crashdiag_snapshot()`, `m68k_intrf.cpp`; it is called from
  `goMenu()` only, so it costs nothing during play): PC/SR/USP and the code words at the PC, D0-D7/A0-A7, the top of the stack, the level 1-7 interrupt vectors,
  the PC at the end of each of the last 32 frames (a busy-wait loop shows up as the same few addresses), `dumpcustom()` (DMACON/INTENA/INTREQ/COP/DIW/DDF) and
  `DISK_dump_state()` (disk DMA state, DSKLEN/DSKPT/DSKSYNC, per drive: cylinder, motor, ready, track position). To use it: let the game hang, press the menu button,
  leave again, send the log.
* **Round 16 (snapshot v2: tasks, code, disk events).** A simulation of the Shadow of the Beast (a) hardware loader (a small 68000 interpreter plus a model of the
  CIA/Paula floppy registers, run offline against the ADF) shows that the disk itself is fine: the loader reads the first file (track 40, then 39..24) and the cruncher
  produces valid code at `$500`. So the A1200 failure (`jsr $500` into stale RAM) and the A500 hang have to come from the emulator or from the timing of the profile.
  The loader waits for `DSKBLK` with a loop of `$186a0` iterations (about 0.6 s on a 7 MHz 68000, about 0.3 s at the "14 MHz" setting of the A1200 profile; a track read
  needs ~0.21 s, so the margin shrinks to ~0.1 s: a suspect, not proven). `crashdiag_snapshot()` therefore also writes: the PC windows (128 bytes of code around each of the PCs of the
  last frames, so a Kickstart loop can be read from the log), 24 bytes at each address register (BCPL strings), 24 stack longs, ExecBase counters, ThisTask and the
  ready/wait lists (name, state, CLI command, signals), and the last 192 disk events from a ring in `disk.cpp` (`T` track decoded, `P` head step, `M` motor, `D`/`W`
  DMA start with length, pointer and sync word, `F` DMA finished, `A` DMA stopped by the program with N words left) with counters since the reset.
* **Round 17 (snapshot v3).** Results of the Round 16 build: (1) A1200 at 14 MHz: the first file load of the Beast crack fails, at 7 MHz it works (the loader's
  `DSKBLK` timeout of `$186a0` loop iterations is tuned to a 7 MHz 68000), so the emulated timing is right and the crack is not A1200-safe at 14 MHz. (2) A500 hang:
  the snapshot shows the Initial CLI running with `Forbid()` active (TDNestCnt 0) while two ready `File System` processes wait for the CPU, and the code is a walk
  over a linked list whose nodes have their BCPL name at +40 (`DevInfo`/`DeviceList`), comparing names with capitalisation: a cycle in the DOS device list would
  explain it. The snapshot now walks `DosInfo->di_DevInfo` (nodes, types, names, `CYCLE` detection), prints the DOS packets waiting in the ports of the processes and
  the strings in the BCPL frame. (3) A1200 at 7 MHz crashes during the game with alert `$80000006` (CHK exception); `crashdiag_exception()` now logs the first 12
  bus/address error, divide-by-zero, CHK and TRAPV exceptions per run with PC, the code around it, registers and stack.
* **Round 18 (Monkey Island 2 cut at the top).** MI2 starts its picture at line 33 on some screens (`DIWSTRT` vertical start `$21`; the logs of the other games show
  line 29), the render window of Round 12 started at line 44, so the top 11 lines were never drawn: neither the pan nor Fit height could show them. The window is now
  the whole area the core can draw, 320x286 = Amiga lines 26..311 (`DISPLAY_WIN_H` 286 = `GFXVIDINFO_HEIGHT`, `moveY` 0, so the first line is `minfirstline`; NTSC starts at 21).
  Costs: the game surface is 320x286 (the SDL driver rounds the texture to 512x512 instead of 512x256: +256 KB linear memory, the per-frame texture conversion
  covers twice the area, about +0.1 ms) and drawing 12 % more lines (about +0.07 ms of the ~20 ms a frame of a 14 MHz AGA game takes). **Fit height** now shows all
  286 lines (84 %, was 94 % of 256); a game that stays inside the standard screen can use Custom with ~94 % and pan instead. **1:1** still shows the same 240 lines by default
  (Amiga lines 52..291: *pan 0 is centered on the middle of the standard PAL screen*, `DISPLAY_CENTER_SHIFT` 3 lines below the middle of the area, so existing games look as
  before), and the pan now reaches from the picture's top edge (line 26) at the top of the screen (+26 at 1:1) to its bottom edge (-20). Savestate thumbnails get the new
  aspect (320:286). Old config files keep working (`vpan` 0 is the same position as before). Not done: following the game's own window automatically (`plffirstline`).
* **Round 19 (new, empty hard drive).** Memory and Disk Options got **"Create new HD file..."** (`src/gp2x/menu/menu_newhdf.cpp`; the window of that menu is 32 rows high now to make room for the
  line, which is two lines apart from the next like all the others). The work is `ofs_create_empty()` in `src/3ds/ofs_image.cpp`: the OFS writer of the WHDLoad installer with no files and
  all the room free, i.e. a formatted, empty `DOS\0` volume (boot block, root block, bitmap, geometry 32 sectors x 1 surface as for every image), at most the requested size (the file system's own
  blocks come out of it and the size is a whole number of cylinders: 10 MB gives a file 10 MB minus a few KB), removed again when cancelled or failed. New in the writer: `ofs_set_progress()`
  (called every 64 KB while writing; a non-zero return cancels, `ofs_finish` then reports "Cancelled"). The menu: size 10 / 20 / 50 / 100 / 200 / 500 / 1000 MB (stays below 1 GiB: from 1 GiB
  `make_hard_file_cfg_line()` switches the hard file to 2 surfaces, for which the root block would be at the wrong place), volume name from the system keyboard (printable ASCII, `:` and `/`
  become `_`, at most 30 characters), file `sdmc:/3ds/uae3DSng/hdf/<name>.hdf` (`<name>_2.hdf`, ... if it exists), checks the free room of the SD card first (`FSUSER_GetSdmcArchiveResource`,
  `src/3ds/sdspace3ds.cpp`), progress screen with B = cancel, then the path with the geometry in front goes into the first free HD file line (the one selected last when all four are used), like the file
  selector does. Nothing is mounted before the next reset. Host-tested (`tools/whdload_test/ofs_host_test.cpp`, independent checker, ASan/UBSan): 100 KB .. 1000 MB, progress calls, cancel
  (file gone), too small, bad path, long names. **Not verified on hardware**: the menu, the keyboard, the progress screen, the write speed of a big size, and that the volume shows up on the Workbench.
  The message box helper of the WHDLoad screen is `menu_box()` now (shared).
* **Round 20 (Pinball Illusions AGA: "invalid kickstart image 'devs:kickstarts/kick40068.a1200'").** WHDLoad rejects a Kickstart image whose checksum does not match the one it knows for that
  file name. The installer (`deploy_kickstarts()` in `whdload3ds.cpp`) chose the *first existing* of the aliases `kick31.rom`, `kick3.1.rom`, `kick40068.A1200`, ... for `kick40068.A1200`,
  so a generic `kick31.rom` (the one the emulator itself needs for the A1200 setup, and there are several 3.1 ROMs: A500/A600 40.63, A1200 40.68, A4000 40.68) won over a file that already had the
  WHDLoad name; and `deploy_if_missing()` skipped the copy whenever the destination had the same *size* (all 3.1 images are 512 KB), so a copy made from the wrong file stayed for ever. Now the WHDLoad
  name is the first candidate for every image, and the copy is compared by content and replaced when it differs (`deploy_file()`; the same for the `.rtb/.pat/.key` files of the Kickstart
  folder: the user's folder is the authority; the built-in tables are still only copied when missing). Diagnostics builds log `whdload: Kickstart kick40068.A1200 <- <source>: <size> bytes, crc32 <crc>`
  for every image at every start. Host-tested (exact name wins, a stale same-size copy is replaced, a change of the generic file is followed, a 300 KB file differing in the last byte); the new
  tests fail against the old code. **Not verified on hardware**, and it only helps if the file that WHDLoad was given really was the wrong one: if the log shows `kick40068.A1200 <- kick40068.A1200` and WHDLoad
  still complains, the ROM itself is not the 3.1 A1200 image WHDLoad knows (an encrypted Cloanto/Amiga Forever image needs its `rom.key` next to it) or something is wrong when WHDLoad reads it.
* **Round 21 (key repeat in "WHDLoad Games").** The list had none: holding Up/Down/Left/Right moved one step. Same behaviour as the other menus now (`MENU_MIN_HOLDING_TIME` 200 ms, then one step every
  `MENU_MOVE_DELAY` 50 ms; Left/Right still jump 10 entries). Only a fresh press wraps around at the ends of the list, a held key stops there. The held key is forgotten when a sub-screen
  (file selector, message box) has taken the key events. **Not verified on hardware.**

* **Round 22 (beta feedback: speed).** Testers (A1200, 8 MB fast, KS 3.1, WHDLoad games, sound fast, 14 MHz, blitter immediate): OCS/ECS games almost full speed (sound crackles a little,
  high-res modes slow, the refresh looks uneven because the 3DS screen runs at 59.8 Hz and we deliver 50), AGA games too slow (Alien Breed 2, Aladdin, Zool: they would need 10-15 %, the most demanding 30 % more).
  The `speed:` lines of our earlier AGA / 14 MHz hardware logs (663 lines): in scenes that hold 50 fps a frame costs 12-15 ms of the 20 ms (`emu` 11-12 ms, `draw` 0.5-2 ms, `flip` about 0.7 ms),
  so the emulation itself is the bottleneck, not drawing or the screen transfer; the only slow `draw` seen (8-10 ms, max 18 ms) was a Workbench screen (a Workbench program allocating 330/500 KB), not a game.
  `emu` lumps the 68020 core, custom chips, sound, CIA and disk together, so nothing is optimized blind: diagnostics builds now add a `zones (us/frame):` line after the `speed:` line (`src/3ds/prof3ds.*`,
  DEBUG_CHANGES.md B4) that splits the frame into cpu / custom (CPU writes to custom registers) / hsync / vsync / copper / blitter / audio / cia / disk / draw (planar, ham, sprite, line) / flip / sleep / other;
  the zones are exclusive and add up to the whole frame, entries per frame and the cost of the timing itself are in the line. **Not run on hardware yet** (host-tested with a fake tick source: nesting, sums, formatting).
  **First zone logs (211 samples: FA-18 Interceptor, Alien Breed 2 AGA, Aladdin AGA, Zool AGA, Zool 2 AGA; medians, ms per frame, the timing itself costs 1.2-2.7 of them):** the 68k core (`cpu`) is only 5-7.7 ms
  (Zool: up to 17 in heavy scenes), the per-line chipset work is the larger part: `hsync` 4.5-9 ms, `audio` 1-2.6, `line` (pixels -> screen line) 1.1-3.4 (Zool 3.2), `planar` 0.7-0.9, `flip` 1.28, `other` 1.1-1.5,
  `vsync` 0.4-1.3, Aladdin `copper` 3.0 and `sprite` 1.3. Alien Breed 2: 48.4 fps median, 13 of 83 samples at 31 fps; Aladdin 33 fps; Zool 2 36 fps. So a faster 68k core alone would not get the 10-30 % asked for.
  Done from it: (1) `flip` went from 0.72 ms (320x240 window, 512x256 texture) to 1.28 ms with the 286-line window (512x512 texture, whole texture converted per frame): the SDL driver now converts only the
  rows that hold picture (`lines` rounded up to 8; the transfer flips vertically, so they are written to the last `lines` rows of the texture, byte for byte what a full transfer writes there) and flushes only that range.
  Expected: back to about 0.7 ms (-0.5 ms per frame); **not verified on hardware** (a wrong offset would show as a shifted or empty picture). (2) The `cia`/`disk` zones are gone (their entries cost more than the work) and
  `hsync` is split into `decide` (finish_decisions/reset_decisions), `fetch` (update_fetch: the bitplane DMA/shifter emulation) and `copsync`, to find out what the 4.5-9 ms are.
  **Second zone logs (build 2011f36: AB2, Aladdin, Zool 2):** `flip` is 0.49 ms (fix confirmed on hardware, top and bottom screen fine). The bitplane fetch emulation is the largest single cost: `fetch` 4.4 (AB2 in slow scenes 6.5),
  5.1 (Aladdin), 2.8 (Zool 2) ms per frame, `decide` another 1.6-3.6 ms, `hsync` itself only 1.2-1.4, `copsync` 0.3-0.6, `cpu` 5-10 ms (1000-1300 `m68k_emulate` calls a frame), `copper` 2.8-3.1 (Aladdin), `audio` 2.0-2.8 (about half of
  it is the timing: 2000-2800 entries a frame). About 17-25 us per line in `fetch` is what the one-clock-at-a-time path (`ONE_FETCH`) costs, so the fast path (`do_long_fetch`, taken only when ddf_change, alignment, scroll delay and plane count
  all agree) is probably refused most of the time in scrolling AGA games. Next build counts that (`fetch (per frame):` line, B4), adds sprdma/decspr zones and a display-register dump (B5) for the Aladdin right-edge strip
  (7-8 px at the right of the playfield show the copper gradient, colour 0, where there is no bitplane data; the left border is black).
  **Third logs (build beb3d60: Aladdin, AB2, Zool 2; per frame, medians):** the guess above was wrong: the fast path is taken on 98-99 % of the `update_fetch` calls (Aladdin 230 of 232, AB2 254 of 256, Zool 2 251 of 256);
  the only refusal reason that ever occurs is `ddf changed` (1-6 times a frame); alignment, scroll delay, plane count, DMA off and past-plfstop never. What is left to step one clock at a time is the end of every line:
  after the fast path has taken the whole fetch units (it starts at the first plane-0 fetch and stops at a multiple of the unit, 32 clocks with 64-bit fetch) the idle rest of the last unit and the whole
  last fetch unit (the one after DDFSTOP) go through `ONE_FETCH`: Aladdin 1856 + 8376 steps a frame (about 40 per line, fast path 29.4k clocks), AB2 2048 + 5152 (fast path 36.6k clocks), Zool 2 2047 + 928 (fast path 42.2k clocks;
  fetch mode 0 has an 8-clock unit, so almost nothing is left over). Zool 2 spends 2.8 ms in `fetch` with 3k steps, Aladdin 5.2 ms with 10.2k steps, AB2 4.7 ms with 7.2k: so the step part is probably the larger one in the AGA 32/64-bit modes,
  but the zone does not say yet: the next build splits `fetch` into `flong` (do_long_fetch), `fstep` (the ONE_FETCH loops) and the rest, and counts the `flush_display` calls that really shift pixels (`toscr_3_aga` shifts a 64/128-bit value per plane per 16 pixels).
  Aladdin right-edge strip: the register dump shows BPLCON3 = 0x0020, i.e. BRDRBLNK (border blank: outside the display window the screen is black, whatever COLOR00 holds); Aladdin's copper most likely writes a colour gradient into COLOR00
  every line and sets it back to black near the end of the line (inferred from the picture, the copper list was not dumped), and the display window (88..377, 289 px) ends 16 px before the right edge of our 320 px picture, so on the real machine the border stays black but we painted COLOR00 there
  (7-8 px of gradient until the copper's reset; the left border was black probably because the previous line's black was still in COLOR00 there). BRDRBLNK was not implemented at all (`brdblank_2` in `pfield_expand_dp_bplcon` was an unused local).
  Done: the border painters (`pfield_do_fill_line_0`, `_0_640`, `fill_line`) paint black when bit 5 of the line's BPLCON3 (`line_decisions[].bplcon3`, captured at the end of the line's fetch) is set. The value is per line, not per pixel:
  a game that switches BRDRBLNK in the middle of a line would be drawn with the end-of-line state. **Not verified on hardware** (host compile only): Aladdin's strip should be gone, nothing else should change (BRDRBLNK is AGA-only here, the BPLCON3 write is ignored on OCS/ECS).
  Also new: `make release OPT=-O2` (default stays -O3) and a third CI artifact `diagnostics-O2` (same as `diagnostics`, but -O2; the log banner now names the level), to compare -O2 and -O3 on the device (the ARM11 has 16 KB of L1 code cache). The `diagnostics-O2` matrix entry was removed again on 2026-12-06 (only `release` and `diagnostics` are built by CI; `OPT=-O2` still works locally).
  **Fourth logs (build f509249, Aladdin, -O3 and -O2 diagnostics builds, busy frames = no sleep, medians, ms per frame of ~33; the timing itself is part of it):** `fstep` (the `ONE_FETCH` loops) 3.2 ms, `flong` (`do_long_fetch`) 1.1, the rest of `fetch` 1.9 (-O3);
  `fstep` is three times `flong`, with about 10k steps a frame that is about 0.30 us (roughly 245 cycles) per step, which is what the end-of-line stepping costs. Other zones: `cpu` 5.0, `copper` 2.9, `decspr` 2.6, `other` 2.4, `audio` 1.9 (0.6 when quiet), `line` 1.3, `vsync` 1.5, `decide` 1.1, `planar` 0.8.
  `-O2` against `-O3`: 32.3 against 32.9 ms busy time (-2 %), `fstep` 3.0 against 3.2; the `fetch`/`flong` split moves between the two (inlining), only their sum compares. One run each, so weak evidence: the default stays -O3 until a second pair of logs agrees.
  The 100 ms hitches every 5 s and the 2.4 s one at the memory-trash dump in the diagnostics logs are the log writes themselves (about 25 ms per line to the SD card), they do not exist in release builds.
  Done: `update_fetch` now lets the fast path take the last fetch unit (the one after DDFSTOP) too, as soon as `until` is behind all of its fetch cycles (the rest of the unit is idle): `if (until < ddf3 && until >= ddf2 + fetch_modulo_cycle + fm_maxplane && aligned) stop = until;`,
  where `aligned` is `((plfstrt - HARD_DDF_START) & fetchstart_mask) == 0`. Host test (not part of the repo): `custom.cpp` compiled on the PC with a harness that sets random display registers (fetch mode, resolution, planes, DDFSTRT/STOP, BPLCON1, modulos, up to 4 mid-line register writes) and runs
  `update_fetch` for a whole line, comparing the resulting line data, pointers and fetch state of (a) the code before this change, (b) this change and (c) a reference that never takes the fast path (`ONE_FETCH` on every clock): with DDFSTRT aligned to the fetch unit 60000 scenarios are identical in all three, and an Aladdin-like line
  (64-bit fetch, 6 planes, DDF 0x38..0xc8) goes from 35 to 3 stepped clocks, 400 lines identical. With an unaligned DDFSTRT (e.g. Alien Breed 2's 0x24) the old fast path itself already differs from stepping by one byte in about 3 % of the lines and the extension is not used there (identical to before, 60000 scenarios);
  in a second, broader random set about 1.5 % of the aligned lines with BPLCON1 = 0 already differ between the old fast path and stepping, and in 50 of those 60000 lines the extension changes one more longword of the last unit. Expected gain in Aladdin: about 9k steps x 0.3 us = 2.5 ms of 33 per frame. **Not verified on hardware**: the picture of the AGA games must stay as it was (right edge, sprites over the last pixels) and the fps should go up.
  **Fifth logs (build b981b3e, Aladdin, -O3 diagnostics; heavy scene = the one at 30 fps, medians):** confirmed on hardware: 31.3 ms per frame instead of 33.1-33.5, 31.9 fps instead of 29.8-30.2 (about 6 %; a release build has no timing overhead, which is 3.5-4 ms of these frames).
  Stepped clocks after the fast path 8.6k -> 1.3k a frame, `fstep` 3.23 -> 1.25 ms, `flong` +0.13, `flush_display` shifts 990 -> 78; what is left is 8 steps a line before the fast path (the first fetch unit) and about 5 after it. The picture was not looked at in this log (screen check by the tester pending).
  What the heavy scene still spends (ms): `cpu` 5.0, `copper` 2.9 (about 270 calls a frame, 10 us each), `decspr` 2.65, `audio` 2.2 (2100 entries), `other` 2.4, fetch 4.4 (rest 1.9, `flong` 1.2, `fstep` 1.25), `hsync` 1.4, `vsync` 1.5, `sprite` 1.4, `line` 1.3, `decide` 1.1, `sprdma` 1.1, `blitter` 0.8, `planar` 0.8; the light scenes at 44-49 fps have `decspr` 0.14-0.3, `copper` 1.7-2.0, `other` 0.5-1.5, `audio` 0.6-1.3, `sprite` 0-0.2.
  So the sprites cost about 6 ms in the heavy scene (`decspr` + `sprdma` + `sprite` + part of `draw`), the copper 2-3 ms; nothing in the code explains why: sprite collisions are off by default, `record_sprite` is a pixel loop of 64 iterations at most, the copper steps 2 clocks at a time and calls `decide_line` on every step.
  The next build splits that up instead of guessing: zones `recspr` (the record loop of `decide_sprites`; `decspr` is then only the search), `copwr` (the register writes of the copper; `copper` is then only the stepping), `ffin` (the end of `update_fetch`), and a `sprites/copper (per frame)` line with counters (decide_sprites calls, sprites recorded, attached sprites, pixel loop iterations, copper steps and register writes).
  **Sixth logs (build d9a0e30, Alien Breed 2 / Zool 2 / Aladdin in one session, -O3 diagnostics; heavy scenes, medians, ms per frame; the timing itself is 4.1-4.8 ms of each):**
  AB2 29.2 fps (34.2 ms): `cpu` 10.3, `audio` 2.8, `fstep` 1.35 + `flong` 2.6 + `ffin` 1.35 + rest of fetch 1.0, `sprite` 1.6, `other` 1.6, `vsync` 1.4, `planar` 1.4, `decide` 1.3, `hsync` 1.3, `line` 1.3, `sprdma` 0.9, `recspr` 0.86, `copper` 0.76.
  Zool 2 31.7 fps (31.4 ms): `cpu` 7.7, `line` 3.4 (1.3 in the other two games), `audio` 2.7, `vsync` 1.5, `other` 1.5, `decspr` 1.4, `fstep` 1.5 + `flong` 1.3, `decide` 1.35, `hsync` 1.3, `sprite` 1.2, `recspr` 0.96, `planar` 0.9.
  Aladdin 30.7 fps (32.5 ms): `cpu` 5.1, `other` 2.5, `recspr` 2.2 (the sprite pixel loop: 1536 sprites, 62855 loop iterations), `audio` 2.2, `copper` 1.95 + `copwr` 1.4 (3391 copper steps, 434 register writes; the colour writes copy the 2 KB palette), `vsync` 1.7, `sprite` 1.4, `hsync` 1.4, `line` 1.3, `fstep` 1.2 + `flong` 1.2 + `ffin` 1.25, `draw` 1.1, `sprdma` 1.1, `decide` 1.1, `blitter` 0.86, `planar` 0.8, `decspr` 0.7.
  Counters (per frame): AB2 256 `decide_sprites` calls past the early return, 2048 sprites recorded (8 per call), 6053 pixel loop iterations, no attached sprites; Zool 2 707 calls, 2099 recorded, 1685 iterations; Aladdin 192 calls, 1536 recorded, 768 attached, 62855 iterations.
  How to read this: every zone entry costs about 0.5 us of timing, so zones with many cheap entries are inflated: `audio` (2800 entries a frame, so about 1.4 of its 2.8 ms are timing), `decspr` (called many times a frame, only 192-707 get past the early return), `copper`.
  A release build is therefore about 4-4.8 ms a frame faster than these logs: roughly 29.7 ms (AB2), 26.7 ms (Zool 2) and 28.4 ms (Aladdin) for the heavy scenes, i.e. about 34, 37 and 35 fps before the changes below (estimate; the fps LEDs of a release build show the real value).
  Nothing in the logs is a single big hotspot any more: the 68k core (`cpu`) is 30 % of AB2, 25 % of Zool 2, 16 % of Aladdin, everything else is spread over 15-25 zones of 0.5-3 ms. The remaining levers are each 1-3 %.
  Done (host-verified, **not verified on hardware**):
  (1) AGA dual playfield (`linetoscr.h`, Zool 2): the per-pixel steps "second table, compare with 2, add the offset of the second playfield, xor BPLCON4" only depend on three values that stay constant for many lines, so they are folded into one 256-entry table (`dpf_aga_table`, rebuilt when the priority bit, the offset or the xor value changes); the pixel loop is now one table lookup (and the sprite buffer check) instead of three lookups, a compare, an add and an xor.
  Host test: old and new loop on 400000 random lines (all three AGA variants, random sprite buffer, random BPLCON2/3/4 values), output buffer, sprite buffer and return value identical.
  (2) AGA end of line (`flush_plane_data_aga`, all AGA games): the four `toscr_1` calls of `flush_plane_data` shift 64 - out_nbits (33..64) bits out of every plane's 64/128 bit register; the shifted-out stream is bits [W-N, W) of the original register (W = fetch width + the plane's scroll delay), so one extraction gives both completed words and one shift gives the new register.
  Used for fetch modes 1 and 2 while the scroll delays are at most 32 (fm 1) / 31 (fm 2) (otherwise the old stepping, which has an out-of-range special case there). Host tests: 3 million random cases of the function against the original stepping code (every out_nbits 0..31, every delay, 1-8 planes, nr_planes above and below the plane count, the written line data, the shifter registers, outword, out_offs and the return value) and the 60000 line scenarios of the fetch harness against the previous code and the stepping reference: no difference.
  (3) Sprite recording (`record_sprite_1`, `record_sprite`; `recspr` is 2.2 ms in Aladdin, 0.9-1.0 in AB2 and Zool 2): the pixel loop tested "collisions, super hires, doubled pixel" on every pixel; the usual case (no collision detection, no SHRES sprites) now runs two small loops without those tests (same stores, including the second store of the doubled pixel);
  the attach loop (768 attached sprites a frame in Aladdin, 128 byte read-modify-writes each) sets the state bytes a longword at a time where aligned. Host test: both against the originals on 4 million random cases (-O2 and -O3), identical.
  Expected: (1) 0.5-1 ms of Zool 2's 3.4 ms `line`; (2) 0.3-0.5 ms a frame in AB2 and Aladdin; (3) 0.3-0.8 ms in Aladdin, 0.1-0.3 in the others; together 1-4 % per game, not the 10-30 % that is needed.
  Not done: palette history copy (2 KB per line with colour changes, 0.5-0.8 ms in Aladdin: a smaller copy is unsafe because of HAM/EHB switched in the middle of a line), `xcolnr` as 16 bit (the drawing code relies on its doubled 32 bit pixel values), the sprite buffer check in the dual playfield loop (stale entries outside the drawn range would change).
  The remaining cheap lever is the compile flags of the 68k core (`cpu` 5-10 ms): the -O2 build had `cpu` 4 % lower than -O3 (one pair of logs); building only the FAME core with -O2/-Os needs a device test of release builds.
  Next: tester result for these two changes (fps LED, picture of Zool 2 / Aladdin / AB2 unchanged), then the compile-flag experiment for the 68k core if wanted.
  **Hardware result of d9a0e30..090e46e (tester, New 3DS, release build):** the AGA games (Alien Breed 2, Aladdin, Zool 2) now run at about 45 fps internally; with frameskip 1 they are smooth at 25 fps. Picture check of the three changes still open.
  **68k core review (code, not flags; FAME `famec.cpp`):** the opcode handlers are already compact (one function per opcode group, flags in separate words, no per-instruction bookkeeping beyond the cycle count), and the cost per instruction is mostly structural: the indirect call through `JumpTable` (hard to predict on the ARM11), and the byte/word/long memory access functions, which are out of line and look at the handler table of the bank first and the data table second. What was changed, and what was looked at and left alone:
  Changed (`famec.cpp`, host-verified): (1) four small tables `mem_fastRB/RW/WB/WW[256]` (the host pointer to add the address to for a bank without handler for that kind of access, 0 for a bank with handler), kept in step with the handler tables by `famec_SetBank`/`famec_SetWriteHandlers`; (2) `Read_Long`/`Write_Long` (MOVE.L, PUSH/POP, JSR/RTS, MOVEM, exceptions) are one out-of-line function with one table lookup and two direct 16 bit accesses when both halves are in one bank without handler (even address, not the last word of a 64K bank), otherwise exactly the two word accesses they were before (so they are no longer expanded into two inline word-access sequences: the core is 28 KB smaller, 1.540 -> 1.512 MB of code at -O3, ARM clang); (3) optional, **off by default**: `make release FASTMEM=1` (`-DFAME_INLINE_MEM`) does byte and word accesses inline through the new tables for the plain-memory case. It costs 185 KB of code (+12 %, ARM clang -O3; the ARM11 has a 16 KB instruction cache), so it can be slower on the device; it is there to be measured, not assumed.
  Host test (`/tmp/coretest`, not in the repo; sandbox harness): the original core, the new default core and the FASTMEM core run the same random programs: 20000 scenarios of 12 slices each (random registers/SR/VBR, random opcodes with random extension words, accesses to RAM at random and bank-edge addresses, to six handler banks and to the whole 24 bit space, exceptions, 100-500 cycle slices), for the 68000 and the 68020 model, RAM image aligned and shifted by 2 bytes; the hash of all registers, SR, PC, cycle counters, every handler call (address, data, order) and the whole RAM is **identical in all 8 comparisons** (2 models x 2 alignments x new/FASTMEM against the original). A deliberately broken `Read_Long` (bank-edge check removed) is caught at scenario 42, so the test does see this kind of error. (Harness lesson: FAME fetches linearly through host memory, a relative branch from PC 0 walks below the buffer; the first runs crashed or differed per run with ASLR until the image got a guard region on both sides.)
  Looked at and not done: threaded dispatch (tail calls from each handler into the next one: removes the loop but needs guaranteed sibling-call optimization, which I cannot check without the ARM GCC; a miss would grow the stack on every instruction), removing the `flag_T` test from the loop (about 2 %, but the trace exception then needs another place), a same-page fast path for taken branches (under 1 %), rewriting handlers (they are generated-style and already tight). Expected effect of the change that is on by default: small, under 1 ms of the 5-10 ms `cpu` zone, probably not visible in the fps LEDs; the larger candidates are `FASTMEM=1` (unknown, may be negative) and the flags below.
  **How to compare on the device** (switches in the Makefile, defaults at the time of this commit; run `make clean` when you switch; a `DIAG=1` build names them in the log banner, e.g. `-O3+fastmem+core-O2`): `make release` = this change only; `make release FASTMEM=1` = plus inline byte/word access; `make release CORE_OPT=-O2` (or `-Os`) = famec.cpp alone at that level, everything else -O3 (the earlier -O2 logs had `cpu` 4 % lower than -O3 for the whole program). Same scene in the same game, fps LED of the release build.
  **Result on the device (tester, New 3DS, fps LEDs of release builds of 059f18d; the LED has a resolution of 1 fps and wobbles by 1-2):** `release` (default): Aladdin 46 (45-47), AB2 42 (41-42), Zool 2 48 (47-49); `FASTMEM=1`: 45 (44-46), 43, 48 (47-49); `CORE_OPT=-O2`: 45, 43, 50 (49-50).
  As frame times (ms): release 21.7 + 23.8 + 20.8 = 66.3, fastmem 22.2 + 23.3 + 20.8 = 66.3, core -O2 22.2 + 23.3 + 20.0 = 65.5. So `FASTMEM=1` is a wash (one game -1 fps, one +1, one 0) for 185 KB more code: **stays off**. Core -O2 is at most 1-2 % better (Zool 2 +2 fps, AB2 +1, Aladdin -1), which is at the edge of what the LED shows: not conclusive, but not worse either.
  Code size of the whole core, ARM clang (GCC will differ in the details): -O3 1512 KB, -O2 1476 KB (-2 %), **-Os 626 KB (-59 %)**. My earlier guess that -Os would hardly shrink the hot handler set was wrong: the core is large because -O3 inlines and unrolls the handlers, and the ARM11 has 16 KB of instruction cache. Whether the smaller code is faster or slower (more calls, less inlining) could only be seen on the device:
  **`CORE_OPT=-Os` on the device:** Aladdin 45 (44-46), AB2 43 (42-43), Zool 2 50 (49): exactly the `-O2` result (frame times 22.2 + 23.3 + 20.0 = 65.5 ms against 66.3 for -O3, about 1 % better; Aladdin 1 fps lower, AB2 +1, Zool 2 +2 in both) with 60 % less code in the core. Nothing separates -O2 from -Os in speed, so **the core is now built with `-Os` in release builds** (`CORE_OPT ?= -Os`; `make release CORE_OPT=-O3` or `CORE_OPT=` gives the old behaviour for a comparison). The gain is small (the 68k core is not limited by its code size on the New 3DS, where the 2 MB L2 cache holds it); the smaller binary should matter more on an Old 3DS, which has no L2 cache, but that is not tested. The CI jobs `release`, `diagnostics` and `diagnostics-O2` all build the core with -Os now (`diagnostics-O2` only differs in the rest of the program).
  **Drawing on a second core (`src/3ds/drawthread.*`; on by default in `make release` since 2026-12-06, `make release DRAWTHREAD=0` turns it off; New 3DS only).** After the core flags the biggest block left is the end-of-frame drawing (`planar`, `line`, `sprite`, `ham`, `draw`: about 4-5 ms of a heavy AGA frame, 20 % of it). AB2 needs 3.3 ms more for 50 fps, Aladdin 2.2 ms.
  Audit of the drawing code (all in `drawing.cpp`/`custom.cpp`): the emulation records each line (`line_decisions`, `curr_drawinfo`, `curr_color_tables`, `curr_color_changes`, `curr_sprite_entries`, `spixels/spixstate`, `line_data`); `finish_drawing_frame` converts the lines at vsync and draws up to `linestate_first_undecided`, which `hsync_record_line_state` advances when a line is finished (after `finish_decisions` and the collision checks). Findings: (1) the recorded data of a finished line is never written again in the frame (colour table entries, colour changes and sprite entries are only appended; `reset_decisions`, `record_sprite` and `finish_decisions` only write the current or the next line; `init_hardware_for_drawing_frame` clears the sprite buffers at the start of the next frame); (2) nothing the drawing does feeds back into the emulation (sprite/playfield collisions are computed in `hsync_handler` from the recorded data; the draw functions only write `pixdata`, `spriteagadpfpixels`, `ham_linebuf`, `colors_for_drawing` and the screen; they read, never write, the sprite buffers); (3) the drawing reads a few settings directly at draw time: `moveX` (now copied at the start of the frame), the draw function pointers, `row_map` (checked at the start of the frame), `mainMenu_displayedLines`/`displayHires` and `currprefs` (only change in the menu); (4) `handle_events()` (menu, mode change) is only called at the top of `vsync_handler`, and `reset_drawing()` is the other place that rebuilds the maps. So no double buffering is needed: the lines can be drawn while the same frame is still being emulated.
  Design (`src/3ds/drawthread.*`, hooks in `drawing.cpp`): a thread on core 2 (needs `CanAccessCore2`, which `meta/template.rsf` has; for a `.3dsx` it depends on the loader), else on the system core 1 (`APT_SetAppCpuTimeLimit(80)`), else nothing happens; Old 3DS: never. `hsync_record_line_state` publishes "lines below N are final" every 16 lines (one word with barriers + a `LightEvent`), the thread runs the (now resumable) draw loop `draw_lines_upto(limit)`; `drawing_sync_threads()` at the top of `vsync_handler` and in `reset_drawing()` waits for the last lines (before the events that can open the menu, so the screen is never touched by two threads); `finish_drawing_frame` then only does the HD LED, the flush/flip as before. Frames that are skipped (frameskip) do nothing. The profiler's zone timer is not thread safe, so it ignores calls on the draw thread's stack (diagnostics builds only). Without `DRAWTHREAD=1` the code is the old synchronous path (the loop moved into `draw_lines_upto`, same order and conditions).
  Verification (host): the real `drawthread.cpp` against pthread stand-ins of the libctru calls, one emulation and one draw thread with random timing: 24000+ frames with random frame lengths, skipped frames, delays on both sides, "core 2 refused", "nothing available", "Old 3DS": every line drawn exactly once, in order, never before its data was written, never after the frame was finished (data overwritten with a marker after `drawthread_finish`); ThreadSanitizer (with acquire/release accesses in place of the ARM barriers via `-DDT_TEST_ATOMICS`) reports nothing. The test found one real bug in my first protocol (a wake-up left over from the previous frame could run the draw function while the next frame was being set up): the shared word now carries a frame number. The file compiles for ARM (clang, real libctru headers, barriers as `mcr p15 c7 c10 5`); the whole project compiles with and without `-DDRAWTHREAD3DS`. The first CI build of the branch failed at link time (`sdlgfx.cpp` declared `drawthread_running()`/`drawthread_core()` with a block-local `extern` in C++, so it asked for mangled names; the host compile only compiles and never links): fixed by including `drawthread.h` (C linkage), and checked by comparing the undefined symbols of all host objects of the threaded build with the normal build (only the eight `drawthread_*` names are new, all defined with C linkage by `drawthread.cpp`). **Not verified:** that the thread starts on the device (core 2 from a `.3dsx`), the speed gain, the picture (the lines are drawn by exactly the same code from the same data, but I cannot run the emulator here), and the memory ordering on the ARM11 beyond reasoning (barrier before publishing, after reading).
  Expected: `planar`+`line`+`sprite`+`ham` leave the emulation thread (3.5-4.5 ms in the heavy scenes); what stays is the wait at the end of the frame (the last <16 lines, 0.1-0.3 ms) and the flip. If the picture shows glitches (lines of the previous frame, torn sprites), the first suspect is a recorded value that is still changed after its line is published: build `release` without `DRAWTHREAD=1` to confirm that it is the thread. Test builds (CI of the branch): `release-drawthread` (fps LEDs) and `diagnostics-drawthread` (log: `drawthread: drawing runs on core N` or why not; `drawthread: on, core N, busy .. us/frame, the emulation waited .. us/frame` after each `speed:` line). To roll back: `make release DRAWTHREAD=0`, or revert the merge of the branch `drawthread` (kept).
  **First device log (Alien Breed 2 AGA, diagnostics build):** the thread started on core 2 and worked while it was on (the emulation's `draw` fell from 4.6 ms to 5 us per frame, the thread was busy 0.4-1.8 ms per frame, the emulation waited 21-24 us at the end of a frame), but about 28 s after the start the log says `no answer within 1 s (limit 313), drawing switched off`, and the rest of the session (the 30 fps gameplay) ran in the old synchronous path, which is why no gain was seen. The log itself shows that the "second" was not one: the emulation's total wait in that 5 s window was ~30 ms and the worst frame 153 ms. So libctru's `LightEvent_WaitTimeout(&ev_done, 1 s)` returned "timeout" after a few milliseconds (the draw thread was one frame late by a few ms; why the timed arbitration returns early is not known - a 32-bit overflow of ns * 268 in the kernel's conversion would give ~6 ms for 1 s and ~9.5 ms for 4 s, which fits, but that is a guess). The fix: no timed kernel wait any more. The draw thread publishes the word it has handled in `dt_done`, the emulation polls it against its own deadline (`svcGetSystemTick`, 1 s, then 4 s more), yields the core after 200 us of polling and signals `ev_work` again once a millisecond (a lost wake-up costs a millisecond). If the thread really does not answer, the log line now says what it was doing (`sent/answered/word`, drawing or idle and the limit, state of `ev_work`). The diagnostics line gained `(longest N us, M frames over 1 ms)`. Host tests added: a draw function that takes 20 ms on 1 call in 100, every 13th/7th/20th wake-up signal lost, a draw function that never returns (the timeout path logs and returns after 5 s): no wrong line, no false switch-off, TSAN clean.
  **Second device log (fixed build, release and diagnostics, New 3DS):** the release build holds 50 fps in Alien Breed 2 and Aladdin (before: 42-43 and 45). The diagnostics log shows the thread `on` for the whole 195 s session (31 reports, no `OFF`), the longest wait at the end of any frame 125 us, no frame waited over 1 ms; opening the menu twice and quitting a game to start another (a full reset) did not upset it; no audio buffer was dropped. So the earlier switch-off was only the false timeout of the timed wait. Same scenes, diagnostics builds: Alien Breed 2 gameplay 29-30 fps (busy 33.7-34.4 ms, draw 4.6-4.9 ms) -> 34.5-35 fps (busy 28.6-29.0 ms, draw 4 us); Aladdin's heavy scene 31-32 fps (busy 31.0-32.7 ms) -> 36-37 fps (busy 26.8-28.0 ms). The emulation part of the frame did not get slower (no visible memory-bus penalty from the second core); the thread is busy about 4 ms of the 20 ms frame. Not tried on a device: the core-1 fallback (a loader without core-2 access) and the Old 3DS (the thread never starts there by design; core 1 is shared with the OS services, so no attempt was made).

## WHDLoad .lha installation (branch `whdload-lha`, experimental)

Goal: install a WHDLoad `.lha` on the SD card and boot it without leaving the emulator (the Vita fork has this; its code is not reusable as it
depends on its own file layer, so only its design was taken: a shared `DH0:`-style root with `C/WHDLoad`, `S/Startup-Sequence` and `Devs/Kickstarts`, and a
generated startup sequence that runs `C:WHDLoad "<slave>" PRELOAD`). The first version put every game into a folder on the SD card; that was far too slow
(see "Why" below) and has been **removed**: only disk images are installed, listed and started now (old `whdload/<name>/` folders are ignored and can be deleted).

* **Extractor**: [Lhasa](https://github.com/fragglet/lhasa) (ISC licence) is vendored in `src/3ds/lhasa` (37 files; provenance, the two files left out and
  the one platform file we wrote, `lha_arch_3ds.c`, are in `README-3DS.txt`; the licence is `COPYING.md`). Writing a decoder of our own was the first plan;
  Lhasa already handles LH0/LH1/LH5/LH6/LH7/LHD and the other methods real archives use and is tested against Amiga LHA 1.22/2.12 output, so it was taken instead.
  `Makefile`: `src/3ds/lhasa` is a source/include dir, `lh_new_decoder.c bit_stream_reader.c tree_decode.c pma_common.c` are `#include`d by other files and excluded.
* **`src/3ds/whdload3ds.cpp`** (plain stdio/POSIX, no libctru): `whd_install_lha` (two passes: headers, then decode with 64 KB buffers, CRC-16 and length checked
  against the header), `whd_list_games`, `whd_prepare_launch` (copies Kickstarts under their WHDLoad names, picks the `.slave`, writes `S/Startup-Sequence`; a
  user's own Workbench-style startup file is backed up to `Startup-Sequence.orig` and gets the launch lines before its `EndCLI`). The slave's name comes from
  `<name>.whd`, written by the installer.
* **`src/3ds/ofs_image.cpp`** (no emulator/3DS dependencies): writer for Amiga **OFS** (`DOS\0`) images. The emulator announces its hard files as `DOS\0` (`filesys.cpp`
  parameter packet), so OFS is what has to be written. Geometry 32 sectors/1 surface/2 reserved/512 bytes, size = multiple of 32 blocks (what `make_hard_file_cfg_line` and
  `parse_hardfile_spec` produce), root block in the middle, ≥ 2 GB refused. Two phases: all entries are added first (`ofs_add_dir/file`), `ofs_layout` then fixes every
  block number (metadata - root, bitmap, bitmap extensions, folder and file headers, file extension blocks - is kept in RAM and emitted at the root position; data blocks
  are numbered from block 2 and jump over that hole), so the image is written strictly front to back with no seeking. Names: `:` → `_`, longer than 30 characters: cut in
  the middle so that an extension of up to 10 characters stays (`OFS_EXT_KEEP`; a plain cut turned a 31-character `<name>.slave` into `<name>.slav`, and the install of
  "Fate: Gates of Dawn Uncensored" was refused as "not a WHDLoad game"), bytes kept as they are (Latin-1). A name used twice is skipped (first wins).
* **Image install**: pass 1 reads the lha headers (unsupported method / no `.slave` = fail before anything is written), pass 2 decodes into `<name>.hdf.tmp`, the
  tmp file is renamed over the old image only when everything was written (a failed or cancelled install leaves the old one untouched), then `<name>.whd` (the
  slave path, chosen from the entry list with the same rule as before: depth ≤ 4, closest to the top, shortest name, alphabetical) is written. Launch needs no scan of the image.
* **UI**: `src/gp2x/menu/menu_whdload.cpp` + a row in `menu_memory_disk.cpp` + `MENU_LOAD_LHA` in `menu_load.cpp`. Starting an image game sets `uae4all_hard_dir` to the
  whdload root (boot unit, holds `C/WHDLoad`, `S/Startup-Sequence`, `Devs/Kickstarts`) and `uae4all_hard_file0` to `32:1:2:512:<image>`, `mainMenu_bootHD = 1` (dir first,
  then hard files: equal priority, so mount order = boot order), ejects the floppies and sets `resetOnStartingApp`, so the main menu does the Reset (which rebuilds the HD
  units from these variables). `loadconfig(2)` of the HD menu's HDF selection is deliberately not called. The generated startup sequence does
  `CD "WHDGame:<dir>"` + `C:WHDLoad "<slave>" PRELOAD` (`*` and `"` escaped for AmigaDOS).
* **Why**: measured on a New 3DS with the folder version (`uae3DSng.log`): 639 files / 3.8 MB installed in 182 s (285 ms per file), finding the `.slave` (opendir/readdir/stat) 54 s
  (85 ms per stat), 6.5 min until WHDLoad had opened all the files through the emulated filesystem (3870 `filesys_handler` traps), then 50 fps. The three numbers fit
  "the FAT service scans a large flat directory for every create/stat/open"; this was not measured directly. The image removes that per-file cost.
* **Verified on a PC** (`tools/whdload_test/run.sh <lhasa>/test/archives`, ASan/UBSan): the OFS writer (`ofs_host_test.cpp`, 855 checks: sizes at every block/extension boundary,
  nested folders, 700 files in one folder with forced hash collisions, 56 MB and 330 MB images with bitmap extension blocks) against `ofs_reader.h`, an **independent checker**
  that follows the layout rules of amitools' validator (checksums, types, own keys, parents, hash placement, data chains, bitmap vs. used blocks, no block twice);
  hand-made archives (slave choice, escaping, bad CRC, cancel, duplicates, long names, uninstall, "no leftovers on failure"); 198 archives from Lhasa's test suite (Amiga LHA 1.22/2.12, Unix, OS-9, Mac):
  181 install as an image that the independent checker accepts with the right number of files, the 17 failures are the expected ones (corrupt by
  design, methods Lhasa lacks, nameless folder entries, MacBinary, the 4.7 GB file of `h2_huge.lzh` that cannot go into an image), every `gpl-2` inside is byte-identical (57 archives).
  (Until the folder install was removed, each of these archives was also extracted into a folder and compared file by file with the image: same files, same contents.)
  The menu code passed the host syntax check (a sandbox helper, since removed). **Not done:** running amitools itself on a sample image (it was not run here; `xdftool <image> info` / `fsck` on a PC would be a good extra check).
* **Verified on hardware (user, New 3DS)**: CI build links, install takes seconds, the image is mounted as `WHDGame:`, a game loads and runs at 50 fps. **Not verified**: every Kickstart/chipset combination (Elvira 2 needed the relocation tables, see below).
* **Built-in WHDLoad** (`romfs/whdload/WHDLoad`, fallback only): when `whdload/C/WHDLoad` is missing on the SD card, `whd_prepare_launch` copies it from the romfs; an existing file is never
  replaced (`whd_builtin_whdload`, tested on the PC). The file is WHDLoad 20.1 build 7190 (13.10.2026), `WHDLoad/C/WHDLoad` from the `WHDLoad_usr_small.lha` package that the maintainer supplied
  (sha256 `e904dbe9…cd8e`, 162,674 bytes; replaces 20.0 build 7051 from the Vita fork's `psp2data`). Only this one file is used from it (the package has no Kickstart tables; those below are unchanged): the rest of the package
  (docs, `WHDLoad.VFS`, `WHDLoadCD32`, ...) is not needed. A copy that is already on the SD card is never replaced, so an SD card that got 20.0 keeps it until `whdload/C/WHDLoad` is deleted.
  **Licence:** WHDLoad is © Bert Jahn, all rights reserved, "commercial use only with explicit, written
  permission" (https://www.whdload.de/docs/en/copy.html); the page says nothing about redistribution by others. The maintainer decided not to ask the author, since uae3DSng is free and open source itself.
  The binary is its own commit and `romfs/whdload/` can simply be deleted: the code then shows the "WHDLoad is missing" message as before.
* **Built-in Kickstart tables** (`romfs/whdload/Kickstarts`, 35 `.RTB`/`.PAT` files, 98 KB, copied from the Vita fork's `psp2data/data/whdload_base/Devs/Kickstarts`):
  hardware test of Elvira 2 failed with "DOS Error #205 on reading devs:kickstarts/kick34005.a500.rtb" - WHDLoad's Kickstart emulation needs the ROM *and* its relocation table.
  `deploy_kickstarts` copies each built-in file to `<root>/Devs/Kickstarts` when it is not there yet (`whd_builtin_kickstarts`, tested on the PC), then the user's
  `kickstarts/` folder is processed as before (ROM aliases; own `.rtb/.pat/.key` replace the built-in files when their size differs). Same author and notice as WHDLoad itself.
  The ROM images are not included and cannot be: Kickstart is Cloanto's/Amiga Inc.'s.
* **Uninstall** (`whd_uninstall`, X in the game list, with a yes/no box): deletes `<name>.whd` first (so a half-deleted game is no longer listed), then `<name>.hdf.tmp` and `<name>.hdf`.
  Names with `/ \\ :`, a leading dot or a system folder name are refused, and a folder is never deleted, so only games can be removed. The menu refuses while a hard file setting points to the image and the emulator is running (it has the file open); otherwise the setting is cleared after the delete.
  Not verified on hardware: uninstall as a whole, and deleting an image that the emulator still has open after the hard disk was ejected without a reset (the menu cannot tell; the delete is attempted).
* **Hard file read-ahead cache** (`src/3ds/hfcache.cpp/.h`, used by `hardfile_beginio` in `hardfile.cpp`, one cache per unit in `struct hardfiledata`, freed in `close_filesys_unit`, never
  copied by `dup_mountinfo`): the log of Elvira 2 shows ~11,600 reads of one 512-byte block each while WHDLoad loads (~37 s at 10-15 fps, i.e. far more host time per Amiga frame than a fully busy 68k needs);
  each read was an `fseek` + `fread` of 512 bytes on the SD card. That the SD card access dominates was **inferred, not measured**. A read now fills a window from the file and the
  following requests are served from RAM: 4 KB after a jump, doubling with every miss that continues right behind the window, up to 64 KB (sequential reads: ~90 reads of the file instead of 11,600,
  checked on the PC). A write drops the window if it overlaps it (`hfcache_written`); the data still goes straight to the file. A read that fails gives zero bytes and io_Error -1 as before.
  All hard files use it (not only WHDLoad images). Memory: 64 KB per mounted hard file, allocated by its first read. Tested on the PC (`hfcache_host_test.cpp`: data equals the file for
  random mixes of reads and writes, the 11,606-block sequential read needs 94 file reads, window/write overlap, end of file, unreadable file). **Not verified on hardware**: the effect on the load time.
* **Favourites and options per game** (`whd_set_favorite`, `whd_get_options`, `whd_set_options` in `whdload3ds.cpp`, keys Y and L in `menu_whdload.cpp`; asked for by the maintainer; the Vita fork has one global
  options string and favourites in a text file): favourites are the names in `whdload/favorites.txt` (read once per list refresh, not per game: reading a `.whd` for every game would cost an SD card access each),
  `whd_list_games` puts them first (stable, so both groups stay sorted). The options are an `options=` line in the game's `.whd`, read when the selection changes and by `whd_prepare_launch`, which
  writes `PRELOAD <options>`. Both files are replaced through `<file>.tmp`, an install of the same game again keeps its options (and the favourite, which is by name), an uninstall removes the favourite.
  The `slave=` / `options=` lines are only found at the start of a line (an option text containing `slave=` cannot be taken for the slave). The text is entered with the system software keyboard
  (`src/3ds/textinput3ds.cpp`, libctru `swkbd`); anything outside ASCII 32..126 becomes `?`. **Not verified on hardware:** the keyboard applet from inside the emulator's menu (nothing else in the app uses it yet) and the new list layout.
* **ZL / ZR (New 3DS)** (asked for by the maintainer): without custom controls ZL = right and ZR = left mouse button (ZR is new; L = left and R = right as before, ZL/ZR are second buttons for the same).
  With custom controls the *Custom Controls* menu has two more lines, ZL and ZR, below L and R (two text lines apart like all lines): they are `mainMenu_custom_L2/R2` and
  `mainMenu_customPreset_L2/R2`, which already existed for the Switch (the `#ifdef __SWITCH__` around them is now `defined(__SWITCH__) || defined(__3DS__)`; L3/R3 stay Switch only;
  `gui.cpp` polls them as buttons 14/15 of the custom button loop, `od-joy.cpp` maps them to directions, fire buttons and the slow/fast mouse functions like any other button).
  Defaults: set 1, controller 1: ZL = right mouse button, ZR = left mouse button (the Switch has fast/slow mouse there); the Pinball set has the two flippers (left/right Alt) on them
  like on the Switch; everything else is empty. Config file: for every controller and set two lines `custom<set>_L2_Ply<controller>=` and `custom<set>_R2_Ply<controller>=` at the very
  end of the file (after `vpan=`), so that older files, which have none of them, still load and keep the defaults (tested on the PC with a copy of the read/write code: round trip, file
  without the lines, truncated file). On an Old 3DS the two buttons do not exist (`hidKeysHeld()` never reports them); the menu lines are there anyway. **Not verified on hardware.**
* **Missing Kickstart ROM** (seen in a Citra log: an SD card folder without `kick31.rom`): the emulator did not hang, the Amiga never booted. `load_kickstart()` fails, `reload_kickstart()` falls back to
  the built-in Kickstart replacement (`ersatz.cpp`), which can only boot a floppy in DF0, so with a hard disk game the CPU executes zeros (`Illegal instruction: 0000`, `exec: base ... version 0.0`, no
  `dos.library`, all display registers 0 = black screen) while the frame limiter still reports ~48 fps. `launch_game()` (menu_whdload.cpp) now checks first, before anything is prepared, that
  `kickstarts/<kickstarts_rom_names[kickstart]>` (the ROM of the Kickstart selected in the settings, see `default_prefs()` in main.cpp) or `kick.rom` exists (`whd_kickstart_present()`, tested on the PC;
  an empty file does not count) and otherwise shows "Kickstart ROM kick31.rom not found. The Amiga cannot start the game without it. Copy it to sdmc:/3ds/uae3DSng/kickstarts" and does not start. Games that are not WHDLoad games are unchanged.
* **A1200 setup for WHDLoad** (seen in a Citra log: A500 preset = Kickstart 1.3, 1 MB chip, no fast RAM, `kick13.rom` present, so the ROM check passed): the Amiga booted (`exec ... version 34.2`) but the
  game disk never appeared (no `WHDGame` in the DOS list, the `Validator` task running, WHDLoad never started) and nothing on the screen said why. Kickstart 1.x does not mount the hard disk image (see
  "Hard disks" above), and the only setup verified on hardware is A1200 / Kickstart 3.1. `launch_game()` therefore treats Kickstart 1.2/1.3 as "needs the A1200 setup": it first checks that the ROM of
  Kickstart 3.1 (`kick31.rom` or `kick.rom`) exists (message "WHDLoad games need Kickstart 3.1, but kick31.rom is missing. Copy it to sdmc:/3ds/uae3DSng/kickstarts", nothing is changed then), and after the image and the settings of the
  launch are prepared it sets `mainMenu_system = 1` and calls `setSystem()` (the same code as the A500/A1200 switch in the main menu: 2 MB chip, 4 MB fast, Kickstart 3.1, 68020, AGA, 14 MHz), logs it and
  shows "WHDLoad games need Kickstart 2.0 or newer, so the settings were switched to the A1200 setup". The main menu loads the new ROM on the reset that follows (`kickstart != oldkickstart`). Kickstart
  2.0 or newer (kick20/kick31/custom/AROS) is left as the user set it, nor is anything else of the settings touched (memory, speed). The switch stays: a floppy game started afterwards also runs with the
  A1200 setup until the A500 preset is selected again. **Not verified on a device.**
* **Release and diagnostics builds** (`DIAG3DS`, set by the Makefile): everything that exists only to find problems (`DEBUG_CHANGES.md`: the log file `log3ds`, `write_log`, crash dumps and
  snapshots, speed line, disk event ring, native trap history, hardfile request history, AllocMem/AllocVec trace, write watch on chip page 0, FAME exception logging, menu timing, audio statistics
  and the 300 ms pause after opening the DSP that served them) is compiled only when `DIAG3DS` is defined: always in `make` (dev), with `make release DIAG=1`, never in plain `make release`. CI builds
  both release variants as separate artifacts. In a release build `log3ds()`/`write_log()` and friends are macros that expand to nothing (arguments not evaluated), so there is no log file and no
  `stdout.log`. Kept in the release on purpose: the Guru Meditation banner and the runaway-CPU detection behind it (`crashdiag_frame()` reduced to "is exec sane, are illegal instructions flooding",
  `m68k_intrf.cpp`), because it is a user-visible feature (`DEBUG_CHANGES.md` C1). Bug reports need the diagnostics artifact. Checked on the PC only: all 82 sources pass the syntax check
  (clang, 32-bit, the real libctru headers; once with and once without `-DDIAG3DS`) and compile to host objects in both configurations, with no symbol unresolved in the release
  set that is not unresolved in the diagnostics set (nothing dangling after the gating); not built with devkitARM yet (CI does that), not run on a device, speed difference not measured.
* **Menu spacing**: every line of text in the WHDLoad screens is two text lines apart from the next one (only a separator line may sit in between): the game list is drawn
  at lines 5, 7, 9, ... (12 rows), the help text of the empty list, the lines of the message / question boxes ("Installed ...", "Delete ...?") and the progress screens likewise;
  the WHDLoad row in Memory and Disk Options has one empty line before "Save Config for current HD".
  Message boxes (`whd_box`) wrap their text themselves at 34 characters, so message texts carry no line breaks of their own inside a sentence (they left one-word lines like "3.1." or "to");
  an explicit `\n` only separates two items, e.g. the game name from the text under it.

## Known gaps / risks

1. **245 platform-conditional lines are unaudited** (`grep -rnE "__PSP2__|__SWITCH__|USE_SDL2"`,
   mostly `gp2x/menu/*`, `od-joy.cpp`, `gui.cpp`, `sdlgfx.cpp`). Their 3DS branch is
   the generic/Linux `#else`, which compiles but may be wrong (e.g. file-browser start paths, Switch-only
   sound buffer macro in `audio.cpp`, `mainMenu_swapAB`).
2. **Memory**: uae4all2 allocates chip/slow/fast RAM and several tables with `malloc`. Check that the
   defaults fit libctru's malloc heap on Old 3DS (the 64 MB application region is shared with the
   linear heap that the SDL driver uses for textures). uae3DS builds with `SYSTEM_MODE_EXT 124MB` for
   New 3DS; the same is configured in this Makefile. I have not measured anything.
3. **Speed**: the FAME core is C; AGA and 68020 will not be playable on Old 3DS (268 MHz), and likely
   marginal on New 3DS. Consider hiding/blocking those options on Old 3DS (`osIsNew3DS()`).
4. **Bottom screen is not ported yet.** `uae3ds.cpp` and `autofire.cpp` (uae3DS) were removed from the tree in the release clean-up (git history has them). (The interim top-screen virtual keyboard `vkbd` was removed in round 5.) Dependencies of the uae3DS code that must be provided/adapted:
   * from uae3DS's own menu: `text_messagebox`/`MB_*`, `sdl_3dsbuttons buttons3ds[]`, `show_message(_str)`,
     `write_text_full`/`FONT_*`/`ALIGN_*`/`menu_text_color`, `storeConfig`,
     `mainMenu_{max_tap_time,click_time,single_tap_timeout,max_double_tap_time,locked_drag_timeout,
     tap_and_drag_gesture,locked_drags}` (touchpad gestures), `gui_data` drive LEDs (check uae4all2 has it);
   * from the SDL fork (exported symbols, so `UAE3DS_SDL` must stay as is): `VideoSurface2`, `projection2`,
     `privateSem1`, `uLoc_projection`, `SDL_RequestCall`;
   * **key convention mismatch**: uibottom pushes *Amiga* key codes (`AK_*`, < 0x100) as SDL keysyms and
     uae3DS's loop does `record_key(sym << 1)`; uae4all2's loop calls `keycode2amiga(&keysym)`. Needs a
     3DS branch in `handle_events()` (sym < 0x100 ⇒ already an Amiga code).
   * mouse: uibottom emits synthetic mouse events with `button.which == 1`; real touches have `which == 0`.
     The temporary "ignore all mouse events" guard in `sdlgfx.cpp` has to be replaced by
     `uib_handle_event()` + handling of `which == 1` events.
5. Not ported from uae3DS: key-mapping layer, super-throttle, status line, CIA self-update, curl/QR
   download, df-selection menu. (`3ds_cia`, `http`, `update`, `qr-scanner`, `quirc` were imported but never built; removed in the release clean-up, git history has them.)
6. Display scaling (`video3ds.cpp`) and the filter options are approximations; the menu screen
   (`init_text`) shares the same shim.

## Suggested order

* **M1 – boots**: build, fix compiler/linker errors, get Kickstart 1.3 to the insert-disk screen on the
  top screen, hear audio, control with pad, open menu with SELECT, load an ADF.
* **M2 – bottom screen**: bring in `uibottom` (keyboard, touchpad, status line) per gap 4, drop `vkbd`.
* **M3 – 3DS-native menu/options**: touch-friendly file selection, per-model gating (Old/New 3DS),
  tune scaling and the control presets, memory sizing.
* **M4 – extras**: CIA self-update, QR/URL download, key remapping UI.
