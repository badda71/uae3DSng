# Debug-only changes (compiled only in diagnostics builds)

This file lists every change in the repository that exists **only to find a problem**, with where it lives. Rule: whoever adds
debug code adds an entry here in the same commit **and puts it under `#ifdef DIAG3DS`**.

**Status (release preparation):** all of section A and B is now compiled only when `DIAG3DS` is defined. The Makefile defines it for the dev
build (`make`) and for `make release DIAG=1`; a plain `make release` builds none of it. CI builds both release variants (artifacts
`uae3DSng-release` and `uae3DSng-diagnostics`). In a release build `log3ds()` / `write_log()` / `log3ds_mem()` / `log3ds_lazy()` /
`log3ds_tick()` are macros that expand to nothing (arguments are not evaluated), so there is no log file. Section C (Guru Meditation banner) is part of
the release. The code is not deleted: the diagnostics build is what bug reports are made with.

Legend for the *Removing it* column (only if the diagnostics are ever deleted for good): **delete** = nothing else depends on it; **check** = other code calls it, remove the callers too.

## A. Pure diagnostics (no effect on the emulated machine)

| # | What | Where | Removing it |
|---|------|-------|-------------|
| A1 | Log file on the SD card (`uae3DSng.log`, `stdout.log`), lazy sync, `log3ds_mem`, `log3ds_linear_free_kb`; `write_log` mapped to it | `src/3ds/log3ds.{cpp,h}` (whole file under `DIAG3DS`, no-op macros in the header otherwise), `src/include/sysdeps.h` (`#define write_log log3ds`), `log3ds_tick()` call in `sdlgfx.cpp`, `log3ds_lazy()` calls in `main.cpp` / `menu.cpp` | decided: release builds have no log (no-op macros); the diagnostics build has the full log |
| A2 | Start-up / shutdown breadcrumbs (`step: ...`, `leave: ...`), build date + flavour line, `log3ds_mem(...)` calls | `src/main.cpp` (`real_main`, `leave_program`) | delete the `write_log` lines |
| A3 | `m68k_go` breadcrumbs and the per-run `config:` lines (chip/slow/fast, cpu_level, chipset, CPU speed, DF0/DF1) | `src/m68k/m68k_cmn_intrf.cpp` (`m68k_go`) | delete the `write_log` lines; keep the `crashdiag_reset()` call only while A8 exists |
| A4 | Speed line every 5 s (fps, spare, emu/draw/flip split, worst frame, frames > 35 ms, disk reads, free memory) and the first 5 `frame n:` lines | `src/sdlgfx.cpp` (frame limiter block), counters `dbg_draw_us`/`dbg_draw_max` in `src/drawing.cpp` (`finish_drawing_frame`), `disk_io_us`/`disk_io_calls` in `src/disk.cpp` (`read_floppy_data`) | **check**: remove the block in `sdlgfx.cpp`, then the three counters |
| A5 | Menu / display logs: `menu: N flips ...`, `init_text: SetVideoMode ...`, `update_display: ...` | `src/gp2x/menu/menu.cpp`, `src/gp2x/menu/menu_helper.cpp` | delete the `write_log` lines (and the timing variables next to them) |
| A6 | Disk logging: `disk: DFn '...' inserted`, `DISK_dump_state()`, disk event ring (`dt()`, `dt_ring`, `dt_*` counters, events T/P/M/D/W/F/A) | `src/disk.cpp` (`#ifdef __3DS__` blocks: after `static drive floppy[4]`, in `drive_step`, `drive_motor`, `drive_fill_bigbuf`, `disk_dmafinished`, `DISK_handler`, `DSKLEN`, `DISK_reset`, `DISK_dump_state`) | delete the blocks; the `#else` branch defines `dt()` as nothing, so a missing `#ifdef` shows up at compile time |
| A7 | Native trap history and `TRAP:` logging | `src/autoconf.cpp` (`trap_hist`, `autoconf_dump_traphist`, trap logging in `call_calltrap`) | **check**: called from `dump_cpu_context` and `cd_wp_hit` (A8) |
| A8 | Crash diagnostics: `dump_cpu_context`, `crashdiag_*`, `cd_*` helpers, per-frame check for trashed exec memory, illegal-instruction throttling and counting, write watch on chip offset 0 (`cd_wp_*`, `crashdiag_watch_page`), DOS packet finder, memory dumps, PC ring, `crashdiag_snapshot()` | `src/m68k/fame/m68k_intrf.cpp` (the `#ifdef __3DS__` blocks and the `__3DS__` branch in `uae_chk_handler`); callers: `crashdiag_frame()` in `sdlgfx.cpp`, `crashdiag_reset()` in `m68k_cmn_intrf.cpp`, `crashdiag_snapshot()` in `gui.cpp` (`goMenu`), `crashdiag_mem` / `crashdiag_largest_chip_kb` in `sdlgfx.cpp`, `crashdiag_watch_page()` in `map_zone()` (same file); snapshot additions: `cd_dump_dos_list`, `cd_snapshot_packets`, `cd_bstr`; `crashdiag_exception()` (logs bus/address error, divide by zero, CHK, TRAPV) called from `execute_exception()` in `src/m68k/fame/famec.cpp` (3 lines under `#ifdef __3DS__`) | **check**: remove the callers first; keep the Guru/halt part if C1 is kept |
| A9 | Hardfile request history and counters (`hf_hist`, `hardfile_dump_history`, `hardfile_request_count`) | `src/hardfile.cpp` | **check**: used by A8 |
| A10 | CI: crash address lookup step and the address list | `.github/workflows/build.yml`, `tools/crashaddrs.txt` | **removed** (release clean-up) |
| A11 | Makefile note "this is NOT a release build" / "diagnostics build" | `Makefile` (last `@$(if $(filter release...` line) | keep: it tells which kind of build is running |
| A12 | PORTING.md notes of the debugging rounds (8-16) | `PORTING.md` | still to shorten (optional) |
| A13 | Audio statistics (`log_stats`, `st_*` counters) and a 300 ms pause after opening the DSP that only served the statistics | `src/3ds/sound3ds.cpp` | delete the `SND_STAT(...)` calls, `log_stats`, and the `svcSleepThread` block in `dsp_open()` |
| A14 | Menu frame timing (`menu_st_*`, `menu_log_stats`, `MENU_CLOCK`) | `src/gp2x/menu/menu.cpp`, `menu_helper.cpp`, `menu.h` | delete the blocks |
| A15 | `newhdf:` log lines of "Create new HD file..." (3 `log3ds` calls) | `src/gp2x/menu/menu_newhdf.cpp` | delete the `log3ds` lines (and the `log3ds.h` include) |
| A16 | `whdload: Kickstart <name> <- <source>: <size> bytes, crc32 ...` log line for every image that is deployed (`crc32_file()` only exists in diagnostics builds) | `src/3ds/whdload3ds.cpp` (`deploy_kickstarts`) | delete the `WHD_LOG` line and `crc32_file()` |
| A17 | **Draw thread log lines** (in DIAG builds of the default `make release`, i.e. with the draw thread; not with `DRAWTHREAD=0`): `drawthread: drawing runs on core N` / `core 2 refused ...` / `not a New 3DS ...` / `no answer within 1 s (limit, sent/answered/word, what the thread was doing) ...` at start-up, and a `drawthread: on, core N, busy X us/frame, the emulation waited Y us/frame at the end of the frame (longest Z us, W frames over 1 ms)` line after every `speed:` line. The zone timer of B4 ignores calls made on the draw thread's stack (`prof_skip_lo/hi` in `prof3ds.h/.cpp`), so in such a build the drawing zones (`planar`, `line`, `sprite`, `ham`) read ~0 and `draw` is the wait at the end of the frame | `src/3ds/drawthread.cpp` (`log3ds` calls, `drawthread_busy_us/wait_us/wait_max_us/slow_waits`, `prof_skip_*`), `src/sdlgfx.cpp` (the `drawthread:` line), `prof3ds.h/.cpp` | delete the `log3ds` lines and the counters; the `prof_skip` check can stay (it costs a compare per zone entry in diagnostics builds) |

## B. Diagnostics that touch the emulated machine (remove with extra care, they change behaviour or speed)

| # | What | Effect while present | Where |
|---|------|----------------------|-------|
| B1 | **AllocMem / AllocVec trace**: two guest stubs are patched into exec's jump table on every boot (`filesys_diagentry`); a native trap logs failed or large (>= 150000 bytes) allocations with the running task | diagnostics builds only: every allocation of the Amiga goes through a stub; guest code that inspects the vector sees the stub | `src/filesys.cpp` (`alloctrace_*`, `alloctrace_install`, `alloctrace_emit`, call in `filesys_diagentry`), trap name `alloctrace` in `src/autoconf.cpp` (excluded from the trap history) |
| B2 | **Write watch on chip RAM page 0** (and the chip mirror): write handlers replace the direct pointer for those 64 KB pages | diagnostics builds only: writes to the first 64 KB of chip RAM are slower (exec structures, vectors) | `famec_SetWriteHandlers` in `src/m68k/fame/famec.cpp` + `fame.h`; `cd_wp_*` and the `map_zone()` hook in `m68k_intrf.cpp` |
| B3 | Illegal-instruction logging throttle and counting | none on the machine, only on the log | `uae_chk_handler` in `m68k_intrf.cpp` |
| B4 | **Frame time zones** (`zones (us/frame): ...` line after every `speed:` line): `PROF_ZONE(...)` guards in the CPU loop, the custom-register write, hsync/vsync handler (with decide / fetch / sprdma / decspr / copsync parts), copper, blitter, audio, drawing (planar/HAM/sprites/line) and the limiter's sleep/flip; every zone entry and exit reads `svcGetSystemTick()`; plus the `fetch (per frame): ...` line: `PROF_COUNT`/`PROF_ADD` counters in `update_fetch` (calls, clocks, one-by-one steps, fast path taken, and why it was refused, flush_display shifts); `flong` (do_long_fetch) and `fstep` (the ONE_FETCH loops) zones inside `update_fetch`; `ffin` (end of `update_fetch`), `recspr` (record_sprite) and `copwr` (register writes of the copper) zones, and the `sprites/copper (per frame): ...` line (counters `PC_SPR_*`, `PC_COP_STEPS`) | diagnostics builds only: a few thousand tick reads per frame (the line says how many and what they cost, roughly 1-3 ms), so fps and `emu` of a diagnostics build are a little worse than a release build's; no effect on the emulated machine | `src/3ds/prof3ds.h/.cpp` (the zones themselves), one-line `PROF_ZONE` guards + `#include "prof3ds.h"` in `src/custom.cpp`, `blitter.cpp`, `audio.cpp`, `drawing.cpp`, `sdlgfx.cpp`, `m68k/m68k_cmn_intrf.cpp`. Remove: delete the two files, every `PROF_ZONE(...)` line / `{ PROF_ZONE(..); x; }` wrapper (keep `x`) and the include lines, and the `prof_log_report(frames)` line in `sdlgfx.cpp` |
| B5 | **Display state in the snapshot dump** (`dumpcustom()`, written when the menu is opened during a game): BPLCON0-4, FMODE, BPL1MOD/BPL2MOD, fetch mode / resolution / planes / sprite resolution, and 6 lines of `line_decisions` (plf range, DIW range, planes, colour changes, sprites) | diagnostics builds only (`#ifdef DIAG3DS` in `dumpcustom`), nothing on the machine | `src/custom.cpp` `dumpcustom`; remove the `#ifdef DIAG3DS` block |
| B6 | **68k profile, palette / audio / event counters, timing-corrected zones** (diagnostics builds only; the `zones` block of B4 grows by four log lines): (1) `68k profile (per frame)`, `68k busiest 32-byte regions`, `68k code from ...`, `68k registers read most` lines: `pcprof_chunk()` is called after every `m68k_emulate()` chunk with the PC it stopped at, the 68k cycles it ran and its custom/CIA register reads (`PROF_POLL_CUSTOM` in `custom_wget_1`, `PROF_POLL_CIA` in `cia_bget`/`cia_wget`); it shows the share of 68k cycles in chunks with >= 1 register read per 40 / 100 cycles (wait loops) and where the PC sits, with 64 code bytes of the three busiest regions for offline disassembly; (2) new zones `audev` (audio_evhandler), `audfetch` (fetch_audio), `palcpy` (the colour table copy of `remember_ctable`), `evt` (the event dispatch loop of `do_cycles_slow` in `events.h`), `spec` (`do_specialties`); `audio` is now `update_audio` only (the old zone also held the other two, nested); (3) counters `PC_COL_*` (colour writes changed / unchanged / by the copper / recorded), `PC_AUD_*` (register writes, channel steps, samples), `PC_EVT0..5` (events per slot) in the `colours/audio/events (per frame)` line; (4) `zones without the timing` line: every zone entry costs one measured entry+exit pair (`zone_cost_milli`), half of it counted in the zone entered and half in the zone it was entered from (`prof_child`), subtracted per zone, so `other` shows what is really left | diagnostics builds only: ~0.1 us per 68k chunk (inside `cpu`), two more zone entries per event dispatch and per `do_specialties` call (about 1-2 ms of timing per frame in a busy scene, shown in the `zones` line and taken out in the corrected line); 16384 * 16 byte hash table; no effect on the emulated machine; release code generation is unchanged (host-checked: custom/audio/m68k_cmn_intrf assembly identical, cia only differs in `__LINE__` constants) | new `src/3ds/pcprof3ds.cpp`; `src/3ds/prof3ds.h/.cpp`; `PROF_ZONE`/`PROF_COUNT*`/`PROF_POLL_*` lines in `src/custom.cpp` (`remember_ctable`, `record_color_change`, `COLOR_WRITE`, `custom_wget_1`), `src/audio.cpp`, `src/cia.cpp`, `src/include/events.h`, `src/m68k/m68k_cmn_intrf.cpp` (`do_specialties`, the `#ifdef DIAG3DS` block in `m68k_run`); `log3ds` line buffer raised to 2 KB. Remove: delete `pcprof3ds.cpp`, the lines named above (and the `#ifdef DIAG3DS` block in `m68k_run`, keeping its `#else` line)|

## C. Features that grew out of the debugging (keep unless you say otherwise)

| # | What | Where |
|---|------|-------|
| C1 | **Guru Meditation banner** on the main screen for a runaway CPU, and the halt of the emulated machine behind it (`cd_halt_machine`: SR interrupt mask 7, HALTED flag, audio DMA off). The banner replaced an earlier bottom-screen notice. **Part of the release build**: `m68k_intrf.cpp` keeps `cd_long/word/byte`, `cd_exec_ok`, `crashdiag_reset`, `cd_halt_machine`, `cd_check_runaway`, a reduced `crashdiag_frame` and the illegal-instruction counter outside `DIAG3DS`. | `src/3ds/guru.{cpp,h}`, `m68k_intrf.cpp` (`cd_check_runaway`, `cd_halt_machine`, `crashdiag_frame`) |

## D. Fixes found while debugging: NOT debug-only, must stay

* `chipmem_{l,w,b}{get,put}` / `check` / `xlate` always mask the address (`src/memory.cpp`; `SAFE_MEMORY_ACCESS` was never defined and the 1 MB chip mirror ran past the host buffer).
* `SDL_OpenAudio` result is checked and the sound buffer wait has a timeout (`src/sound_sdl_new.cpp`).
* `uaehf.device` error codes and the check of the hardfile `fread`/`fwrite` results (`src/hardfile.cpp`).
* SDL 3DS driver frees the previous spritesheet texture, semaphore and event on every `SetVideoMode` (`UAE3DS_SDL/src/video/n3ds/SDL_n3dsvideo.c`; leaked 2.3 MB per menu trip).
* Bounded catch-up in the frame limiter, 3DS audio through ndsp, log writes no longer stall the emulation during file access.
* `cd_long()` and friends read Amiga memory through FAME's map (only needed while A8 exists, but A8 must never use `get_long()` for this).

## Finding all of it

```
grep -rn "DIAG3DS" src Makefile .github
grep -rn "crashdiag\|alloctrace\|dt (\|DISK_dump_state\|autoconf_dump_traphist\|hardfile_dump_history\|dbg_draw\|disk_io_\|log3ds" src
grep -rn "famec_SetWriteHandlers" src
grep -rn "PROF_ZONE\|prof3ds" src
```

Checking the gating: a compile cannot tell whether real code ended up inside a `DIAG3DS` block (the release then builds and links, but behaves differently; this happened once with the 3DS menu drawing in `menu.cpp`,
fixed in `38bc41a`). What does tell it: for every file whose conditionals were touched, preprocess the version before the change and the version after it with the defines of the Makefile and
`clang -E -fdirectives-only` (it resolves `#if`/`#ifdef` but leaves macros alone), keep only the lines of the file itself and diff the two outputs. Release build against the old code: only diagnostics
may be missing. Diagnostics build (`-DDIAG3DS`) against the old code: nothing but the wrapper macros (`MENU_CLOCK()`, `SND_STAT()`) may differ.

## Change log of this file

* 2026-11-25: file created; lists everything up to commit `5638344` (snapshot v2 with the disk event ring).
* 2026-11-25: snapshot v3: DOS device list walk with cycle detection, pending DOS packets of the handlers, BCPL frame strings, exception log (`crashdiag_exception`, hook in `famec.cpp`).
* 2026-11-29: release clean-up: `DIAG3DS` gating audited per file (see "Checking the gating" above); the 3DS menu drawing had wrongly been put under `DIAG3DS` and was fixed in `38bc41a`.
* 2026-12-04: A15 (log lines of "Create new HD file...").
* 2026-12-05: A16 (Kickstart checksum log line of the WHDLoad installer).
* 2026-12-05: B4 (frame time zones, `zones (us/frame)` log line; `src/3ds/prof3ds.*`).
* 2026-12-05: B5 (display state in the snapshot dump) and the `fetch:` line / sprdma / decspr zones of B4.
* 2026-12-05: B4 `flong`/`fstep` zones and the `flush_display shifts` counter; `OPT` make variable, `OPT_LEVEL3DS` in the log banner (`src/main.cpp`) and the `diagnostics-O2` CI matrix entry (`.github/workflows/build.yml`) for an -O2/-O3 comparison (matrix entry removed on 2026-12-06; the banner define can stay); `OPT ?= -O3` itself is harmless.
* 2026-12-05: B4 `ffin`/`recspr`/`copwr` zones and the `sprites/copper (per frame)` line (counters in `record_sprite_1`, `record_sprite`, `decide_sprites`, `update_copper`; a `{ PROF_ZONE(..); x; }` wrapper around the record loop of `decide_sprites`, one around the closing `flush_display` of `update_fetch`).
* 2026-12-05: B4 changed after the first logs: CIA/disk zones dropped (their entries cost more than the work), `decide`/`fetch`/`copsync` zones added inside `hsync`.
* 2026-12-06: A17 (draw thread log lines, branch `drawthread`) and the thread filter of the B4 zone timer; CI matrix entries `release-drawthread` / `diagnostics-drawthread` (removed again the same day when the draw thread became the default: CI builds only `release` and `diagnostics`). Same day: A17 extended (longest wait, waits over 1 ms, state of the thread on a timeout) after the first device log.
* 2026-12-06: B6 (68k profile, palette/audio/event counters, `evt`/`spec`/`palcpy`/`audev`/`audfetch` zones, timing-corrected zone line) for the `diagnostics` build after the draw thread became the default.
