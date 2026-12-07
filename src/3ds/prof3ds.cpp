/*
 * uae3DSng - per-zone frame time (diagnostics builds only, see prof3ds.h and DEBUG_CHANGES.md B4)
 */
#ifdef DIAG3DS

#include "prof3ds.h"
#include "log3ds.h"
#include <stdio.h>
#include <string.h>
extern "C" {
#include <3ds/types.h>
#include <3ds/svc.h>
}

int prof_cur = PZ_OTHER;
unsigned long long prof_last = 0;
unsigned long long prof_acc[PZ_MAX];
unsigned prof_cnt[PZ_MAX];
unsigned prof_child[PZ_MAX];
unsigned prof_ctr[PC_MAX];
volatile unsigned long prof_skip_lo = 0, prof_skip_hi = 0;

#define TICKS_PER_SEC	268111856ULL

static const char *const zone_name[PZ_MAX] = {
	"other", "cpu", "custom", "hsync", "decide", "fetch", "flong", "fstep", "ffin", "sprdma", "decspr", "recspr", "copsync", "vsync", "copper", "copwr", "blitter", "audio", "audev", "audfetch", "palcpy", "evt", "spec", "v_evt", "v_pump", "v_uib", "v_dsync", "v_init", "v_flush", "v_log", "v_crash", "iskip", "bstep", "draw", "planar", "ham", "sprite", "line", "flip", "sleep"
};

/* cost of one svcGetSystemTick() call in ticks*1000 (measured once) */
static unsigned long long tick_cost_milli(void)
{
	static unsigned long long cost = 0;
	if (!cost) {
		const int n = 2000;
		unsigned long long t0 = svcGetSystemTick();
		for (int i = 0; i < n; i++) (void) svcGetSystemTick();
		unsigned long long t1 = svcGetSystemTick();
		cost = (t1 - t0) * 1000ULL / n;
		if (!cost) cost = 1;
	}
	return cost;
}

/* cost of one complete zone entry (prof_enter + prof_leave around an empty body) in ticks*1000, measured once. The tick read
 * of the entry splits the cost between the zone that is left (before the read) and the new zone (after it), the exit does the
 * same the other way round: so about half of it ends up in the zone entered and half in the zone around it. */
static unsigned long long zone_cost_milli(void)
{
	static unsigned long long cost = 0;
	if (!cost) {
		const int n = 2000;
		unsigned long long acc[PZ_MAX]; unsigned cnt[PZ_MAX], child[PZ_MAX];
		memcpy(acc, prof_acc, sizeof(acc)); memcpy(cnt, prof_cnt, sizeof(cnt)); memcpy(child, prof_child, sizeof(child));
		int cur = prof_cur; unsigned long long last = prof_last;
		unsigned long long t0 = svcGetSystemTick();
		for (int i = 0; i < n; i++) { PROF_ZONE(PZ_SPEC); }
		unsigned long long t1 = svcGetSystemTick();
		memcpy(prof_acc, acc, sizeof(acc)); memcpy(prof_cnt, cnt, sizeof(cnt)); memcpy(prof_child, child, sizeof(child));
		prof_cur = cur; prof_last = last;
		cost = (t1 - t0) * 1000ULL / n;
		if (!cost) cost = 1;
	}
	return cost;
}

void prof_log_report(unsigned frames)
{
	if (!frames) return;
	char line[1800];
	int n = 0;
	unsigned long long total = 0, enters = 0;
	for (int z = 0; z < PZ_MAX; z++) { total += prof_acc[z]; enters += prof_cnt[z]; }
	unsigned long long cost = tick_cost_milli();
	n += snprintf(line + n, sizeof(line) - n, "zones (us/frame):");
	for (int z = 0; z < PZ_MAX; z++) {
		unsigned long long us = prof_acc[z] * 1000000ULL / TICKS_PER_SEC / frames;
		n += snprintf(line + n, sizeof(line) - n, " %s %llu", zone_name[z], us);
		if (z == PZ_CPU || z == PZ_CUSTOM || z == PZ_FETCH || z == PZ_FLONG || z == PZ_FSTEP || z == PZ_FFIN || z == PZ_RECSPR || z == PZ_COPPER || z == PZ_COPWR || z == PZ_BLITTER || z == PZ_AUDIO || z == PZ_AUDEV || z == PZ_AUDFETCH || z == PZ_PALCPY || z == PZ_EVT || z == PZ_SPEC || z == PZ_VPUMP || z == PZ_ISKIP || z == PZ_BSTEP)
			n += snprintf(line + n, sizeof(line) - n, "(%u)", prof_cnt[z] / frames);
	}
	/* every zone entry and exit reads the tick once: 2 reads per entry */
	unsigned long long ovh_us = enters * 2ULL * cost / 1000ULL * 1000000ULL / TICKS_PER_SEC / frames;
	n += snprintf(line + n, sizeof(line) - n, ", total %llu, %llu zone entries/frame (about %llu us of it is the timing itself, one tick read = %llu.%02llu us)\n",
		total * 1000000ULL / TICKS_PER_SEC / frames, enters / frames, ovh_us,
		cost * 1000000ULL / TICKS_PER_SEC / 1000ULL, (cost * 100000000ULL / TICKS_PER_SEC / 1000ULL) % 100ULL);
	log3ds("%s", line);
	{	/* the same with the timing taken out: every entry costs `zone` ticks (see zone_cost_milli), half of it lands in the zone entered and half in the zone it was entered from */
		unsigned long long zc = zone_cost_milli();
		n = snprintf(line, sizeof(line), "zones without the timing (us/frame; one zone entry = %llu.%02llu us, half of it counted in the zone entered, half in the one around it):", zc * 1000000ULL / TICKS_PER_SEC / 1000ULL, (zc * 100000000ULL / TICKS_PER_SEC / 1000ULL) % 100ULL);
		for (int z = 0; z < PZ_MAX; z++) {
			if (z == PZ_SLEEP || z == PZ_FLIP) continue;
			long long ticks = (long long) prof_acc[z] - (long long) ((prof_cnt[z] + (unsigned long long) prof_child[z]) * zc / 2000ULL);
			long long us = ticks * 1000000LL / (long long) TICKS_PER_SEC / (long long) frames;
			if (z != PZ_OTHER && !(z >= PZ_VEVT && z <= PZ_BSTEP) && us < 30 && us > -30) continue;
			n += snprintf(line + n, sizeof(line) - n, " %s %lld(%u+%u)", zone_name[z], us, prof_cnt[z] / frames, prof_child[z] / frames);
		}
		n += snprintf(line + n, sizeof(line) - n, "   [name time(entries+entries made from it)]");
		log3ds("%s", line);
	}
	log3ds("fetch (per frame): update_fetch %u calls over %u clocks | one-by-one steps %u before + %u after the fast path (first blocks done at once instead: %u, idle clocks done at once instead: %u in %u runs) | fast path %u times over %u clocks | fast path refused: past plfstop %u, ddf changed %u, dma off %u, not at unit start %u, scroll delay differs %u, plane count differs %u, short %u | flush_display shifts %u",
		prof_ctr[PC_FETCH_CALLS] / frames, prof_ctr[PC_FETCH_CYCLES] / frames, prof_ctr[PC_ONE_PRE] / frames, prof_ctr[PC_ONE_TAIL] / frames, prof_ctr[PC_BUNDLE] / frames, prof_ctr[PC_IDLE_CLOCKS] / frames, prof_ctr[PC_IDLE_RUNS] / frames,
		prof_ctr[PC_LONG] / frames, prof_ctr[PC_LONG_CYCLES] / frames, prof_ctr[PC_NO_PLFSTOP] / frames, prof_ctr[PC_NO_DDFCHG] / frames,
		prof_ctr[PC_NO_DMA] / frames, prof_ctr[PC_NO_ALIGN] / frames, prof_ctr[PC_NO_DELAY] / frames, prof_ctr[PC_NO_NRPLANES] / frames, prof_ctr[PC_NO_COUNT] / frames, prof_ctr[PC_FLUSH] / frames);
	log3ds("sprites/copper (per frame): decide_sprites past the early return %u | sprites recorded %u, attached %u | pixel loop iterations %u | copper loop steps (2 clocks each) %u, register writes %u",
		prof_ctr[PC_SPR_CALLS] / frames, prof_ctr[PC_SPR_REC] / frames, prof_ctr[PC_SPR_ATT] / frames, prof_ctr[PC_SPR_PIX] / frames,
		prof_ctr[PC_COP_STEPS] / frames, prof_cnt[PZ_COPWR] / frames);
	log3ds("colours/audio/events (per frame): colour writes that changed a colour %u (by the copper %u), unchanged %u, recorded %u, colour table copies %u (%u us, %u ns each) | audio: update_audio calls %u (register writes %u), audio events %u, channel steps %u, samples %u, fetch_audio %u | events dispatched: hsync %u, copper %u, audio %u, cia %u, blitter %u, disk %u (dispatch loop entries %u)",
		prof_ctr[PC_COL_CHG] / frames, prof_ctr[PC_COL_COP] / frames, prof_ctr[PC_COL_SAME] / frames, prof_ctr[PC_COL_REC] / frames,
		prof_cnt[PZ_PALCPY] / frames, (unsigned) (prof_acc[PZ_PALCPY] * 1000000ULL / TICKS_PER_SEC / frames), prof_cnt[PZ_PALCPY] ? (unsigned) (prof_acc[PZ_PALCPY] * 1000000000ULL / TICKS_PER_SEC / prof_cnt[PZ_PALCPY]) : 0,
		prof_cnt[PZ_AUDIO] / frames, prof_ctr[PC_AUD_REGW] / frames, prof_cnt[PZ_AUDEV] / frames, prof_ctr[PC_AUD_HDL] / frames, prof_ctr[PC_AUD_SMP] / frames, prof_cnt[PZ_AUDFETCH] / frames,
		prof_ctr[PC_EVT0] / frames, prof_ctr[PC_EVT0 + 1] / frames, prof_ctr[PC_EVT0 + 2] / frames, prof_ctr[PC_EVT0 + 3] / frames, prof_ctr[PC_EVT0 + 4] / frames, prof_ctr[PC_EVT0 + 5] / frames, prof_cnt[PZ_EVT] / frames);
	pcprof_report(frames);
	{	/* what a svcSleepThread(1) costs while the emulation runs: the SDL driver does one at the start of every event pump (v_pump) */
		static int measured = 0;
		if (!measured) {
			const int n = 20;
			measured = 1;
			unsigned long long t0 = svcGetSystemTick();
			for (int i = 0; i < n; i++) svcSleepThread(1);
			unsigned long long t1 = svcGetSystemTick();
			for (int i = 0; i < n; i++) svcSleepThread(0);
			unsigned long long t2 = svcGetSystemTick();
			log3ds("svcSleepThread: (1) takes %llu us, (0) takes %llu us (average of %d calls each, measured once while the emulation runs)",
				(t1 - t0) * 1000000ULL / TICKS_PER_SEC / n, (t2 - t1) * 1000000ULL / TICKS_PER_SEC / n, n);
		}
	}
	prof_last = svcGetSystemTick();		/* the time this report took is not part of the next frame */
	memset(prof_child, 0, sizeof(prof_child));
	memset(prof_acc, 0, sizeof(prof_acc));
	memset(prof_cnt, 0, sizeof(prof_cnt));
	memset(prof_ctr, 0, sizeof(prof_ctr));
}

#endif
