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
 *   fetch    update_fetch: the bitplane DMA / shifter emulation (also triggered by CPU register writes)
 *   copsync  sync_copper_with_cpu and compute_spcflag_copper at the end of a line (not the copper's own work: that is copper)
 *   vsync    vsync_handler (per-frame bookkeeping), without draw/flip/sleep
 *   copper   the copper (update_copper)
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
	PZ_OTHER, PZ_CPU, PZ_CUSTOM, PZ_HSYNC, PZ_DECIDE, PZ_FETCH, PZ_COPSYNC, PZ_VSYNC, PZ_COPPER, PZ_BLITTER, PZ_AUDIO,
	PZ_DRAW, PZ_PLANAR, PZ_HAM, PZ_SPRITE, PZ_LINE, PZ_FLIP, PZ_SLEEP,
	PZ_MAX
};

extern "C" unsigned long long svcGetSystemTick(void);   /* libctru; ticks of SYSCLOCK_ARM11 (268111856 Hz) */

extern int prof_cur;
extern unsigned long long prof_last;
extern unsigned long long prof_acc[PZ_MAX];
extern unsigned prof_cnt[PZ_MAX];

static inline int prof_enter(int z)
{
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

/* writes the `zones:` line for `frames` frames and clears the counters (sdlgfx.cpp, after the speed line) */
void prof_log_report(unsigned frames);

#else
#define PROF_ZONE(z)	((void)0)
#endif

#endif
