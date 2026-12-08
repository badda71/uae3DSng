/* Skipping of 68k wait loops
 *
 * Most games spend the biggest part of their 68k time in tiny loops that wait for something: the vertical blank interrupt to clear a
 * flag, the blitter to finish, a fire button. Every iteration costs the host the same as any other 68k code, and nothing changes in
 * the emulated machine, apart from the time that passes. This file finds such loops and does the iterations in one step.
 *
 * How a loop is found: m68k_run() calls idleskip_emulate() instead of m68k_emulate() for every chunk of 68k time (the time up to the next
 * hardware event, a hundred to a few hundred 68k cycles). When the registers are the same at the start of three chunks in a row and the PC
 * stays in a small area, the next instructions are run one by one ("probe"), with all memory accesses noted (famec_probe_begin()), until
 * the CPU is again in exactly the same state as at the start: registers, PC and SR. That is one iteration. The loop is only accepted if
 *   - no exception or interrupt was taken, and nothing but plain memory, CIA port registers (PRA/PRB, byte reads), the ICR of the CIAs
 *     (byte reads, found 0) and the registers DMACONR, INTENAR and INTREQR (byte or word reads) was read, and nothing but plain memory was
 *     written,
 *   - the iteration did not write into its own code and did not change any memory it had read (so the next iteration reads the same),
 *   - the hardware events did not run in it (the only thing that moves the time inside a chunk are the waits of the CIA accesses),
 *   - it is small: at most 24 instructions in less than 128 bytes of code, at most 8 different reads and 8 writes.
 * Everything such an iteration does is then known: its length in 68k cycles, the waits of the CIA, the values it reads and what it writes.
 * The 68k is deterministic: when it is again at the same place with the same registers, and everything the loop reads has the same value,
 * the next iteration does exactly the same. So at the start of a chunk (or right after the probe) the reads are looked at again (memory,
 * CIA, custom registers: they are read without any side effect), and when they still give the same values, k iterations are skipped:
 *   - the writes of the loop are done (they do not change from iteration to iteration),
 *   - the time of the chunk is shortened by k times the length of the iteration, the CIA does the waits of k times its accesses
 *     (cia_idle_waits()),
 *   - the rest of the chunk (more than 0 and at most one iteration) is run normally, so the chunk ends in the same place as it does without skipping.
 * Nothing is skipped over a hardware event: the k are limited so that the time stays before the next event, as it does in the same
 * chunk without skipping, and an interrupt that is pending (and would be taken) switches this off for the chunk.
 *
 * Up to four loops are remembered (one entry each, with the values they read when they were probed). A loop that is probed again with other
 * values in memory (a word that an interrupt counts down: it is another value every frame) replaces its own entry, not the oldest one
 * (same_loop()), otherwise every chunk would try all of the stale entries of the same loop first.
 *
 * The ICR of a CIA (a wait for a timer: `btst #0,$bfdd00 / beq.s`): a read clears it, so a read that finds flags is not the same as the next
 * one, and such a read is never skipped (cia_idle_peek() gives -1 for an ICR that is not 0: the probe does not accept the loop, and the re-check
 * of a known loop fails, so the iteration that finds the flag is run for real). A read that finds it 0 changes nothing: it clears what is 0 and
 * raises no interrupt (ReadCIA, RethinkICR). The flags are only set at events: a timer that runs out (ev_cia: CIA_update() flags an underflow
 * only at the time of that event), the TOD and the keyboard (at the event of the line), the index of the disk. Nothing is skipped over an event
 * (the k are limited so that the time stays before nextevent), so all the reads of the skipped iterations find the ICR 0, as they do without
 * skipping. The waits of the CIA accesses are done like for PRA/PRB (cia_idle_waits()).
 *
 * Word reads of DMACONR, INTENAR and INTREQR (`move.w $1e(a6),d0 / and.w d1,d0 / beq.s`: the usual wait for the vertical blank interrupt)
 * differ from byte reads in one thing: they bring the copper up to date to the hpos of the 68k first (custom_wget(), sync_copper_with_cpu():
 * the copper does what it had to do until now, a copper interrupt - a write to INTREQ - is one of the things), a byte read does not. The
 * time stands still for the 68k inside a chunk, so the hpos is the same for all the reads of it, and only the first read does something;
 * that is why such a loop is not skipped from the start of the chunk. One iteration is run for real first (word_chunk()), and what the
 * registers give is looked at after it. After it the reads of the iterations that are skipped bring the copper up to date for the same
 * hpos again, which does nothing (custom_word_idle(): 0 when the copper event would be taken off and scheduled again).
 *
 * Waits for the beam (loops whose only reads of the custom chips are VPOSR/VHPOSR, byte, word or long, and that write nothing) are skipped in
 * another way, because the registers of such a loop have the position of the beam in them, which is another one at the start of every chunk
 * (see beam_chunk()): at the start of a chunk in the loop, one iteration is run for real and has to be the one the probe saw. The beam does
 * not move for the 68k inside a chunk, so the iterations after it read the same and do the same, and are skipped (skip_beam()). The only
 * thing that moves the time inside a chunk is the hack in custom_wget_1() for Kickstart 3 and 4 (a read of VHPOSR that gives the same value as
 * the last one takes 1 unit of time): custom_beam_room() says how many such reads fit before the hpos changes (and 0 when the copper would
 * have to be brought up to date differently by one of the reads), custom_beam_reads() does the time of the skipped ones.
 *
 * Not skipped: loops that read timers or the TOD of the CIAs, an ICR that is not 0, the disk or the joystick/pot registers, other registers
 * of the custom chips than the five of the last paragraphs, a wait for the beam that also reads one of the other three, loops with a
 * counter in memory or in registers (dbf), loops that write the chips and call routines far away, loops that write anything (also memory) while
 * they wait for the beam, loops that read VHPOSR twice per iteration, a wait for a value of the hpos (the registers are another ones at every
 * chunk start, so the probe is not started).
 *
 * The CPU speed (7, 14, 28, 56 MHz): the core gives a chunk of n machine cycles n << speed CPU cycles (io_cycle_counter), every instruction
 * takes its CPU cycles off, and only at the end of the chunk the cycles that were used are turned back into machine cycles, rounded up
 * once (finish_emulate). So everything here is counted in CPU cycles, the unit of the core's counter: the length of an iteration, the time
 * the probe has used, the time that is left. A skip takes k iterations off the CPU cycles of the chunk and m68k_emulate_ex() runs the rest
 * (with the chunk's n for the end), so that the machine cycles that the chunk adds are exactly those of the chunk without skipping.
 *
 * The result is the same as without skipping, except for one thing: the value last read from the custom chip bus (last_custom_value) when
 * the chunk ends in the part that was skipped. It only matters for reads of registers that cannot be read. */

#include <string.h>
#include "m68k/fame/fame.h"
#include "idleskip.h"
#include "prof3ds.h"

extern int mainMenu_idleSkip;
extern int mainMenu_CPU_speed;
extern unsigned long currcycle, nextevent;

idleskip_stats_t idleskip_stats;
unsigned idleskip_access_count;

#define IL_MAXB      24       /* instructions of one iteration */
#define IL_MAXR      8        /* different reads of one iteration */
#define IL_MAXCODE   128      /* bytes of code that are looked at */
#define IL_ENTRIES   4        /* loops that are remembered */
#define IL_MINBUDGET 40       /* chunks shorter than this are run as they are (cycles) */
#define IL_SAME      2        /* chunks in a row that start in the same state before the loop is looked at */
#define IL_MAXBACKOFF 512     /* chunks between two probes at most, when the probes find nothing */

enum { RD_MEM = 0, RD_CIA = 1, RD_CUSTOM = 2, RD_BEAM = 3 };

struct il_read  { unsigned addr, val; unsigned char size, kind; };
struct il_write { unsigned addr, val; unsigned char size; };

struct il_entry
{
	int valid;
	unsigned nb;                           /* instruction boundaries of the iteration */
	unsigned bpc[IL_MAXB];                 /* ... PC, SR and registers (D0-D7, A0-A7) there */
	unsigned short bsr[IL_MAXB];
	unsigned bregs[IL_MAXB][16];
	unsigned p;                            /* cycles of an iteration */
	unsigned ncia;                         /* accesses to the CIA in an iteration (every one waits for the next CIA clock) */
	unsigned nr, nw;
	int beam;                              /* the loop reads VPOSR/VHPOSR (a wait for the beam): see beam_chunk() */
	unsigned n006;                         /* reads of VHPOSR in an iteration (the hack of custom_wget_1() makes every repeated one take 1 unit of time) */
	unsigned nacc;                         /* accesses to custom chip registers in an iteration */
	unsigned wsync;                        /* word reads of DMACONR (bit 0), INTENAR (1), INTREQR (2): they bring the copper up to date (word_chunk()) */
	struct il_read r[IL_MAXR];
	struct il_write w[FAMEC_PROBE_MAXW];
	unsigned code_addr, code_len;
	unsigned short code[IL_MAXCODE / 2];
	unsigned stamp;
#ifdef DIAG3DS
	unsigned fails, skips;                 /* diagnostics: failed re-checks and skips since the last report */
#endif
};

static struct il_entry entries[IL_ENTRIES];
static struct il_entry scratch;
static unsigned stamp_counter;

/* the time of the skip's own work (not the 68k instructions it runs) is the zone `iskip` of the diagnostics build: it is entered at the
 * start of a chunk and left before the instructions are run (try_skip, probe and idleskip_emulate leave it where they call the core) */
PROF_VAR (iskip_pv);
/* the real iterations of a wait for the beam (beam_chunk()): zone `bstep` */
PROF_VAR (bstep_pv);

#ifdef DIAG3DS
static idleskip_diag_t dg;
#define DG(x) (x)
/* kind: 0 memory read gave another value, 1 CIA, 2 custom register, 3 memory could not be read as plain memory */
static void diag_fail (struct il_entry *e, const struct il_read *rd, unsigned now, int kind)
{
	idleskip_fail_t *f = kind == 1 ? &dg.last_cia : kind == 2 ? &dg.last_custom : &dg.last_mem;
	if (kind == 0) dg.f_mem++; else if (kind == 1) dg.f_cia++; else if (kind == 2) dg.f_custom++; else dg.f_peek++;
	f->pc = e->bpc[0]; f->addr = rd->addr; f->rec = rd->val; f->now = now; f->size = rd->size;
	e->fails++;
}

const char *const idleskip_rej_name[IR_COUNT] =
{
	"probe: more than 24 instructions, or the time of the chunk ran out",       /* addr: PC of the last instruction, size: instructions, value: CPU cycles */
	"probe: a write to a chip register or to memory that is not plain",         /* (same) */
	"probe: an exception or interrupt was taken",
	"probe: an interrupt is pending or the CPU is halted",
	"too many reads or writes (addr: reads, size: writes, value: CPU cycles)",
	"an event ran inside the iteration",
	"a read that is not skipped over (a word of a CIA, a custom register that is not DMACONR, INTENAR or INTREQR, a chip that is neither)",
	"a read of a CIA register that is not PRA, PRB or an ICR that is 0, or it gave another value than in the probe",
	"a read of a custom register that gave another value than in the probe",
	"the same place gave two values in one iteration (an ICR that was not 0, a counter)",
	"more than 8 different reads",
	"its own writes change what it reads",
	"reads of the custom chips and of the CIAs in one iteration",
	"reads of the custom chips and the time moved (addr: CPU cycles)",
	"a wait for the beam that writes, reads VHPOSR twice or reads DMACONR, INTENAR or INTREQR as a word",
	"the code is too long, crosses a 64K page or is written by the loop",
};

/* a loop that was not accepted: counts the reason and keeps the last one. Returns 0 */
static int rej (int kind, const struct il_entry *e, unsigned addr, unsigned size, unsigned val)
{
	idleskip_rej_t *r = &dg.rej[kind];
	r->n++; r->pc = e->bpc[0]; r->addr = addr; r->size = size; r->val = val;
	return 0;
}
#define REJ(kind, addr, size, val) return rej (kind, e, addr, size, val)
#else
#define DG(x) ((void) 0)
#define REJ(kind, addr, size, val) return 0
#endif

static struct
{
	unsigned regs[16], pc;    /* the registers and PC at the start of the last chunk */
	int same, backoff, fails;
} st;


static void get_regs (const M68K_CONTEXT *c, unsigned *d)
{
	int i;
	for (i = 0; i < 8; i++)
	{
		d[i] = c->dreg[i].D;
		d[8 + i] = c->areg[i].D;
	}
}

static int same_regs (const M68K_CONTEXT *c, const unsigned *d)
{
	int i;
	for (i = 0; i < 8; i++)
		if (c->dreg[i].D != d[i] || c->areg[i].D != d[8 + i])
			return 0;
	return 1;
}

/* Is the loop that was just probed (b) the one of an entry that is known (a)? That is the case when it goes through the same states: a loop
 * that waits for a counter that something else counts down is probed again and again, every time with another value in memory, and the
 * entries would all be the same loop with other values (and every chunk would try every one of them). The new one is the better one. */
static int same_loop (const struct il_entry *a, const struct il_entry *b)
{
	unsigned i, j;
	if (!a->valid || a->nb != b->nb || a->p != b->p || a->beam != b->beam)
		return 0;
	if (a->beam)
	{
		/* the registers of such a loop have the value of the beam in them: it is the same loop when the instructions are */
		if (a->code_addr != b->code_addr || a->code_len != b->code_len || memcmp (a->code, b->code, a->code_len) != 0)
			return 0;
		for (i = 0; i < b->nb; i++)
			if (a->bpc[i] != b->bpc[i])
				return 0;
		return 1;
	}
	for (i = 0; i < b->nb; i++)
	{
		for (j = 0; j < a->nb; j++)
			if (a->bpc[j] == b->bpc[i] && a->bsr[j] == b->bsr[i] && memcmp (a->bregs[j], b->bregs[i], sizeof a->bregs[j]) == 0)
				break;
		if (j == a->nb)
			return 0;
	}
	return 1;
}

/* Is there an interrupt that the CPU is going to take? (the highest pending level decides, like in interrupt_chk__ of the core) */
static int irq_pending (const M68K_CONTEXT *c)
{
	unsigned mask = (c->sr >> 8) & 7;
	int n;
	for (n = 7; n >= 1; n--)
		if (c->interrupts[0] & (1u << n))
			return n == 7 || (unsigned) n > mask;
	return 0;
}


/* The rest of a chunk of cycles machine cycles of which the CPU has done used CPU cycles (the time is not in cycles_counter: it is cc0 there) */
static void run_rest (M68K_CONTEXT *c, unsigned cc0, unsigned cycles, unsigned used)
{
	int left = (int) ((cycles << mainMenu_CPU_speed) - used);

	c->cycles_counter = cc0;
	if (left > 0)
		m68k_emulate_ex (cycles, left);
	else
		c->cycles_counter = cc0 + cycles - (left >> mainMenu_CPU_speed);   /* what finish_emulate() adds */
}


/* Are the code and the reads of this entry as they were when it was probed? (what a beam read gives is not looked at: it is another value
 * every time; with custom = 0 the custom registers are not looked at either: the word reads of word_chunk() bring the copper up to date, and what
 * they give is what it is after that) */
static int recheck (struct il_entry *e, int custom)
{
	unsigned i;

	if (memcmp (famec_code_ptr (e->code_addr), e->code, e->code_len) != 0)
	{
		e->valid = 0;
		idleskip_stats.reval_fail++;
		DG (dg.f_code++);
		DG (e->fails++);
		return 0;
	}
	for (i = 0; i < e->nr; i++)
	{
		unsigned v;
		int now;
		const struct il_read *rd = &e->r[i];
		switch (rd->kind)
		{
		case RD_MEM:
			if (!famec_peek (rd->addr, rd->size, &v))
			{
				DG (diag_fail (e, rd, ~0u, 3));
				goto changed;
			}
			if (v != rd->val)
			{
				DG (diag_fail (e, rd, v, 0));
				goto changed;
			}
			break;
		case RD_CIA:
			now = cia_idle_peek (rd->addr);
			if (now != (int) rd->val)
			{
				DG (diag_fail (e, rd, (unsigned) now, 1));
				goto changed;
			}
			break;
		case RD_BEAM:
			break;
		default:
			if (!custom)
				break;
			now = custom_idle_peek (rd->addr, rd->size);
			if (now != (int) rd->val)
			{
				DG (diag_fail (e, rd, (unsigned) now, 2));
				goto changed;
			}
			break;
		}
	}
	return 1;

changed:
	idleskip_stats.reval_fail++;
	return 0;
}


/* The loop of a beam entry: the CPU is in the state it was in at the start of an iteration, which was run (used CPU cycles of the chunk
 * are used up), and everything it did was what the probe saw. The beam does not move for the 68k inside a chunk (see custom_beam_room()),
 * so the next iterations read the same as this one and do the same. Skips as many as fit; returns 0 when none (the caller runs the rest). */
static int skip_beam (struct il_entry *e, M68K_CONTEXT *c, unsigned cycles, unsigned used)
{
	unsigned left, k, room;

	left = (cycles << mainMenu_CPU_speed) - used;
	if ((int) left < 2)
		return 0;
	k = (left - 1) / e->p;
	room = custom_beam_room ();
	if (room == 0)
	{
		DG (dg.no_room++);
		return 0;
	}
	if (e->n006 && k > room / e->n006)
		k = room / e->n006;       /* after this many reads the hpos is another one: the next ones are run */
	if (k == 0)
	{
		DG (dg.no_k++);
		return 0;
	}
	custom_beam_reads (k * e->n006);

	idleskip_stats.skips++;
	idleskip_stats.iterations += k;
	idleskip_stats.cycles += k * e->p;
	DG (e->skips++);

	PROF_LEAVE (iskip_pv);
	m68k_emulate_ex (cycles, left - k * e->p);
	e->stamp = ++stamp_counter;
	return 1;
}


/* A beam entry at the start of a chunk, with the CPU at boundary b of the iteration (the PC is that of the entry, the registers are not looked
 * at: they have the beam in them, and that is another one every line). One iteration is run for real, instruction by instruction like in the
 * probe, and it has to be the one the probe saw: the same PCs, the same CPU cycles, the same accesses to the custom chips (counted: no
 * others, and no CIA at all), no event or exception. If the CPU is then in the state it started in, the iterations after it do the same
 * (they start in the same state and read the same: nothing else changes inside the chunk, and the iteration writes nothing).
 * The first chunk after the beam has moved to another line does not end in the state it started in: the registers still had what the beam was
 * in the line before (d0 of a long read of VPOSR). The state after that iteration is the one the following iterations start in, so a second
 * iteration is run and has to end in the state the first one ended in, then the same holds from there on.
 * Everything is run for real, so what is left over of the chunk is run in any case. Returns 0 if nothing was run. */
static int beam_chunk (struct il_entry *e, M68K_CONTEXT *c, unsigned cycles, unsigned b)
{
	unsigned cc0 = c->cycles_counter, used = 0, budget = cycles << mainMenu_CPU_speed;
	unsigned long ne0 = nextevent;
	unsigned sp0 = famec_special_count;
	unsigned s_regs[16];
	unsigned short s_sr = c->sr;
	int ok = 0, released = 0, iter;

	if (budget < 2 * e->p + 1)
	{
		DG (dg.no_k++);
		return 0;                 /* not even one more iteration besides the one that would be run */
	}
	DG (dg.beam_runs++);
	PROF_LEAVE (iskip_pv);
	PROF_ENTER (bstep_pv, PZ_BSTEP);
	get_regs (c, s_regs);
	for (iter = 0; iter < 2; iter++)
	{
		unsigned used1 = used, acc1 = idleskip_access_count, u, op, done;
		unsigned long cur1 = currcycle;
		int rel;

		done = m68k_emulate_path (e->bpc, e->nb, (b + 1) % e->nb, e->nb, &u, &op, &rel);
		c->cycles_counter = cc0;
		if (rel)
		{
			unsigned sh = mainMenu_CPU_speed;
			c->cycles_counter = cc0 + cycles - ((budget - (used + u)) >> sh) + ((op + (1u << sh) - 1) >> sh);
			released = 1;
			break;
		}
		used += u;
		if (done != e->nb || famec_special_count != sp0 || (c->execinfo & 0x80 /* M68K_HALTED */) || irq_pending (c))
			break;
		/* was it the iteration of the probe? */
		if (used - used1 != e->p || idleskip_access_count - acc1 != e->nacc || nextevent != ne0 || currcycle - cur1 > e->n006)
			break;
		if (c->sr == s_sr && same_regs (c, s_regs))
		{
			ok = 1;           /* the state it started in (the first iteration), or the state the first one ended in (the second) */
			break;
		}
		if (iter == 0)
		{
			if (budget < 3 * e->p + 1)
				break;
			get_regs (c, s_regs);
			s_sr = c->sr;
			DG (dg.beam_second++);
		}
	}
	PROF_LEAVE (bstep_pv);
	if (ok)
	{
		PROF_ENTER (iskip_pv, PZ_ISKIP);
		if (skip_beam (e, c, cycles, used))
			return 1;
		PROF_LEAVE (iskip_pv);
	}
	else
		DG (dg.beam_fail++);
	if (!released)
		run_rest (c, cc0, cycles, used);
	return 1;
}


static int try_skip (struct il_entry *e, M68K_CONTEXT *c, unsigned cycles, unsigned used, int b);

/* An entry that reads DMACONR, INTENAR or INTREQR as words (e->wsync), at the start of a chunk, with the CPU at boundary b of the iteration.
 * A word read brings the copper up to date to the hpos of the 68k first (custom_wget(): the copper writes what it had to write until now, an
 * INTREQ write of a copper interrupt can be one of them; a byte read does not do this). That is done by the first read of the chunk, and
 * what it does and what the register then gives can not be looked at before the read, so one iteration is run for real, instruction by
 * instruction like in the probe (the time stands still inside a chunk, so this is the same as the read of the first iteration without the
 * skip; the core takes an interrupt that the read raised right after that instruction, it is not run with m68k_emulate_path() which does
 * not). It has to be the iteration of the probe (the same PCs, CPU cycles and accesses, no event, no exception, no interrupt that would be
 * taken) and has to end in the state it started in. Then the reads are looked at (try_skip(): what the registers give after the catch-up has
 * to be what the probe read), and custom_word_idle() says that the reads of the iterations that are skipped bring the copper up to date
 * for the same hpos once more, which does nothing. Everything is run for real, so what is left over of the chunk is run in any case.
 * A loop that goes on the same way but reads other values after the catch-up (another bit of INTREQR is set) has its entry dropped: the
 * chunk was run, so idleskip_emulate() would not get to the probe that makes the entry for the new values while the old one matches.
 * Returns 0 if nothing was run. */
static int word_chunk (struct il_entry *e, M68K_CONTEXT *c, unsigned cycles, unsigned b)
{
	unsigned cc0 = c->cycles_counter, budget = cycles << mainMenu_CPU_speed, used = 0, n, s_regs[16];
	unsigned long ne0 = nextevent, cur0 = currcycle;
	unsigned sp0 = famec_special_count, rel0 = famec_release_count, acc0 = idleskip_access_count;
	unsigned short s_sr = c->sr;
	int ok = 1;

	if (budget < 2 * e->p + 1)
	{
		DG (dg.no_k++);
		return 0;                 /* not even one more iteration besides the one that would be run */
	}
	DG (dg.word_runs++);
	PROF_LEAVE (iskip_pv);
	PROF_ENTER (bstep_pv, PZ_BSTEP);
	get_regs (c, s_regs);
	for (n = 0; n < e->nb; n++)
	{
		m68k_emulate_ex (0, 1);
		c->cycles_counter = cc0;
		if (famec_release_count != rel0)
		{
			/* the instruction ended the chunk (see probe()): the chunk ends here */
			unsigned op = (unsigned) -c->io_cycle_counter;
			unsigned sh = mainMenu_CPU_speed;
			c->cycles_counter = cc0 + cycles - ((budget - used) >> sh) + ((op + (1u << sh) - 1) >> sh);
			PROF_LEAVE (bstep_pv);
			return 1;
		}
		used += 1 - c->io_cycle_counter;
		if (famec_special_count != sp0 || (c->execinfo & 0x80 /* M68K_HALTED */) || irq_pending (c) || c->pc != e->bpc[(b + 1 + n) % e->nb])
		{
			ok = 0;
			break;
		}
	}
	PROF_LEAVE (bstep_pv);
	if (ok && used == e->p && idleskip_access_count - acc0 == e->nacc && nextevent == ne0 && currcycle == cur0
		&& c->sr == s_sr && same_regs (c, s_regs))
	{
		PROF_ENTER (iskip_pv, PZ_ISKIP);
		if (!recheck (e, 1))
		{
			/* the loop goes on the same way but reads other values now (another bit of INTREQR is set): it is probed again, which makes
			 * a new entry (this chunk was run for real, so the probe in idleskip_emulate() would never be reached while this entry matches) */
			e->valid = 0;
		}
		else if (used < budget && try_skip (e, c, cycles, used, -2))
			return 1;
		PROF_LEAVE (iskip_pv);
	}
	else
		DG (dg.word_fail++);
	run_rest (c, cc0, cycles, used);
	return 1;
}


/* Does the loop of this entry go on the way it did? Then skip as many iterations as fit in the time of the chunk that is left, and run the
 * rest. cycles is the chunk (machine cycles), used the CPU cycles of it that are already done (the probe), b the boundary of the iteration
 * where the CPU is, or -1 when it is at the start of the iteration after the probe (-2: the same after word_chunk(), which has done the
 * re-check). Returns 0 when nothing was done (the caller runs the chunk). */
static int try_skip (struct il_entry *e, M68K_CONTEXT *c, unsigned cycles, unsigned used, int b)
{
	unsigned i, k, left;
	unsigned long dist;
	int waits;

	DG (dg.tries++);
	left = (cycles << mainMenu_CPU_speed) - used;
	if ((int) left < 2)
	{
		DG (dg.no_time++);
		return 0;
	}
	if (e->wsync && b >= 0)
	{
		/* the code and the memory it reads (no CIA, see IR_MIX; the registers are looked at after the iteration), then one iteration for real */
		if (!recheck (e, 0))
			return 0;
		return word_chunk (e, c, cycles, (unsigned) b);
	}
	if (b != -2 && !recheck (e, 1))
		return 0;
	if (e->wsync && !custom_word_idle (e->wsync))
	{
		DG (dg.no_room++);        /* the next read would bring the copper up to date again */
		return 0;
	}
	if (e->beam)
		return b < 0 ? skip_beam (e, c, cycles, used) : beam_chunk (e, c, cycles, (unsigned) b);

	/* whole iterations, so that between 1 cycle and an iteration is left for the part that is run */
	k = (left - 1) / e->p;
	waits = e->ncia && cia_idle_div10 () != 0;
	if (waits)
	{
		/* the waits of the CIA move the time too (the first two take up to 2 clocks), and nothing may run an event in them: that is
		 * what happens at the end of the chunk */
		unsigned long clk = cia_idle_clock (), per = e->ncia * clk, kmax;
		dist = nextevent - currcycle;
		if (dist <= per + 3 * clk)
		{
			DG (dg.no_dist++);
			return 0;
		}
		kmax = (dist - 3 * clk - 1) / per;
		if (k > kmax)
			k = (unsigned) kmax;
	}
	if (k == 0)
	{
		DG (dg.no_k++);
		return 0;
	}

	for (i = 0; i < e->nw; i++)
		famec_poke (e->w[i].addr, e->w[i].size, e->w[i].val);
	if (waits)
		cia_idle_waits ((unsigned long) k * e->ncia);

	idleskip_stats.skips++;
	idleskip_stats.iterations += k;
	idleskip_stats.cycles += k * e->p;
	DG (e->skips++);

	PROF_LEAVE (iskip_pv);
	m68k_emulate_ex (cycles, left - k * e->p);
	e->stamp = ++stamp_counter;
	return 1;
}


/* Fills an entry from what the probe saw. 0: this is not a loop that can be skipped. n is the number of instruction boundaries that were
 * recorded in e, p the cycles the iteration took, cur0, ne0 and div0 are currcycle, nextevent and the CIA state before it. */
static int analyze (struct il_entry *e, unsigned n, unsigned p, unsigned long cur0, unsigned long ne0)
{
	const famec_probe_t *pr = &famec_probe;
	unsigned i, j, lo, hi;
	int cia_reads = 0, custom_reads = 0, beam_reads = 0;
	unsigned n006 = 0, nacc = 0, wsync = 0;

	if (p == 0 || pr->nr > FAMEC_PROBE_MAXR || pr->nw > FAMEC_PROBE_MAXW)
		REJ (IR_SIZE, pr->nr, pr->nw, p);

	/* the time: the iteration did not run events (they would have changed nextevent, or run past it), only the waits of the CIA moved currcycle */
	if (nextevent != ne0 || currcycle - cur0 >= ne0 - cur0)
		REJ (IR_TIME, 0, 0, 0);

	e->nr = 0;
	for (i = 0; i < pr->nr; i++)
	{
		struct il_read rd;
		rd.addr = pr->r[i].addr & 0xFFFFFF;
		rd.size = (unsigned char) pr->r[i].size;
		rd.val = pr->r[i].val;
		if (!pr->r[i].handler)
			rd.kind = RD_MEM;
		else if (rd.size == 1 && rd.addr >= 0xBF0000 && rd.addr < 0xC00000)
		{
			if (cia_idle_peek (rd.addr) != (int) rd.val)
				REJ (IR_CIA, rd.addr, rd.size, rd.val);
			rd.kind = RD_CIA;
			cia_reads++;
		}
		else if (rd.addr >= 0xDFF004 && rd.addr < 0xDFF008 && (rd.size == 1 || (rd.size == 2 && !(rd.addr & 1))))
		{
			/* VPOSR or VHPOSR (a long read is two word reads) */
			rd.kind = RD_BEAM;
			beam_reads++;
			custom_reads++;
			nacc++;
			if ((rd.addr & ~1u) == 0xDFF006)
				n006++;
		}
		else if ((rd.size == 1 || (rd.size == 2 && !(rd.addr & 1))) && rd.addr >= 0xDFF000 && rd.addr < 0xE00000)
		{
			if (custom_idle_peek (rd.addr, rd.size) != (int) rd.val)
				REJ (IR_CUSTOM, rd.addr, rd.size, rd.val);
			rd.kind = RD_CUSTOM;
			custom_reads++;
			nacc++;
			if (rd.size == 2)
				wsync |= (rd.addr & 0x1FE) == 0x002 ? 1 : (rd.addr & 0x1FE) == 0x01C ? 2 : 4;
		}
		else
			REJ (IR_READ, rd.addr, rd.size, rd.val);

		for (j = 0; j < e->nr; j++)
			if (e->r[j].addr == rd.addr && e->r[j].size == rd.size && e->r[j].kind == rd.kind)
				break;
		if (j < e->nr)
		{
			if (e->r[j].val != rd.val && rd.kind != RD_BEAM)
				REJ (IR_TWO, rd.addr, rd.size, rd.val);      /* the same place gave two values in one iteration */
			continue;
		}
		if (e->nr >= IL_MAXR)
			REJ (IR_NR, rd.addr, rd.size, rd.val);
		e->r[e->nr++] = rd;
	}

	/* the next iteration has to read what this one did: the memory it read must still have the value (its own writes did not change it) */
	for (j = 0; j < e->nr; j++)
	{
		unsigned v;
		if (e->r[j].kind == RD_MEM && (!famec_peek (e->r[j].addr, e->r[j].size, &v) || v != e->r[j].val))
			REJ (IR_SELF, e->r[j].addr, e->r[j].size, e->r[j].val);
	}

	/* the waits of the CIA are the only thing that moves the time inside a chunk; the custom registers are only read while the time stands
	 * still (the copper catches up with the CPU when it reads them) */
	if (custom_reads && cia_reads)
		REJ (IR_MIX, 0, custom_reads, cia_reads);
	if (!cia_reads && currcycle != cur0)
		REJ (IR_NOTIME, (unsigned) (currcycle - cur0), 0, 0);
	e->ncia = cia_reads;
	/* a wait for the beam: nothing is written (every iteration would write what the beam was), and the VHPOSR reads (the hack of custom_wget_1(): a
	 * repeated read of the same value takes time) are one per iteration at most, or the probe would have seen it */
	if (beam_reads && (pr->nw || n006 > 1 || wsync))
		REJ (IR_BEAMW, n006, pr->nw, wsync);
	e->beam = beam_reads > 0;
	e->n006 = n006;
	e->nacc = nacc;
	e->wsync = wsync;

	e->nw = pr->nw;
	for (i = 0; i < pr->nw; i++)
	{
		e->w[i].addr = pr->w[i].addr & 0xFFFFFF;
		e->w[i].size = (unsigned char) pr->w[i].size;
		e->w[i].val = pr->w[i].val;
	}

	/* the code: from the lowest to behind the highest instruction (the longest one is 10 bytes); inside one 64K page, so that the bytes are there */
	lo = hi = e->bpc[0];
	for (i = 1; i < n; i++)
	{
		if (e->bpc[i] < lo)
			lo = e->bpc[i];
		if (e->bpc[i] > hi)
			hi = e->bpc[i];
	}
	if ((hi & 0xFFFF) > 0xFFFF - 10)
		REJ (IR_CODE, lo, hi - lo, 0);
	hi += 10;
	if (hi - lo > IL_MAXCODE)
		REJ (IR_CODE, lo, hi - lo, 0);
	for (i = 0; i < e->nw; i++)
		if (e->w[i].addr < hi && e->w[i].addr + e->w[i].size > lo)
			REJ (IR_CODE, lo, hi - lo, e->w[i].addr);          /* writes into its own code */
	e->code_addr = lo;
	e->code_len = (hi - lo + 1) & ~1u;
	memcpy (e->code, famec_code_ptr (lo), e->code_len);

	e->nb = n;
	e->p = p;
	return 1;
}


/* Runs the next instructions one by one, up to the point where the CPU is in the same state again. The chunk is run in pieces: every piece
 * is one instruction with one CPU cycle to run (it stops after that instruction), and the time it took is what the core's counter lost
 * (io_cycle_counter). cycles_counter is not touched by the pieces, it gets what the whole chunk has to add at the end. */
static void probe (M68K_CONTEXT *c, unsigned cycles)
{
	struct il_entry *e = &scratch;
	unsigned cc0 = c->cycles_counter, n = 0, used = 0;
	unsigned budget = cycles << mainMenu_CPU_speed;
	unsigned long cur0 = currcycle, ne0 = nextevent;
	int ok = 0, released = 0;
	unsigned s_pc = c->pc, s_regs[16];
	unsigned short s_sr = c->sr;
	unsigned sp0 = famec_special_count, rel0 = famec_release_count;

	idleskip_stats.probes++;
	get_regs (c, s_regs);

	famec_probe_begin ();
	while (n < IL_MAXB && used < budget)
	{
		e->bpc[n] = c->pc;
		e->bsr[n] = c->sr;
		get_regs (c, e->bregs[n]);
		n++;
		m68k_emulate_ex (0, 1);
		c->cycles_counter = cc0;
		if (famec_release_count != rel0)
		{
			/* the instruction ended the chunk (m68k_release_timeslice(): the blitter was started, ...): the chunk has to end here, with
			 * the CPU cycles that were not done given back like in the core (io was 0 afterwards, the instruction took -io) */
			unsigned op = (unsigned) -c->io_cycle_counter;
			unsigned sh = mainMenu_CPU_speed;
			c->cycles_counter = cc0 + cycles - ((budget - used) >> sh) + ((op + (1u << sh) - 1) >> sh);
			released = 1;
			break;
		}
		used += 1 - c->io_cycle_counter;
		if (famec_probe.bad || famec_special_count != sp0 || (c->execinfo & 0x80 /* M68K_HALTED */) || irq_pending (c))
			break;
		if (c->pc == s_pc && c->sr == s_sr && same_regs (c, s_regs))
		{
			ok = 1;
			break;
		}
	}
	famec_probe_end ();
#ifdef DIAG3DS
	if (!ok && !released)
		rej (famec_probe.bad ? IR_BAD : famec_special_count != sp0 ? IR_EXC : ((c->execinfo & 0x80) || irq_pending (c)) ? IR_IRQ : IR_LEN,
			e, e->bpc[n - 1], n, used);
#endif

	if (ok && analyze (e, n, used, cur0, ne0))
	{
		/* the place of the same loop if it is known (with the values of an earlier time), else of the oldest one */
		struct il_entry *old = NULL;
		unsigned i;
		for (i = 0; i < IL_ENTRIES; i++)
			if (same_loop (&entries[i], e))
			{
				old = &entries[i];
				DG (dg.repl++);
				break;
			}
		if (!old)
		{
			old = &entries[0];
			for (i = 0; i < IL_ENTRIES; i++)
				if (!entries[i].valid || (old->valid && (int) (entries[i].stamp - old->stamp) < 0))
					old = &entries[i];
		}
#ifdef DIAG3DS
		e->fails = old->valid ? old->fails : 0;
		e->skips = old->valid ? old->skips : 0;
#endif
		memcpy (old, e, sizeof (*old));
		old->valid = 1;
		old->stamp = ++stamp_counter;
		idleskip_stats.probes_ok++;
		st.fails = 0;
		st.backoff = 0;
		if (used < budget)
		{
			PROF_ENTER (iskip_pv, PZ_ISKIP);
			if (try_skip (old, c, cycles, used, -1))
				return;
			PROF_LEAVE (iskip_pv);
		}
	}
	else
	{
		if (st.fails < 6)
			st.fails++;
		st.backoff = 8 << st.fails;
		if (st.backoff > IL_MAXBACKOFF)
			st.backoff = IL_MAXBACKOFF;
	}
	if (!released)
		run_rest (c, cc0, cycles, used);
}


void idleskip_reset (void)
{
	memset (entries, 0, sizeof (entries));
	memset (&st, 0, sizeof (st));
}


void idleskip_emulate (unsigned cycles)
{
	M68K_CONTEXT *c = m68k_get_context ();
	unsigned i, b;

	if (!mainMenu_idleSkip || cycles < IL_MINBUDGET || (c->execinfo & 0x80 /* M68K_HALTED */) || irq_pending (c))
	{
		st.same = 0;
		m68k_emulate (cycles);
		return;
	}
	idleskip_stats.chunks++;
	PROF_ENTER (iskip_pv, PZ_ISKIP);

	/* a loop that is known? */
	for (i = 0; i < IL_ENTRIES; i++)
	{
		struct il_entry *e = &entries[i];
		if (!e->valid)
			continue;
		for (b = 0; b < e->nb; b++)
			if (e->bpc[b] == c->pc && (e->beam || (e->bsr[b] == c->sr && same_regs (c, e->bregs[b]))))
				break;
		if (b < e->nb && try_skip (e, c, cycles, 0, (int) b))
			return;
	}

	/* a new one? the registers stay the same from chunk to chunk and the PC stays in a small area */
	if (c->pc - st.pc + 128 < 256 && same_regs (c, st.regs))
		st.same++;
	else
	{
		st.same = 0;
		get_regs (c, st.regs);
	}
	st.pc = c->pc;
	if (st.backoff > 0)
		st.backoff--;
	else if (st.same >= IL_SAME)
	{
		PROF_LEAVE (iskip_pv);
		probe (c, cycles);
		return;
	}
	PROF_LEAVE (iskip_pv);
	m68k_emulate (cycles);
}

#ifdef DIAG3DS
void idleskip_diag_collect (idleskip_diag_t *out)
{
	unsigned i;
	for (i = 0; i < IL_ENTRIES; i++)
	{
		const struct il_entry *e = &entries[i];
		dg.ent[i].valid = e->valid;
		dg.ent[i].beam = e->beam ? 1 : e->wsync ? 2 : 0;
		dg.ent[i].pc = e->bpc[0];
		dg.ent[i].code = e->code_addr;
		dg.ent[i].p = e->p;
		dg.ent[i].nb = e->nb;
		dg.ent[i].nr = e->nr;
		dg.ent[i].ncia = e->ncia;
		dg.ent[i].nw = e->nw;
		dg.ent[i].fails = entries[i].fails;
		dg.ent[i].skips = entries[i].skips;
		entries[i].fails = entries[i].skips = 0;
	}
	*out = dg;
	memset (&dg, 0, sizeof dg);
}
#endif
