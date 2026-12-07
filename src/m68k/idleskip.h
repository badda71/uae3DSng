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
typedef struct
{
	unsigned tries;                          /* try_skip calls (a known loop was found at the start of a chunk, or just probed) */
	unsigned no_time, no_dist, no_k;         /* ... that did nothing: less than 2 CPU cycles left, an event too near for the CIA waits, not one whole iteration left */
	unsigned repl;                           /* probes that found a loop that was known and took its place (the values it reads were other ones) */
	unsigned f_code, f_mem, f_peek, f_cia, f_custom;   /* ... where the re-check failed: the code changed, memory read gave another value (f_peek: it could not be read as plain memory), CIA, custom register */
	idleskip_fail_t last_mem, last_cia, last_custom;   /* the last failure of each kind: PC of the loop, address, value when it was probed, value now */
	struct { int valid; unsigned pc, code, p, nb, nr, ncia, nw, fails, skips; } ent[4];   /* the loops that are remembered (counts since the last report) */
} idleskip_diag_t;
/* copies the counters and clears them */
void idleskip_diag_collect (idleskip_diag_t *out);
#endif

/* What the idle loop needs to know of the chips (cia.cpp, custom.cpp) */
int  cia_idle_div10 (void);
int  cia_idle_peek (unsigned addr);
unsigned long cia_idle_clock (void);
void cia_idle_waits (unsigned long n);
int  custom_idle_peek (unsigned addr);

#ifdef __cplusplus
}
#endif

#endif
