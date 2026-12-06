/*
 * uae3DSng - where does the 68k spend its time? (diagnostics builds only, see prof3ds.h and DEBUG_CHANGES.md B6)
 *
 * m68k_run() (m68k_cmn_intrf.cpp) calls pcprof_chunk() after every m68k_emulate() chunk (about 300 chunks a frame in a quiet
 * scene, 1300 in a busy one: a chunk ends at the next hardware event, normally the end of a line or an audio/copper event).
 * We note where the 68k stopped (its PC), how many 68k cycles the chunk ran and how many reads of custom-chip / CIA registers
 * it made (custom_wget_1, cia_bget/cia_wget count them in prof_polls). A busy-wait loop (waiting for vblank, a raster line or
 * the blitter) is a tiny loop that reads such a register over and over, so:
 *
 *   - a chunk with at least one register read per 40 (or per 100) 68k cycles is "poll-dense": almost certainly a wait loop,
 *     the share of all 68k cycles that run in such chunks is the most a wait-loop skipper could ever save;
 *   - the PC at the end of a chunk is a time-weighted sample of the whole program (the chunk ends are set by the hardware,
 *     not by the program), so the cycle-weighted histogram over 32 byte regions says where the 68k really sits; the code bytes
 *     of the top regions are logged so the loops can be disassembled afterwards.
 *
 * Cost: one hash lookup per chunk (about 0.1 us), counted in the `cpu` zone. Nothing here exists in a release build.
 */
#ifdef DIAG3DS

#include "prof3ds.h"
#include "log3ds.h"
#include "m68k/fame/fame.h"
#include <stdio.h>
#include <string.h>

unsigned prof_polls = 0;
unsigned prof_poll_custom[256];
unsigned prof_poll_cia[64];

#define HBITS	14
#define HSIZE	(1u << HBITS)
#define HMAXUSED	((HSIZE * 3) / 4)

struct region {
	unsigned key;		/* (pc >> 5) + 1, 0 = free */
	unsigned cycles;
	unsigned polls;
	unsigned chunks;
};

static region tab[HSIZE];
static unsigned used;
static unsigned long long tot_cycles, lost_cycles, dense40, dense100, tot_polls;
static unsigned tot_chunks;
static unsigned long long area_cycles[5];	/* chip < 2 MB, fast < 10 MB, slow C00000-DFFFFF, rom >= E00000, other */

static int area_of(unsigned pc)
{
	pc &= 0xFFFFFF;
	if (pc < 0x200000) return 0;
	if (pc < 0xA00000) return 1;
	if (pc >= 0xC00000 && pc < 0xE00000) return 2;
	if (pc >= 0xE00000) return 3;
	return 4;
}

void pcprof_chunk(unsigned pc, unsigned cycles, unsigned polls)
{
	unsigned key = (pc >> 5) + 1;
	unsigned h = (key * 2654435761u) >> (32 - HBITS);
	tot_cycles += cycles;
	tot_polls += polls;
	tot_chunks++;
	area_cycles[area_of(pc)] += cycles;
	if (polls) {
		if (polls * 40 >= cycles) dense40 += cycles;
		if (polls * 100 >= cycles) dense100 += cycles;
	}
	for (unsigned i = 0; i < 64; i++, h = (h + 1) & (HSIZE - 1)) {
		region &r = tab[h];
		if (r.key == key) { r.cycles += cycles; r.polls += polls; r.chunks++; return; }
		if (!r.key) {
			if (used >= HMAXUSED) break;
			r.key = key; r.cycles = cycles; r.polls = polls; r.chunks = 1; used++;
			return;
		}
	}
	lost_cycles += cycles;
}

static void log_code(unsigned start)
{
	char line[400];
	int n = snprintf(line, sizeof(line), "68k code from %06x:", start);
	for (unsigned a = start; a < start + 64 && n < (int) sizeof(line) - 8; a += 2)
		n += snprintf(line + n, sizeof(line) - n, " %04x", (unsigned) m68k_fetch(a) & 0xFFFF);
	log3ds("%s", line);
}

void pcprof_report(unsigned frames)
{
	if (!frames || !tot_chunks) return;
	unsigned long long cpf = tot_cycles / frames;
	if (!cpf) cpf = 1;
	log3ds("68k profile (per frame): %llu 68k cycles in %u chunks (%llu per chunk) | register reads by the 68k: %llu | cycles in poll-dense chunks (>= 1 custom/CIA register read per 40 cycles) %llu.%llu %%, (per 100 cycles) %llu.%llu %% | where the PC is: chip %llu %%, fast %llu %%, slow %llu %%, rom %llu %%, other %llu %%%s",
		cpf, tot_chunks / frames, tot_cycles / tot_chunks, tot_polls / frames,
		dense40 * 100 / tot_cycles, (dense40 * 1000 / tot_cycles) % 10, dense100 * 100 / tot_cycles, (dense100 * 1000 / tot_cycles) % 10,
		area_cycles[0] * 100 / tot_cycles, area_cycles[1] * 100 / tot_cycles, area_cycles[2] * 100 / tot_cycles, area_cycles[3] * 100 / tot_cycles, area_cycles[4] * 100 / tot_cycles,
		lost_cycles ? " (region table full: some cycles not in the list below)" : "");

	/* the 8 busiest 32 byte regions */
	unsigned top[8], ntop = 0;
	for (unsigned i = 0; i < HSIZE; i++) {
		if (!tab[i].key) continue;
		unsigned j;
		if (ntop < 8) j = ntop++;
		else if (tab[i].cycles > tab[top[7]].cycles) j = 7;
		else continue;
		top[j] = i;
		while (j > 0 && tab[top[j - 1]].cycles < tab[top[j]].cycles) { unsigned t = top[j]; top[j] = top[j - 1]; top[j - 1] = t; j--; }
	}
	char line[900];
	int n = snprintf(line, sizeof(line), "68k busiest 32-byte regions (share of 68k cycles / register reads per frame / chunks per frame):");
	for (unsigned k = 0; k < ntop; k++) {
		const region &r = tab[top[k]];
		n += snprintf(line + n, sizeof(line) - n, " %06x %llu.%llu%%/%llu/%u", (r.key - 1) << 5, (unsigned long long) r.cycles * 100 / tot_cycles, (unsigned long long) r.cycles * 1000 / tot_cycles % 10, (unsigned long long) r.polls / frames, r.chunks / frames);
	}
	log3ds("%s", line);
	for (unsigned k = 0; k < ntop && k < 3; k++) {
		unsigned start = ((tab[top[k]].key - 1) << 5) - 16;
		if ((start & 0xFFFFFF) < 0xB00000 || (start & 0xFFFFFF) >= 0xE00000) log_code(start);	/* not the CIA / custom address range */
	}

	/* the registers polled most */
	struct { unsigned cnt; int kind; unsigned idx; } best[5];
	memset(best, 0, sizeof(best));
	for (int kind = 0; kind < 2; kind++) {
		unsigned m = kind ? 64 : 256;
		for (unsigned i = 0; i < m; i++) {
			unsigned c = kind ? prof_poll_cia[i] : prof_poll_custom[i];
			if (!c) continue;
			int j = 4;
			if (best[j].cnt >= c) continue;
			best[j].cnt = c; best[j].kind = kind; best[j].idx = i;
			while (j > 0 && best[j - 1].cnt < best[j].cnt) { auto t = best[j]; best[j] = best[j - 1]; best[j - 1] = t; j--; }
		}
	}
	n = snprintf(line, sizeof(line), "68k registers read most (per frame):");
	for (int j = 0; j < 5 && best[j].cnt; j++) {
		if (best[j].kind) n += snprintf(line + n, sizeof(line) - n, " CIA(sel %u, reg %u) %u", best[j].idx / 16, best[j].idx % 16, best[j].cnt / frames);
		else n += snprintf(line + n, sizeof(line) - n, " DFF%03X %u", best[j].idx * 2, best[j].cnt / frames);
	}
	log3ds("%s", line);

	memset(tab, 0, sizeof(tab));
	used = 0; tot_cycles = lost_cycles = dense40 = dense100 = tot_polls = 0; tot_chunks = 0;
	memset(area_cycles, 0, sizeof(area_cycles));
	memset(prof_poll_custom, 0, sizeof(prof_poll_custom));
	memset(prof_poll_cia, 0, sizeof(prof_poll_cia));
}

#endif
