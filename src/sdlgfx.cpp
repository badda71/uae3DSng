 /*
  * UAE - The Un*x Amiga Emulator
  *
  * SDL interface
  *
  * Copyright 2001 Bernd Lachner (EMail: dev@lachner-net.de)
  *
  * Partialy based on the UAE X interface (xwin.c)
  *
  * Copyright 1995, 1996 Bernd Schmidt
  * Copyright 1996 Ed Hanway, Andre Beck, Samuel Devulder, Bruno Coste
  * Copyright 1998 Marcus Sundberg
  * DGA support by Kai Kollmorgen
  * X11/DGA merge, hotkeys and grabmouse by Marcus Sundberg
  */

#include "sysconfig.h"
#include "sysdeps.h"

#include <unistd.h>
#include <signal.h>

#include <SDL.h>
#include <SDL_endian.h>

#include "config.h"
#include "uae.h"
#include "options.h"
#include "prof3ds.h"
#include "drawthread.h"
#include "memory-uae.h"
#include "xwin.h"
#include "custom.h"
#include "drawing.h"
#include "m68k/m68k_intrf.h"
#include "m68k/idleskip.h"
#include "keyboard.h"
#include "keybuf.h"
#include "gui.h"
#include "debug.h"
#include "gp2x.h"
#include "gp2xutil.h"
#include "inputmode.h"
#include "menu_config.h"
#ifdef __3DS__
#include "uibottom.h"
#include "guru.h"
#endif
#include "menu.h"
#include "savestate.h"
#include "rpt.h"
#include "events.h"

#if defined(__PSP2__) || defined(__SWITCH__)
#define SDL_PollEvent PSP2_PollEvent
#elif defined(__3DS__)
#define SDL_PollEvent N3DS_PollEvent
#endif

#ifdef __PSP2__ // NOT __SWITCH__
#include "psp2/psp2_touch.h"
#endif

#ifdef __SWITCH__
#include "switch/switch_touch.h"
#endif

bool mouse_state = true;
#if defined(__PSP2__) || defined(__SWITCH__) || defined(__3DS__)
extern bool slow_mouse;
extern bool fast_mouse;
#else
bool slow_mouse = false;
#endif

extern int moved_x;
extern int moved_y;
extern int stylusClickOverride;
int mouseMoving = 0;
int justClicked = 0;
int fcounter = 0;
extern int stylusAdjustX;
extern int stylusAdjustY;
int doStylusRightClick = 0;

extern int gp2xMouseEmuOn;
extern int gp2xButtonRemappingOn;
#ifndef PANDORA
extern int hasGp2xButtonRemapping;
#endif

int show_inputmode = 0;
int show_volumecontrol;
extern int soundVolume;
extern int drawfinished;
int prefs_gfx_framerate, changed_gfx_framerate;

uae_u16 *prSDLScreenPixels;

char *gfx_mem=NULL;
unsigned gfx_rowbytes=0;

Uint32 uae4all_numframes=0;

#define VIDEO_FLAGS_INIT SDL_SWSURFACE|SDL_FULLSCREEN
#ifdef ANDROIDSDL
#define VIDEO_FLAGS VIDEO_FLAGS_INIT
#else
#define VIDEO_FLAGS VIDEO_FLAGS_INIT | SDL_DOUBLEBUF
#endif

/* Uncomment for debugging output */
/* #define DEBUG */

/* SDL variable for output surface */
SDL_Surface *prSDLScreen = NULL;

static int red_bits, green_bits, blue_bits;
static int red_shift, green_shift, blue_shift;
static SDL_Color arSDLColors[256];
static int ncolors = 0;

/* Keyboard and mouse */
int uae4all_keystate[256];
static int shiftWasPressed = 0;
#ifdef PANDORA
#define SIMULATE_SHIFT 0x200
#define SIMULATE_RELEASED_SHIFT 0x400
#endif

static unsigned long previous_synctime = 0;
static unsigned long next_synctime = 0;
#ifdef DIAG3DS
static unsigned long dbg_flip_us = 0, dbg_flip_max = 0;   /* time spent in SDL_Flip, for the speed report */
extern unsigned long dbg_draw_us, dbg_draw_max;           /* drawing.cpp: time spent drawing the frame */
#endif

void flush_block ()
{
	PROF_ZONE(PZ_VFLUSH);
#if !defined(__PSP2__) //no need to unlock screen on Vita unless we have to
	SDL_UnlockSurface(prSDLScreen);
#endif
	if (show_inputmode)
		inputmode_redraw();	
	if (drawfinished)
	{
		drawfinished=0;
		if (savestate_state == STATE_DOSAVE)
		{
#if defined(__PSP2__)
			SDL_UnlockSurface(prSDLScreen);
			CreateScreenshot(SCREENSHOT);
			SDL_LockSurface(prSDLScreen);
#else
			CreateScreenshot(SCREENSHOT);
#endif
		}
#ifdef __3DS__
		guru_draw();   /* "Guru Meditation" banner if the emulated Amiga has crashed */
#endif
		unsigned long start = read_processor_time();
#ifdef DIAG3DS
		{ PROF_ZONE(PZ_VLOG); log3ds_tick (start < next_synctime ? (unsigned)(next_synctime - start) : 0); }   /* deferred log sync, see log3ds.cpp */
		{ static int n = 0; if (n < 5) { write_log("frame %d: now=%lu next_sync=%lu time_per_frame=%lu\n", n, start, next_synctime, time_per_frame); n++; } }
#endif
#if defined(__3DS__)
		/* Audio no longer paces the emulator on 3DS (see sound3ds.cpp), so this is a real frame
		 * limiter: sleep until the next frame is due. Clamped so a wrong clock can never mean a long sleep. */
		unsigned long now2 = read_processor_time();   /* log3ds_tick() may have used some of the idle time */
		if(now2 < next_synctime)
		{
			unsigned long d = next_synctime - now2;
			if (d > 2 * time_per_frame) d = 2 * time_per_frame;
			{ PROF_ZONE(PZ_SLEEP); usleep(d); }
		}
#else
		if(start < next_synctime && next_synctime - start > time_per_frame - 1000)
#if defined(__PSP2__)
			SDL_Delay(((next_synctime - start) - 1000) / 1000);
#else
			usleep((next_synctime - start) - 1000);
#endif
#endif
#ifdef DIAG3DS
		unsigned long flip_t0 = read_processor_time();
#endif
		{ PROF_ZONE(PZ_FLIP); SDL_Flip(prSDLScreen); }
		last_synctime = read_processor_time();
#ifdef __3DS__
		{ extern void crashdiag_frame (void); PROF_ZONE(PZ_VCRASH); crashdiag_frame (); }   /* once per frame: notices a runaway CPU (Guru Meditation banner) */
#endif
#ifdef DIAG3DS
		{ unsigned long fl = last_synctime - flip_t0; dbg_flip_us += fl; if (fl > dbg_flip_max) dbg_flip_max = fl; }
		{	/* speed report every ~5 s: real fps vs target and how much of the time the emulator had to spare */
			static unsigned long t0 = 0, spare = 0; static unsigned frames = 0;
			if (t0 == 0) t0 = last_synctime;
			static unsigned long prev_end = 0, worst = 0; static unsigned slow = 0;
			frames++;
			if (start < next_synctime) spare += next_synctime - start;   /* time slept in the limiter (capped as above) */
			if (prev_end) {   /* work time of this frame = emulation + flip, without the limiter sleep */
				unsigned long work = (start - prev_end);
				if (work > worst) worst = work;
				if (work > 35000) slow++;
			}
			prev_end = last_synctime;
			unsigned long el = last_synctime - t0;
			if (el >= 5000000UL) {
				unsigned fps10 = (unsigned)(frames * 10000000ULL / el);
				unsigned tgt10 = (unsigned)(10000000UL / time_per_frame);
				extern unsigned long disk_io_us; extern unsigned disk_io_calls;
				extern int crashdiag_mem (unsigned *chip_kb, unsigned *other_kb);
				extern unsigned crashdiag_largest_chip_kb (void);
				unsigned fc = 0, fo = 0; int fok = crashdiag_mem (&fc, &fo);
				/* Where the time of an average frame goes: draw (bitplanes -> screen) and flip are measured; whatever is
				 * left of the busy time is the emulated CPU + chipset (copper, blitter, sound, CIAs, disk). */
				unsigned long busy = (frames && el > spare) ? (el - spare) / frames : 0;
				unsigned long dr = frames ? dbg_draw_us / frames : 0, fl = frames ? dbg_flip_us / frames : 0;
				unsigned long rest = busy > dr + fl ? busy - dr - fl : 0;
				log3ds_batch (1);   /* the report lines go to the SD card in one write (13 writes took 0.4 s and showed up as `vsync`) */
				write_log("speed: %u.%u fps (target %u.%u) [%s, cpu %d MHz], spare %lu%%, busy/frame %lu us = emu %lu + draw %lu (max %lu) + flip %lu (max %lu), worst frame %lu ms, %u frames >35 ms, disk reads %u (%lu ms), free mem %s%u/%u KB (chip/other, largest chip chunk %u KB), linear free %u KB\n",
					fps10 / 10, fps10 % 10, tgt10 / 10, tgt10 % 10,
					(currprefs.chipset_mask & CSMASK_AGA) ? "AGA" : "OCS/ECS", 7 << mainMenu_CPU_speed,
					spare * 100 / el, busy, rest, dr, dbg_draw_max, fl, dbg_flip_max, worst / 1000, slow,
					disk_io_calls, disk_io_us / 1000, fok ? "" : "?", fc, fo, fok ? crashdiag_largest_chip_kb () : 0, log3ds_linear_free_kb());
#ifdef DRAWTHREAD3DS
				{	/* the drawing of the frame runs on another core: how busy it was and how long the emulation had to wait for it (`draw` above) */
					if (frames) write_log("drawthread: %s, core %d, busy %lu us/frame, the emulation waited %lu us/frame at the end of the frame (longest %lu us, %lu frames over 1 ms)\n", drawthread_running () ? "on" : "OFF", drawthread_core (), drawthread_busy_us / frames, drawthread_wait_us / frames, drawthread_wait_max_us, drawthread_slow_waits);
					drawthread_busy_us = 0; drawthread_wait_us = 0; drawthread_wait_max_us = 0; drawthread_slow_waits = 0;
				}
#endif
				prof_log_report(frames);   /* zones: line, see prof3ds.h */
				{	/* the 68k wait-loop skip (idleskip.cpp): how many chunks it looked at, how often it skipped and what that saved */
					idleskip_stats_t *is = &idleskip_stats; unsigned long cyc_frame = frames ? is->cycles / frames : 0;
					write_log("idleskip: %s, chunks %u, probes %u (ok %u), skips %u, iterations %u, skipped %lu CPU cycles/frame (of about %lu), reval fails %u\n", mainMenu_idleSkip ? "on" : "off", is->chunks, is->probes, is->probes_ok, is->skips, is->iterations, cyc_frame, (unsigned long)(7093790UL / 50) << mainMenu_CPU_speed, is->reval_fail);
					memset (is, 0, sizeof *is);
					{	/* why known loops are not skipped, and which loops there are (idleskip.cpp, per frame like the zones line) */
						idleskip_diag_t d; unsigned i, fr = frames ? frames : 1;
						idleskip_diag_collect (&d);
						write_log("idleskip checks (per frame): tries %u | nothing done: less than 2 CPU cycles left %u, event too near %u, no whole iteration left %u | re-check failed: code %u, memory %u (not readable as plain memory %u), CIA %u, custom %u | probes that replaced a known loop (in the 5 s) %u | beam waits: iterations run for real %u (a second one needed in %u), not as the probe saw them %u | word reads of INTREQR and the like: iterations run for real %u, not as the probe saw them %u | not skipped because of the copper %u\n",
							d.tries / fr, d.no_time / fr, d.no_dist / fr, d.no_k / fr, d.f_code / fr, d.f_mem / fr, d.f_peek / fr, d.f_cia / fr, d.f_custom / fr, d.repl, d.beam_runs / fr, d.beam_second / fr, d.beam_fail / fr, d.word_runs / fr, d.word_fail / fr, d.no_room / fr);
						write_log("idleskip last failures (loop PC, size, address, value when probed, value now): memory %06x %u %06x %x %x | CIA %06x %u %06x %x %x | custom %06x %u %06x %x %x\n",
							d.last_mem.pc, d.last_mem.size, d.last_mem.addr, d.last_mem.rec, d.last_mem.now,
							d.last_cia.pc, d.last_cia.size, d.last_cia.addr, d.last_cia.rec, d.last_cia.now,
							d.last_custom.pc, d.last_custom.size, d.last_custom.addr, d.last_custom.rec, d.last_custom.now);
						for (i = 0; i < IR_COUNT; i++)   /* the loops that were probed and not accepted, by reason (not per frame: probes are rare) */
							if (d.rej[i].n)
								write_log("idleskip probes not accepted, %u in the 5 s: %s | the last: loop PC %06x, address %06x, size %u, value %x\n",
									d.rej[i].n, idleskip_rej_name[i], d.rej[i].pc, d.rej[i].addr, d.rej[i].size, d.rej[i].val);
						for (i = 0; i < 4; i++)
							if (d.ent[i].valid)
								write_log("idleskip loop %u: PC %06x, code from %06x, %u CPU cycles, %u instructions, %u reads (%u CIA), %u writes%s | per frame: skips %u, failed re-checks %u\n",
									i, d.ent[i].pc, d.ent[i].code, d.ent[i].p, d.ent[i].nb, d.ent[i].nr, d.ent[i].ncia, d.ent[i].nw, d.ent[i].beam == 1 ? ", waits for the beam" : d.ent[i].beam == 2 ? ", reads DMACONR, INTENAR or INTREQR as words" : "", d.ent[i].skips / fr, d.ent[i].fails / fr);
					}
				}
				log3ds_batch (0);
				t0 = last_synctime; spare = 0; frames = 0; worst = 0; slow = 0; disk_io_us = 0; disk_io_calls = 0;
				dbg_flip_us = 0; dbg_flip_max = 0; dbg_draw_us = 0; dbg_draw_max = 0;
			}
		}
#endif

		if(last_synctime - next_synctime > time_per_frame - 1000)
			adjust_idletime(0);
		else
			adjust_idletime(next_synctime - start);

#ifdef __3DS__
		/* Upstream forgives any frame that finishes more than ~15 ms late (schedule restarts from "now"), so every
		 * slow frame (SD card track read, heavy scene) permanently loses time even if the frames around it are
		 * fast. Allow catching up through up to 4 frames of lateness; only a longer stall restarts the schedule. */
		if(last_synctime - next_synctime > 4 * time_per_frame)
			next_synctime = last_synctime + time_per_frame * (1 + prefs_gfx_framerate);
		else
			next_synctime = next_synctime + time_per_frame * (1 + prefs_gfx_framerate);
#else
		if(last_synctime - next_synctime > time_per_frame - 5000)
			next_synctime = last_synctime + time_per_frame * (1 + prefs_gfx_framerate);
		else
			next_synctime = next_synctime + time_per_frame * (1 + prefs_gfx_framerate);
#endif
	}
#if defined(__SWITCH__)
	SDL_LockSurface (prSDLScreen);
#endif
#if !defined(__PSP2__) && !defined(__SWITCH__) && !defined(__3DS__)
	SDL_LockSurface (prSDLScreen);
	if(stylusClickOverride)
	{
		justClicked = 0;
		mouseMoving = 0;
	}
	else
	{
		if(justClicked)
		{
			buttonstate[0] = 0;
			buttonstate[2] = 0;
			justClicked = 0;
		}

		if(mouseMoving)
		{
			if(fcounter >= mainMenu_tapDelay)
			{
				if(doStylusRightClick)
			  {
					buttonstate[2] = 1;
        }
				else
			  {
					buttonstate[0] = 1;
  				mouseMoving = 0;
  				justClicked = 1;
  				fcounter = 0;
				}
			}
			fcounter++;
		}
	}
#endif // __PSP2__
	init_row_map();
}

void black_screen_now(void)
{
	SDL_FillRect(prSDLScreen,NULL,0);
	SDL_Flip(prSDLScreen);
}

static __inline__ int bitsInMask (unsigned long mask)
{
	/* count bits in mask */
	int n = 0;
	while (mask)
	{
		n += mask & 1;
		mask >>= 1;
	}
	return n;
}

static __inline__ int maskShift (unsigned long mask)
{
	/* determine how far mask is shifted */
	int n = 0;
	while (!(mask & 1))
	{
		n++;
		mask >>= 1;
	}
	return n;
}

static int get_color (int r, int g, int b, xcolnr *cnp)
{
	*cnp = SDL_MapRGB(prSDLScreen->format, r, g, b);
	arSDLColors[ncolors].r = r;
	arSDLColors[ncolors].g = g;
	arSDLColors[ncolors].b = b;

	ncolors++;
	return 1;
}

static int init_colors (void)
{
	int i;

	/* Truecolor: */
	red_bits = bitsInMask(prSDLScreen->format->Rmask);
	green_bits = bitsInMask(prSDLScreen->format->Gmask);
	blue_bits = bitsInMask(prSDLScreen->format->Bmask);
	red_shift = maskShift(prSDLScreen->format->Rmask);
	green_shift = maskShift(prSDLScreen->format->Gmask);
	blue_shift = maskShift(prSDLScreen->format->Bmask);
	alloc_colors64k (red_bits, green_bits, blue_bits, red_shift, green_shift, blue_shift);
	for (i = 0; i < 4096; i++)
		xcolors[i] = xcolors[i] * 0x00010001;

	return 1;
}

int graphics_setup (void)
{
    /* Initialize the SDL library */
    if ( SDL_Init(SDL_INIT_VIDEO) < 0 )
    {
        fprintf(stderr, "Unable to init SDL: %s\n", SDL_GetError());
        return 0;
    }
    return 1;
}

static void graphics_subinit (void)
{
	if (prSDLScreen == NULL)
	{
		fprintf(stderr, "Unable to set video mode: %s\n", SDL_GetError());
		return;
	}
	else
	{
		prSDLScreenPixels=(uae_u16 *)prSDLScreen->pixels;
		SDL_LockSurface(prSDLScreen);
		SDL_UnlockSurface(prSDLScreen);
		SDL_Flip(prSDLScreen);
		SDL_ShowCursor(SDL_DISABLE);
		/* Initialize structure for Amiga video modes */
		gfx_mem = (char *)prSDLScreen->pixels;
		gfx_rowbytes = prSDLScreen->pitch;
	}
	lastmx = lastmy = 0;
	newmousecounters = 0;
}

int graphics_init (void)
{
	int i,j;

	// this will hold the state of the mouse emulation toggle.  The start button
	// will enable mouse emulation, which will allow the joystick to move the 
	// mouse point (probably badly, but there you go).
	gp2xButtonRemappingOn = 0;
	show_volumecontrol = 0;

	graphics_subinit ();

	check_all_prefs();	

    if (!init_colors ())
		return 0;

    buttonstate[0] = buttonstate[1] = buttonstate[2] = 0;
    for (i = 256; i--;)
		uae4all_keystate[i] = 0;
  shiftWasPressed = 0;
  
    return 1;
}

static void graphics_subshutdown (void)
{
#ifndef AROS
    SDL_FreeSurface(prSDLScreen);
#endif
}

void graphics_leave (void)
{
    graphics_subshutdown ();
	SDL_VideoQuit();
    dumpcustom ();
}

/* Decode KeySyms. This function knows about all keys that are common
 * between different keyboard languages. */
static int kc_decode (SDL_keysym *prKeySym)
{
#ifdef PANDORA
  // Special handling of Pandora keyboard:
  // Some keys requires shift on Amiga, so we simulate shift...
  switch (prKeySym->sym)
  {
    case SDLK_COLON:
      return SIMULATE_SHIFT | AK_SEMICOLON;
    case SDLK_QUESTION:
      return SIMULATE_SHIFT | AK_SLASH;
    case SDLK_HASH:
      return SIMULATE_SHIFT | AK_3;
    case SDLK_DOLLAR:
      return SIMULATE_SHIFT | AK_4;
    case SDLK_QUOTEDBL:
      return SIMULATE_SHIFT | AK_QUOTE;
    case SDLK_PLUS:
      return SIMULATE_SHIFT | AK_EQUAL;
    case SDLK_AT:
      return SIMULATE_SHIFT | AK_2;
    case SDLK_LEFTPAREN:
      return SIMULATE_SHIFT | AK_9;
    case SDLK_RIGHTPAREN:
      return SIMULATE_SHIFT | AK_0;
    case SDLK_EXCLAIM:
      return SIMULATE_SHIFT | AK_1;
    case SDLK_UNDERSCORE:
      return SIMULATE_SHIFT | AK_MINUS;
    case SDLK_2:
      if(prKeySym->mod == KMOD_LSHIFT)
        return SIMULATE_SHIFT | AK_LBRACKET;
      break;
    case SDLK_3:
      if(prKeySym->mod == KMOD_LSHIFT)
        return SIMULATE_SHIFT | AK_RBRACKET;
      break;
    case SDLK_4:
      if(prKeySym->mod == KMOD_LSHIFT)
        return SIMULATE_SHIFT | AK_BACKQUOTE;
      break;
    case SDLK_9:
      if(prKeySym->mod == KMOD_LSHIFT)
        return SIMULATE_RELEASED_SHIFT | AK_LBRACKET;
      break;
    case SDLK_0:
      if(prKeySym->mod == KMOD_LSHIFT)
        return SIMULATE_RELEASED_SHIFT | AK_RBRACKET;
      break;
    case 124: // code for '|'
      return SIMULATE_SHIFT | AK_BACKSLASH;
  }
#endif
    switch (prKeySym->sym)
    {
    case SDLK_b: return AK_B;
    case SDLK_c: return AK_C;
    case SDLK_d: return AK_D;
    case SDLK_e: return AK_E;
    case SDLK_f: return AK_F;
    case SDLK_g: return AK_G;
    case SDLK_h: return AK_H;
    case SDLK_i: return AK_I;
    case SDLK_j: return AK_J;
    case SDLK_k: return AK_K;
    case SDLK_l: return AK_L;
    case SDLK_n: return AK_N;
    case SDLK_o: return AK_O;
    case SDLK_p: return AK_P;
    case SDLK_r: return AK_R;
    case SDLK_s: return AK_S;
    case SDLK_t: return AK_T;
    case SDLK_u: return AK_U;
    case SDLK_v: return AK_V;
    case SDLK_x: return AK_X;

    case SDLK_0: return AK_0;
    case SDLK_1: return AK_1;
    case SDLK_2: return AK_2;
    case SDLK_3: return AK_3;
    case SDLK_4: return AK_4;
    case SDLK_5: return AK_5;
    case SDLK_6: return AK_6;
    case SDLK_7: return AK_7;
    case SDLK_8: return AK_8;
    case SDLK_9: return AK_9;

    case SDLK_KP0: return AK_NP0;
    case SDLK_KP1: return AK_NP1;
    case SDLK_KP2: return AK_NP2;
    case SDLK_KP3: return AK_NP3;
    case SDLK_KP4: return AK_NP4;
    case SDLK_KP5: return AK_NP5;
    case SDLK_KP6: return AK_NP6;
    case SDLK_KP7: return AK_NP7;
    case SDLK_KP8: return AK_NP8;
    case SDLK_KP9: return AK_NP9;
    case SDLK_KP_DIVIDE: return AK_NPDIV;
    case SDLK_KP_MULTIPLY: return AK_NPMUL;
    case SDLK_KP_MINUS: return AK_NPSUB;
    case SDLK_KP_PLUS: return AK_NPADD;
    case SDLK_KP_PERIOD: return AK_NPDEL;
    case SDLK_KP_ENTER: return AK_ENT;

    case SDLK_F1: return AK_F1;
    case SDLK_F2: return AK_F2;
    case SDLK_F3: return AK_F3;
    case SDLK_F4: return AK_F4;
    case SDLK_F5: return AK_F5;
    case SDLK_F6: return AK_F6;
    case SDLK_F7: return AK_F7;
    case SDLK_F8: return AK_F8;
    case SDLK_F9: return AK_F9;
    case SDLK_F10: return AK_F10;

    case SDLK_BACKSPACE: return AK_BS;
    case SDLK_DELETE: return AK_DEL;
    case SDLK_LCTRL: return AK_CTRL;
    case SDLK_RCTRL: return AK_RCTRL;
    case SDLK_TAB: return AK_TAB;
    case SDLK_LALT: return AK_LALT;
    case SDLK_RALT: return AK_RALT;
    case SDLK_LMETA: return AK_LAMI;
    case SDLK_RMETA: return AK_RAMI;
    case SDLK_RETURN: return AK_RET;
    case SDLK_SPACE: return AK_SPC;
    case SDLK_LSHIFT: return AK_LSH;
    case SDLK_RSHIFT: return AK_RSH;
    case SDLK_ESCAPE: return AK_ESC;

    case SDLK_INSERT: return AK_HELP;
    case SDLK_HOME: return AK_NPLPAREN;
    case SDLK_END: return AK_NPRPAREN;
    case SDLK_CAPSLOCK: return AK_CAPSLOCK;

    case SDLK_UP: return AK_UP;
    case SDLK_DOWN: return AK_DN;
    case SDLK_LEFT: return AK_LF;
    case SDLK_RIGHT: return AK_RT;

    case SDLK_PAGEDOWN: return AK_LAMI;        /* PgDn mapped to left amiga */
    case SDLK_PAGEUP: return AK_RAMI;          /* PgUp mapped to right amiga */

    default: return -1;
    }
}

static int decode_us (SDL_keysym *prKeySym)
{
    switch(prKeySym->sym)
    {
	/* US specific */
    case SDLK_a: return AK_A;
    case SDLK_m: return AK_M;
    case SDLK_q: return AK_Q;
    case SDLK_y: return AK_Y;
    case SDLK_w: return AK_W;
    case SDLK_z: return AK_Z;
    case SDLK_LEFTBRACKET: return AK_LBRACKET;
    case SDLK_RIGHTBRACKET: return AK_RBRACKET;
    case SDLK_COMMA: return AK_COMMA;
    case SDLK_PERIOD: return AK_PERIOD;
    case SDLK_SLASH: return AK_SLASH;
    case SDLK_SEMICOLON: return AK_SEMICOLON;
    case SDLK_MINUS: return AK_MINUS;
    case SDLK_EQUALS: return AK_EQUAL;
	/* this doesn't work: */
    case SDLK_BACKQUOTE: return AK_QUOTE;
    case SDLK_QUOTE: return AK_BACKQUOTE;
    case SDLK_BACKSLASH: return AK_BACKSLASH;
    default: return -1;
    }
}

int keycode2amiga(SDL_keysym *prKeySym)
{
    int iAmigaKeycode = kc_decode(prKeySym);
    if (iAmigaKeycode == -1)
            return decode_us(prKeySym);
    return iAmigaKeycode;
}

static int refresh_necessary = 0;

void handle_events (void)
{
	SDL_Event rEvent;
	int iAmigaKeyCode;
	int i, j;
	int iIsHotKey = 0;

	/* Handle GUI events */
	gui_handle_events ();

#if defined(__PSP2__) || defined(__SWITCH__) || defined(__3DS__)
/* SDL events on PSP2 with all keyboard/mouse inputs for BT keyboard and mouse, and touch */
#ifdef __PSP2__	 // NOT __SWITCH__	
	if (mainMenu_touchControls) {
		psp2PollTouch();
	}
#endif
#ifdef __SWITCH__
	// need to call this once per frame
	if (mainMenu_touchControls)
		SWITCH_FinishSimulatedMouseClicks();
#endif
    while (SDL_PollEvent(&rEvent))
	{
#ifdef __SWITCH__
		if (mainMenu_touchControls)
			SWITCH_HandleTouch(&rEvent);
#endif
		switch (rEvent.type)
		{
		case SDL_QUIT:
			uae_quit();
			break;
		case SDL_KEYDOWN:
			iAmigaKeyCode = keycode2amiga(&(rEvent.key.keysym));
			if (iAmigaKeyCode >= 0)
			{
				if (!uae4all_keystate[iAmigaKeyCode])
				{
					uae4all_keystate[iAmigaKeyCode] = 1;
					record_key(iAmigaKeyCode << 1);
				}
			}
			break;
		case SDL_KEYUP:
			{
				iAmigaKeyCode = keycode2amiga(&(rEvent.key.keysym));
				if (iAmigaKeyCode >= 0)
				{
					uae4all_keystate[iAmigaKeyCode] = 0;
					record_key((iAmigaKeyCode << 1) | 1);
				}
			}
			break;
#ifdef __3DS__
		/* The SDL 3DS driver turns bottom-screen touches into *absolute* mouse events, which this
		 * loop would apply as relative motion. Ignored until the bottom-screen module (3ds/uibottom)
		 * is ported and turns touches into keyboard presses / touchpad movement. */
		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
		case SDL_MOUSEMOTION:
			break;
#else
		case SDL_MOUSEBUTTONDOWN:
			buttonstate[(rEvent.button.button-1)%3] = 1;
			break;
		case SDL_MOUSEBUTTONUP:
			buttonstate[(rEvent.button.button-1)%3] = 0;
			break;
		case SDL_MOUSEMOTION:
			mouse_state = true;
			int mouseScale = mainMenu_mouseMultiplier * 16;
			mouseScale /= 100;

			if (fast_mouse) mouseScale *= 3;
			if (slow_mouse) mouseScale /= 8;

			lastmx += rEvent.motion.xrel * mouseScale;
			lastmy += rEvent.motion.yrel * mouseScale;
			if(rEvent.motion.x == 0)
				lastmx -= mouseScale * 4;
			if(rEvent.motion.y == 0)
				lastmy -= mouseScale * 4;
			if(rEvent.motion.x == visibleAreaWidth-1)
				lastmx += mouseScale * 4;
			if(rEvent.motion.y == mainMenu_displayedLines-1)
				lastmy += mouseScale * 4;
			newmousecounters = 1;
			break;
#endif
		}
	}
#ifdef __3DS__
	/* bottom screen: touch keyboard + touchpad mouse + status bar (once per emulated frame) */
	{ PROF_ZONE(PZ_VUIB); uib_update(); }
#endif
#else
/* Event handling on non-PSP2 systems involves special hooks for certain keys */    
    while (SDL_PollEvent(&rEvent))
    {
		switch (rEvent.type)
		{
		case SDL_QUIT:
			uae_quit();
			break;
		case SDL_KEYDOWN:
			if(rEvent.key.keysym.sym==SDLK_PAGEUP)
				slow_mouse=true;
			if(gp2xMouseEmuOn)
			{
				if(rEvent.key.keysym.sym==SDLK_RSHIFT)
				{
					uae4all_keystate[AK_LALT] = 1;
					record_key(AK_LALT << 1);
				}
				if(rEvent.key.keysym.sym==SDLK_RCTRL || rEvent.key.keysym.sym==SDLK_END || rEvent.key.keysym.sym==SDLK_HOME)
				{
					uae4all_keystate[AK_RALT] = 1;
					record_key(AK_RALT << 1);
				}
				if(rEvent.key.keysym.sym==SDLK_PAGEDOWN)
				{
					uae4all_keystate[AK_DN] = 1;
					record_key(AK_DN << 1);
				}
			}
#ifdef ANDROIDSDL
			if (rEvent.key.keysym.sym==SDLK_F11)
#else
			if (rEvent.key.keysym.sym==SDLK_LALT)
#endif
			{
				{
					// only do this if the virtual keyboard isn't visible
					// state moves thus:
					// joystick mode (with virt keyboard on L and R)
					// mouse mode (with mouse buttons on L and R)
					// if specified:
					// remapping mode (with whatever's been supplied)
					// back to start of state
					
#ifndef PANDORA
					if (!hasGp2xButtonRemapping)
					{
						// skip the remapping state
						gp2xMouseEmuOn = !gp2xMouseEmuOn;
					}
					else
					{
#endif
						// start condition is gp2xMouseEmuOn = 0, gp2xButtonRemappingOn = 0
						if (!gp2xButtonRemappingOn && !gp2xMouseEmuOn)
						{
							// move to mouse emu mode
							gp2xMouseEmuOn = 1;
							gp2xButtonRemappingOn = 0;
						}
						else if (gp2xMouseEmuOn && !gp2xButtonRemappingOn)
						{
						// move to button remapping mode
						gp2xMouseEmuOn = 0;
						gp2xButtonRemappingOn = 1;
						}
						else if (!gp2xMouseEmuOn && gp2xButtonRemappingOn)
						{
							gp2xMouseEmuOn = 0;
							gp2xButtonRemappingOn = 0;
						}
							if (!gp2xMouseEmuOn)
								togglemouse();
#ifndef PANDORA
					}
#endif
				show_inputmode = 1;
				}
			}

#ifndef PANDORA
			if (gp2xButtonRemappingOn)
#endif
			{
				if (rEvent.key.keysym.sym==SDLK_RSHIFT || rEvent.key.keysym.sym==SDLK_RCTRL)
					doStylusRightClick = 1;
			}
			if (rEvent.key.keysym.sym!=SDLK_UP && rEvent.key.keysym.sym!=SDLK_DOWN && rEvent.key.keysym.sym!=SDLK_LEFT &&
				rEvent.key.keysym.sym!=SDLK_RIGHT && rEvent.key.keysym.sym!=SDLK_PAGEUP && rEvent.key.keysym.sym!=SDLK_PAGEDOWN &&
#ifdef ANDROIDSDL
				rEvent.key.keysym.sym!=SDLK_HOME && rEvent.key.keysym.sym!=SDLK_END && rEvent.key.keysym.sym!=SDLK_F11 &&
				rEvent.key.keysym.sym!=SDLK_F12 && rEvent.key.keysym.sym!=SDLK_F13 && rEvent.key.keysym.sym!=SDLK_RCTRL)
#else
				rEvent.key.keysym.sym!=SDLK_HOME && rEvent.key.keysym.sym!=SDLK_END && rEvent.key.keysym.sym!=SDLK_LALT &&
				rEvent.key.keysym.sym!=SDLK_LCTRL && rEvent.key.keysym.sym!=SDLK_RSHIFT && rEvent.key.keysym.sym!=SDLK_RCTRL)
#endif
			{
				iAmigaKeyCode = keycode2amiga(&(rEvent.key.keysym));
				if (iAmigaKeyCode >= 0)
				{
#ifdef PANDORA
				  if(iAmigaKeyCode & SIMULATE_SHIFT)
			    {
            // We need to simulate shift
            iAmigaKeyCode = iAmigaKeyCode & 0x1ff;
            shiftWasPressed = uae4all_keystate[AK_LSH];
            if(!shiftWasPressed)
            {
              uae4all_keystate[AK_LSH] = 1;
              record_key(AK_LSH << 1);
            }
			    }
				  if(iAmigaKeyCode & SIMULATE_RELEASED_SHIFT)
			    {
            // We need to simulate released shift
            iAmigaKeyCode = iAmigaKeyCode & 0x1ff;
            shiftWasPressed = uae4all_keystate[AK_LSH];
            if(shiftWasPressed)
            {
              uae4all_keystate[AK_LSH] = 0;
              record_key((AK_LSH << 1) | 1);
            }
			    }
#endif
					if (!uae4all_keystate[iAmigaKeyCode])
					{
						uae4all_keystate[iAmigaKeyCode] = 1;
						record_key(iAmigaKeyCode << 1);
					}
				}
			}
			break;
		case SDL_KEYUP:
			if(rEvent.key.keysym.sym==SDLK_PAGEUP)
				slow_mouse = false;
			if(gp2xMouseEmuOn)
			{
				if(rEvent.key.keysym.sym==SDLK_RSHIFT)
				{
					uae4all_keystate[AK_LALT] = 0;
					record_key((AK_LALT << 1) | 1);
				}
				if(rEvent.key.keysym.sym==SDLK_RCTRL || rEvent.key.keysym.sym==SDLK_END || rEvent.key.keysym.sym==SDLK_HOME)
				{
					uae4all_keystate[AK_RALT] = 0;
					record_key((AK_RALT << 1) | 1);
				}
				if(rEvent.key.keysym.sym==SDLK_PAGEDOWN)
				{
					uae4all_keystate[AK_DN] = 0;
					record_key((AK_DN << 1) | 1);
				}
			}
#ifndef PANDORA
			if (gp2xButtonRemappingOn)
#endif
			{
				if (rEvent.key.keysym.sym==SDLK_RSHIFT || rEvent.key.keysym.sym==SDLK_RCTRL)
			  {
					doStylusRightClick = 0;
  				mouseMoving = 0;
  				justClicked = 0;
  				fcounter = 0;
  				buttonstate[2] = 0;
				}
			}
#ifdef ANDROIDSDL
			if (rEvent.key.keysym.sym==SDLK_F11)
#else
			if (rEvent.key.keysym.sym==SDLK_LALT)
#endif
			{
				show_inputmode = 0;
			}
			if (rEvent.key.keysym.sym!=SDLK_UP && rEvent.key.keysym.sym!=SDLK_DOWN && rEvent.key.keysym.sym!=SDLK_LEFT &&
				rEvent.key.keysym.sym!=SDLK_RIGHT && rEvent.key.keysym.sym!=SDLK_PAGEUP && rEvent.key.keysym.sym!=SDLK_PAGEDOWN &&
#ifdef ANDROIDSDL
				rEvent.key.keysym.sym!=SDLK_HOME && rEvent.key.keysym.sym!=SDLK_END && rEvent.key.keysym.sym!=SDLK_F11 &&
				rEvent.key.keysym.sym!=SDLK_F12 && rEvent.key.keysym.sym!=SDLK_F13 && rEvent.key.keysym.sym!=SDLK_RCTRL)
#else
				rEvent.key.keysym.sym!=SDLK_HOME && rEvent.key.keysym.sym!=SDLK_END && rEvent.key.keysym.sym!=SDLK_LALT &&
				rEvent.key.keysym.sym!=SDLK_LCTRL && rEvent.key.keysym.sym!=SDLK_RSHIFT && rEvent.key.keysym.sym!=SDLK_RCTRL)
#endif
			{
				iAmigaKeyCode = keycode2amiga(&(rEvent.key.keysym));
				if (iAmigaKeyCode >= 0)
				{
#ifdef PANDORA
				  if(iAmigaKeyCode & SIMULATE_SHIFT)
			    {
            // We needed to simulate shift
            iAmigaKeyCode = iAmigaKeyCode & 0x1ff;
            if(!shiftWasPressed)
            {
              uae4all_keystate[AK_LSH] = 0;
              record_key((AK_LSH << 1) | 1);
              shiftWasPressed = 0;
            }
			    }
				  if(iAmigaKeyCode & SIMULATE_RELEASED_SHIFT)
			    {
            // We needed to simulate released shift
            iAmigaKeyCode = iAmigaKeyCode & 0x1ff;
            if(shiftWasPressed)
            {
              uae4all_keystate[AK_LSH] = 1;
              record_key(AK_LSH << 1);
              shiftWasPressed = 0;
            }
			    }
#endif
					uae4all_keystate[iAmigaKeyCode] = 0;
					record_key((iAmigaKeyCode << 1) | 1);
				}
			}
			break;
		case SDL_MOUSEBUTTONDOWN:
		if (!gp2xButtonRemappingOn)
			buttonstate[(rEvent.button.button-1)%3] = 1;
			break;
		case SDL_MOUSEBUTTONUP:
		if (!gp2xButtonRemappingOn)
			buttonstate[(rEvent.button.button-1)%3] = 0;
			break;
		case SDL_MOUSEMOTION:
			mouse_state = true;
			if(gp2xButtonRemappingOn)
			{
				lastmx = 16 * (rEvent.motion.x*2 - mainMenu_stylusOffset + moved_x + stylusAdjustX >> 1);
				lastmy = 16 * (rEvent.motion.y*2 - mainMenu_stylusOffset + moved_y + stylusAdjustY >> 1);
				//mouseMoving = 1;
			}
			else if(slow_mouse)
			{
				lastmx += 16 * rEvent.motion.xrel;
				lastmy += 16 * rEvent.motion.yrel;
				if(rEvent.motion.x == 0)
					lastmx -= 2*16;
				if(rEvent.motion.y == 0)
					lastmy -= 2*16;
				if(rEvent.motion.x == visibleAreaWidth-1)
					lastmx += 2*16;
				if(rEvent.motion.y == mainMenu_displayedLines-1)
					lastmy += 2*16;
			}
			else
			{
				int mouseScale = mainMenu_mouseMultiplier * 4 * 16;
				mouseScale /= 100;

				lastmx += rEvent.motion.xrel * mouseScale;
				lastmy += rEvent.motion.yrel * mouseScale;
				if(rEvent.motion.x == 0)
					lastmx -= mouseScale * 4;
				if(rEvent.motion.y == 0)
					lastmy -= mouseScale * 4;
				if(rEvent.motion.x == visibleAreaWidth-1)
					lastmx += mouseScale * 4;
				if(rEvent.motion.y == mainMenu_displayedLines-1)
					lastmy += mouseScale * 4;
			}
			newmousecounters = 1;
			break;
		}
	}

#endif // __PSP2__

	if (mouse_state==false)
	{
		mouse_x = 0;
		mouse_y = 0;
		newmousecounters = 1;
	}
}

int needmousehack (void)
{
	return 1;
}

int lockscr (void)
{
    SDL_LockSurface(prSDLScreen);
    return 1;
}

void unlockscr (void)
{
    SDL_UnlockSurface(prSDLScreen);
}

void gui_purge_events(void)
{
	SDL_Event event;
	SDL_Delay(150);
	while(SDL_PollEvent(&event))
		SDL_Delay(10);
	keybuf_init();
}
