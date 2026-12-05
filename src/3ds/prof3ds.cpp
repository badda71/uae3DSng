/*
 * uae3DSng - per-zone frame time (diagnostics builds only, see prof3ds.h and DEBUG_CHANGES.md B4)
 */
#ifdef DIAG3DS

#include "prof3ds.h"
#include "log3ds.h"
#include <stdio.h>
#include <string.h>

int prof_cur = PZ_OTHER;
unsigned long long prof_last = 0;
unsigned long long prof_acc[PZ_MAX];
unsigned prof_cnt[PZ_MAX];

#define TICKS_PER_SEC	268111856ULL

static const char *const zone_name[PZ_MAX] = {
	"other", "cpu", "custom", "hsync", "decide", "fetch", "copsync", "vsync", "copper", "blitter", "audio", "draw", "planar", "ham", "sprite", "line", "flip", "sleep"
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

void prof_log_report(unsigned frames)
{
	if (!frames) return;
	char line[600];
	int n = 0;
	unsigned long long total = 0, enters = 0;
	for (int z = 0; z < PZ_MAX; z++) { total += prof_acc[z]; enters += prof_cnt[z]; }
	unsigned long long cost = tick_cost_milli();
	n += snprintf(line + n, sizeof(line) - n, "zones (us/frame):");
	for (int z = 0; z < PZ_MAX; z++) {
		unsigned long long us = prof_acc[z] * 1000000ULL / TICKS_PER_SEC / frames;
		n += snprintf(line + n, sizeof(line) - n, " %s %llu", zone_name[z], us);
		if (z == PZ_CPU || z == PZ_CUSTOM || z == PZ_FETCH || z == PZ_COPPER || z == PZ_BLITTER || z == PZ_AUDIO)
			n += snprintf(line + n, sizeof(line) - n, "(%u)", prof_cnt[z] / frames);
	}
	/* every zone entry and exit reads the tick once: 2 reads per entry */
	unsigned long long ovh_us = enters * 2ULL * cost / 1000ULL * 1000000ULL / TICKS_PER_SEC / frames;
	n += snprintf(line + n, sizeof(line) - n, ", total %llu, %llu zone entries/frame (about %llu us of it is the timing itself, one tick read = %llu.%02llu us)\n",
		total * 1000000ULL / TICKS_PER_SEC / frames, enters / frames, ovh_us,
		cost * 1000000ULL / TICKS_PER_SEC / 1000ULL, (cost * 100000000ULL / TICKS_PER_SEC / 1000ULL) % 100ULL);
	log3ds("%s", line);
	memset(prof_acc, 0, sizeof(prof_acc));
	memset(prof_cnt, 0, sizeof(prof_cnt));
}

#endif
