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
