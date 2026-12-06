#define NO_SHORT_EVENTS
#define PROTECT_INFINITE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sysconfig.h"
#include "sysdeps.h"
#include "config.h"
#include "debug_uae4all.h"
#include "uae.h"
#include "options.h"
#include "memory-uae.h"
#include "custom.h"
#include "autoconf.h"
#include "ersatz.h"
#include "debug.h"
#include "gui.h"
#include "savestate.h"
#include "blitter.h"
#include "events.h"
#include "sound.h"

#include "m68k/debug_m68k.h"
#include "prof3ds.h"
#include "m68k/idleskip.h"

int prefs_cpu_model;

unsigned mispcflags=0;

int in_m68k_go = 0;

static int do_specialties (int cycles)
{
	PROF_ZONE(PZ_SPEC);
    if (mispcflags & SPCFLAG_COPPER)
    {
        do_copper ();
    }

    /*n_spcinsns++;*/
    while ((mispcflags & SPCFLAG_BLTNASTY) && cycles > 0) {
        int c = blitnasty();
        if (!c) {
            cycles -= 2 * CYCLE_UNIT;
            if (cycles < CYCLE_UNIT)
                cycles = 0;
            c = 1;
        }

        do_cycles(c * CYCLE_UNIT);
        if (mispcflags & SPCFLAG_COPPER)
      	{
            do_copper ();
      	}
    }

    if (mispcflags & SPCFLAG_BRK) {
        unset_special (SPCFLAG_BRK);
        return 1;
    }
    return 0;
}

static void uae4all_reset(void)
{
    int i;

    int new_table = (prefs_cpu_model != changed_prefs.cpu_level) ? 1 : 0;
    prefs_cpu_model = changed_prefs.cpu_level;
    if(new_table)
      m68k_init(1); // CPU model changed -> rebuild jump table
    m68k_reset();
    idleskip_reset();
    for(i=1;i<8;i++)
    	M68KCONTEXT.interrupts[i]=0x18+i;
    M68KCONTEXT.interrupts[0]=0;
    mispcflags=0;
    _68k_areg(7) = get_long (0x00f80000);
    _68k_setpc(get_long (0x00f80004));
    //_68k_sreg = 0x2700; // already done by m68k_reset()
    mispcflags=0;
}

static void m68k_run (void)
{
	unsigned long cycles;
	unsigned int cycles_actual = M68KCONTEXT.cycles_counter;
	unsigned long last_currcycle = currcycle;
	
	for (;;) 
	{
	  // Using last_currcycle instead of currcycle gives the CPU the cycles which
	  // may taken in do_specialties() (see below)
		cycles = nextevent - last_currcycle;
		cycles >>= 8;

		last_currcycle = currcycle;
#ifdef DIAG3DS
		{	/* the PC the chunk stopped at, its 68k cycles and its custom/CIA register reads go to the 68k profile (pcprof3ds.cpp) */
			PROF_ZONE(PZ_CPU);
			unsigned polls0 = prof_polls;
			idleskip_emulate(cycles);
			pcprof_chunk(m68k_get_pc(), M68KCONTEXT.cycles_counter - cycles_actual, prof_polls - polls0);
		}
#else
		{ PROF_ZONE(PZ_CPU); idleskip_emulate(cycles); }
#endif
      
		cycles = (M68KCONTEXT.cycles_counter - cycles_actual) << 8;
    // In m68k_emulate, calls to cia_wait() may occur and some cycles are added to currcycle.
    if(cycles > currcycle - last_currcycle)
    {
      cycles = cycles - (currcycle - last_currcycle);
  		do_cycles(cycles);
      last_currcycle = currcycle;

  		if (mispcflags)
  			if (do_specialties (cycles)) // Perhaps some cycles in do_specialties are done...
  				return;
    }
    else
      last_currcycle = currcycle;
 
		unsigned cuentalo = 0;
		while((nextevent - currcycle) <= 2048)
		{
			cycles = 2048; // 2048 are four cycles...

			do_cycles(cycles);
			if (mispcflags)
				if (do_specialties (cycles)) // Perhaps some cycles in do_specialties are done...
					return;

			cuentalo++;
			if (cuentalo>1024)
			{
				quit_program=2;
				return;
			}
		}
		
		cycles_actual = M68KCONTEXT.cycles_counter;
	}
}


void m68k_go (int may_quit)
{
	gui_purge_events();

	if (in_m68k_go || !may_quit) 
	{
   	return;
	}

	in_m68k_go++;
	quit_program = 2;
	for (;;) 
	{
		if (quit_program > 0) 
		{
			if (quit_program == 1)
         	break;
         quit_program = 0;
			if (savestate_state == STATE_RESTORE)
	    	{
				restore_state (savestate_filename);
				mispcflags = 0;
	    	}
			write_log("m68k_go: reset_all_systems\n");
#ifdef __3DS__
			{ extern void crashdiag_reset (void); crashdiag_reset (); }
#ifdef DIAG3DS
			{ extern int mainMenu_CPU_speed;
			extern char uae4all_image_file0[256], uae4all_image_file1[256];
			/* cpu_level is the model of this run (the core is switched to it right after this line); "core was" is the model of the previous run */
			write_log("config: chip %u KB, slow %u KB, fast %u KB, cpu_level %d (core was %d), chipset mask %x, cpu speed %d MHz (menu setting %d)\n", prefs_chipmem_size / 1024,
				  prefs_bogomem_size / 1024, (unsigned) (changed_prefs.fastmem_size / 1024), (int) changed_prefs.cpu_level, prefs_cpu_model,
				  (unsigned) changed_prefs.chipset_mask, 7 << mainMenu_CPU_speed, mainMenu_CPU_speed);
			write_log("config: DF0 '%s'  DF1 '%s'\n", uae4all_image_file0, uae4all_image_file1); }
#endif
#endif
			reset_all_systems ();
			customreset ();
			write_log("m68k_go: customreset done\n");
			sound_default_evtime ();
         /* We may have been restoring state, but we're done now.  */
         handle_active_events ();
         if (mispcflags)
         	do_specialties (0);
      }

		if(!savestate_state)
	   	uae4all_reset();
		savestate_restore_finish();
      write_log("m68k_go: m68k_run\n");
      m68k_run();
		write_log("m68k_go: m68k_run returned, quit_program=%d\n", quit_program);
	}
	in_m68k_go--;
}

/* CPU save/restore code */

#define CPUMODE_HALT 1

uae_u8 *restore_cpu (uae_u8 *src)
{
    int i,model,flags;
    uae_u32 l;

    prefs_cpu_model = restore_u32();
    //model=2;
    flags = restore_u32();
    for (i = 0; i < 8; i++)
	    _68k_dreg(i)=restore_u32 ();
    for (i = 0; i < 8; i++)
	    _68k_areg(i)=restore_u32 ();
    _68k_setpc(restore_u32 ());
    /* We don't actually use this - we deliberately set prefetch_pc to a
       zero so that prefetch isn't used for the first insn after a state
       restore.  */
    /* uae_regs.prefetch = */ restore_u32 ();
    /* uae_regs.prefetch_pc =  uae_regs.pc + 128; */
    
    // in new FAME_C, mspreg is always 0, uspreg is now the important one...
    _68k_mspreg = 0;
    _68k_uspreg = restore_u32 ();
    /* uae_regs.isp = */ restore_u32 ();
    _68k_sreg = restore_u16 ();
    l = restore_u32();
    if (l & CPUMODE_HALT) {
	M68KCONTEXT.execinfo|=0x0080;
	mispcflags=SPCFLAG_STOP;
    } else {
	M68KCONTEXT.execinfo&=~0x0080;
	mispcflags=0;
    }

    return src;
}

uae_u8 *save_cpu (int *len)
{
    uae_u8 *dstbak,*dst;
    int model,i;

    dstbak = dst = (uae_u8 *)malloc(4+4+15*4+4+4+4+4+2+4+4+4+4+4+4+4);
    save_u32 (prefs_cpu_model);					/* MODEL */
    save_u32 (1); //currprefs.address_space_24 ? 1 : 0);	/* FLAGS */
    for(i = 0;i < 8; i++)
	    save_u32 (_68k_dreg(i));
    for(i = 0;i < 8; i++)
	    save_u32 (_68k_areg(i));
    save_u32 (m68k_get_pc());				/* PC */
    save_u32 (0); //uae_regs.prefetch);				/* prefetch */
    
    // in new FAME_C, mspreg is always 0, uspreg is now the important one...
    //save_u32 (_68k_mspreg);
    save_u32 (_68k_uspreg);
    save_u32 (_68k_areg(7));
    save_u16 (_68k_sreg);				/* SR/CCR */
    save_u32 (M68KCONTEXT.execinfo&0x0080 ? CPUMODE_HALT : 0);	/* flags */
    *len = dst - dstbak;
    return dstbak;
}
