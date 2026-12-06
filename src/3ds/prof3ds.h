/*
 * uae3DSng - where does the time of a frame go? (diagnostics builds only, see DEBUG_CHANGES.md B4)
 *
 * The `speed:` line says how long an average frame takes and splits off drawing and the screen flip; everything else
 * is "emu". The `zones:` line that follows it (written by prof_log_report()) splits "emu" up further:
 *
 *   cpu      the 68k core itself (FAME: instruction execution, memory access, no custom-chip register access)
 *   custom   CPU accesses to custom-chip registers (writes: decide_line/decide_fetch, copper sync, ...), not the blitter/copper work they trigger
 *   hsync    hsync_handler: what is left of the per-line work after the parts below (collisions, CIA, floppy, ...)
 *   decide   finish_decisions/reset_decisions at the end of a line (display window, sprites, colour table) without the fetch below
 *   fetch    update_fetch: the bitplane DMA / shifter emulation (also triggered by CPU register writes), without the two parts below
 *   flong    do_long_fetch, the fast path of update_fetch (whole fetch units at once)
 *   fstep    ONE_FETCH loops of update_fetch: the one-clock-at-a-time steps before and after the fast path (and all of them when it is refused)
 *   ffin     the end of update_fetch: finish_final_fetch at the line end, or the closing flush_display of an update that stops in mid-line
 *   sprdma   do_sprites: sprite DMA (the 8 sprites' fetches of one line), wherever it is called from
 *   decspr   decide_sprites: looking for the sprites that start in the part of the line since the last call (not recording or drawing them)
 *   recspr   record_sprite: expanding the data of one sprite of a line into the pixel buffer (not drawing it: that is `sprite`)
 *   copsync  sync_copper_with_cpu and compute_spcflag_copper at the end of a line (not the copper's own work: that is copper)
 *   vsync    vsync_handler (per-frame bookkeeping), without draw/flip/sleep
 *   copper   the copper (update_copper): the 2-clock stepping and the instruction decoding, without the register writes below
 *   copwr    the register writes the copper performs (custom_wput_1 from perform_copper_write: colour changes, BPLCON..., decide_line they cause)
 *   blitter  the blitter (do_blitter, blitter_handler, blitter_do_partial; with "Blitter: immediate" the whole blit)
 *   audio    update_audio/fetch_audio/audio_evhandler (Paula + the sample generation behind it)
 *   draw     bitplanes -> screen (finish_drawing_frame): the part that is none of the following four
 *   planar   bitplanes -> chunky pixels (pfield_doline)
 *   ham      HAM decoding
 *   sprite   sprites drawn into the line
 *   line     chunky pixels -> 16 bit screen line (palette lookup, hires shrink/stretch, fill)
 *   flip     SDL_Flip
 *   sleep    the frame limiter's usleep (idle time)
 *   other    everything else: the m68k_run loop, event dispatch, specialties, ...
 *
 * The zones are exclusive (a nested zone is subtracted from the one around it) and add up to the whole frame time
 * including the sleep. Each zone entry and exit reads the system tick (svcGetSystemTick, one SVC call), which costs
 * time itself: the `zones:` line says how many ticks a frame needed and what that costs, so the numbers can be judged
 * (the frame times of a diagnostics build are a bit higher than those of a release build).
 *
 * In a release build PROF_ZONE() is empty: no code, no data.
 */
#ifndef PROF3DS_H
#define PROF3DS_H

#ifdef DIAG3DS

enum {
	PZ_OTHER, PZ_CPU, PZ_CUSTOM, PZ_HSYNC, PZ_DECIDE, PZ_FETCH, PZ_FLONG, PZ_FSTEP, PZ_FFIN, PZ_SPRDMA, PZ_DECSPR, PZ_RECSPR, PZ_COPSYNC, PZ_VSYNC, PZ_COPPER, PZ_COPWR, PZ_BLITTER, PZ_AUDIO,
	PZ_DRAW, PZ_PLANAR, PZ_HAM, PZ_SPRITE, PZ_LINE, PZ_FLIP, PZ_SLEEP,
	PZ_MAX
};

extern "C" unsigned long long svcGetSystemTick(void);   /* libctru; ticks of SYSCLOCK_ARM11 (268111856 Hz) */

extern int prof_cur;
extern unsigned long long prof_last;
extern unsigned long long prof_acc[PZ_MAX];
extern unsigned prof_cnt[PZ_MAX];

/* stack range of a thread whose zones are not recorded (the draw thread, drawthread.cpp: the zone state below is not thread safe;
 * its time shows as `dthread` in the speed line instead). Empty (lo == hi) unless that thread runs. */
extern volatile unsigned long prof_skip_lo, prof_skip_hi;

static inline int prof_enter(int z)
{
	unsigned long sp = (unsigned long)__builtin_frame_address(0);
	if (sp - prof_skip_lo < prof_skip_hi - prof_skip_lo)
		return -1;
	unsigned long long t = svcGetSystemTick();
	if (!prof_last) prof_last = t;
	prof_acc[prof_cur] += t - prof_last;
	prof_last = t;
	int prev = prof_cur;
	prof_cur = z;
	prof_cnt[z]++;
	return prev;
}

static inline void prof_leave(int prev)
{
	if (prev < 0)
		return;
	unsigned long long t = svcGetSystemTick();
	prof_acc[prof_cur] += t - prof_last;
	prof_last = t;
	prof_cur = prev;
}

/* enters a zone for the rest of the enclosing block, leaves it on every way out (return included) */
struct ProfZone {
	int prev;
	explicit ProfZone(int z) : prev(prof_enter(z)) {}
	~ProfZone() { prof_leave(prev); }
};
#define PROF_ZONE(z)	ProfZone prof_zone_guard(z)

/* event counters for the `fetch:` line (counted where PROF_COUNT/PROF_ADD stand, cleared by prof_log_report) */
enum {
	PC_FETCH_CALLS,		/* update_fetch calls that got past the early return */
	PC_FETCH_CYCLES,	/* colour clocks they had to cover (until - last_fetch_hpos) */
	PC_ONE_PRE,		/* ONE_FETCH steps before the fast path (aligning to a plane-0 fetch) */
	PC_ONE_TAIL,		/* ONE_FETCH steps after it (or all of them if the fast path was not taken) */
	PC_LONG,		/* do_long_fetch calls (the fast path) */
	PC_LONG_CYCLES,		/* colour clocks they covered */
	PC_NO_PLFSTOP,		/* fast path refused: already past the end of the fetch (passed_plfstop) */
	PC_NO_DDFCHG,		/* ... DDFSTRT/DDFSTOP written on this or the previous line (ddf_change) */
	PC_NO_DMA,		/* ... bitplane DMA off */
	PC_NO_ALIGN,		/* ... fetch cycle not at the start of a fetch unit */
	PC_NO_DELAY,		/* ... scroll delay (BPLCON1) differs from the one in use */
	PC_NO_NRPLANES,		/* ... number of planes differs from the one of the line so far */
	PC_NO_COUNT,		/* ... fewer clocks left than one fetch start */
	PC_FLUSH,		/* flush_display calls that shifted pixels out (toscr_0) */
	PC_SPR_CALLS,		/* decide_sprites calls that got past the early return (a sprite armed, not yet decided up to this point) */
	PC_SPR_REC,		/* sprites recorded (record_sprite calls) */
	PC_SPR_PIX,		/* iterations of the pixel loop of record_sprite_1 (up to the last non-transparent pixel of each 16 pixel word) */
	PC_SPR_ATT,		/* recorded sprites with the attach bit (the extra pass over the whole sprite width) */
	PC_COP_STEPS,		/* iterations of the 2-clock loop of update_copper */
	PC_MAX
};
extern unsigned prof_ctr[PC_MAX];
#define PROF_COUNT(c)	(prof_ctr[c]++)
#define PROF_ADD(c, n)	(prof_ctr[c] += (unsigned)(n))

/* writes the `zones:` line for `frames` frames and clears the counters (sdlgfx.cpp, after the speed line) */
void prof_log_report(unsigned frames);

#else
#define PROF_ZONE(z)	((void)0)
#define PROF_COUNT(c)	((void)0)
#define PROF_ADD(c, n)	((void)0)
#endif

#endif
