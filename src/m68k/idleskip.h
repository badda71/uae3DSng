/* Skipping of 68k wait loops, see idleskip.cpp */
#ifndef IDLESKIP_H
#define IDLESKIP_H

#ifdef __cplusplus
extern "C" {
#endif

/* Runs the 68k for cycles cycles (the same as m68k_emulate(cycles)); skips the iterations of a wait loop when there is one */
void idleskip_emulate (unsigned cycles);

/* The loops that were found are forgotten (reset) */
void idleskip_reset (void);

typedef struct
{
	unsigned chunks;      /* chunks looked at */
	unsigned probes;      /* loops looked at instruction by instruction */
	unsigned probes_ok;   /* ... that could be repeated */
	unsigned skips;       /* skips done */
	unsigned iterations;  /* loop iterations skipped */
	unsigned cycles;      /* 68k cycles skipped */
	unsigned reval_fail;  /* a known loop whose reads gave something else, or whose code was changed */
} idleskip_stats_t;
extern idleskip_stats_t idleskip_stats;

#ifdef DIAG3DS
/* More about the loops and why a known loop is not skipped (diagnostics builds only: the `idleskip:` lines of the log, sdlgfx.cpp) */
typedef struct { unsigned pc, addr, rec, now, size; } idleskip_fail_t;

/* Why a probed loop was not accepted: the first four, the CPU did not come back to the state it started in; the others, it did, but the loop cannot be
 * skipped. The log has per reason how often it happened in the 5 s and the last time: PC of the loop, address, size, value (what these are depends on
 * the reason, idleskip_rej_name[] says) */
enum
{
	IR_LEN, IR_BAD, IR_EXC, IR_IRQ,
	IR_SIZE, IR_TIME, IR_READ, IR_CIA, IR_CUSTOM, IR_TWO, IR_NR, IR_SELF, IR_MIX, IR_NOTIME, IR_BEAMW, IR_CODE,
	IR_COUNT
};
typedef struct { unsigned n, pc, addr, size, val; } idleskip_rej_t;
extern const char *const idleskip_rej_name[IR_COUNT];
typedef struct
{
	unsigned tries;                          /* try_skip calls (a known loop was found at the start of a chunk, or just probed) */
	unsigned beam_runs, beam_second, beam_fail, no_room;   /* beam waits: iterations run for real to look at them, of which needed a second one (the registers had the beam of the line before), of which did not come back to a state as the probe saw it, and skips not done because the copper would have to be synchronised again (beam waits and word reads) */
	unsigned word_runs, word_fail;           /* waits that read DMACONR, INTENAR or INTREQR as words: iterations run for real (the first read brings the copper up to date), of which did not come back to a state as the probe saw it */
	unsigned no_time, no_dist, no_k;         /* ... that did nothing: less than 2 CPU cycles left, an event too near for the CIA waits, not one whole iteration left */
	unsigned repl;                           /* probes that found a loop that was known and took its place (the values it reads were other ones) */
	unsigned f_code, f_mem, f_peek, f_cia, f_custom;   /* ... where the re-check failed: the code changed, memory read gave another value (f_peek: it could not be read as plain memory), CIA, custom register */
	idleskip_fail_t last_mem, last_cia, last_custom;   /* the last failure of each kind: PC of the loop, address, value when it was probed, value now */
	idleskip_rej_t rej[IR_COUNT];            /* loops that were probed and not accepted, by reason (counts since the last report) */
	struct { int valid, beam /* 1: waits for the beam, 2: reads DMACONR, INTENAR or INTREQR as words */; unsigned pc, code, p, nb, nr, ncia, nw, fails, skips; } ent[4];   /* the loops that are remembered (counts since the last report) */
} idleskip_diag_t;
/* copies the counters and clears them */
void idleskip_diag_collect (idleskip_diag_t *out);
#endif

/* What the idle loop needs to know of the chips (cia.cpp, custom.cpp) */
int  cia_idle_div10 (void);
int  cia_idle_peek (unsigned addr);
unsigned long cia_idle_clock (void);
void cia_idle_waits (unsigned long n);
int  custom_idle_peek (unsigned addr, unsigned size);

/* Counts the accesses of the 68k to the custom chips and the CIAs (custom.cpp, cia.cpp): the loop of a beam wait is run for real once, and
 * this is how it is seen that it did the accesses that were noted when it was probed and no others */
extern unsigned idleskip_access_count;

/* Reads of VPOSR and VHPOSR (custom.cpp). Inside one chunk of 68k time the beam does not move for the 68k, so a repeated read gives the same
 * value, only the Kickstart 3 hack of custom_wget_1() makes every repeated read of VHPOSR with the same value take one unit of time (1/512 clock).
 * custom_beam_room(): how many repeated reads of VHPOSR give the same value as the last one, and are nothing but a read (0: the copper
 * would have to be brought up to date again, so the reads are not repeated; 0xFFFFFFFF: any number). custom_beam_reads(n): what n repeated
 * reads of VHPOSR do (the time that the hack takes). */
unsigned custom_beam_room (void);
void custom_beam_reads (unsigned n);

/* Reads of DMACONR (regs bit 0), INTENAR (bit 1) and INTREQR (bit 2) as words (custom.cpp): such a read brings the copper up to date to the hpos of
 * the 68k first (a byte read does not), which does something the first time (the copper writes what it had to write until now) and nothing for
 * the same hpos again. custom_word_idle(): after one such read in this chunk, is a repeated one nothing more than a read? (0: the copper
 * event would be taken off and scheduled again) */
int custom_word_idle (unsigned regs);

#ifdef __cplusplus
}
#endif

#endif
