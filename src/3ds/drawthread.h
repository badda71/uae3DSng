/*
 * uae3DSng - drawing the picture on a second core (built with `make release DRAWTHREAD=1`, -DDRAWTHREAD3DS).
 *
 * The emulator records every line of a frame (line decisions, colour tables, sprite entries, bitplane data) and draws the
 * whole frame at vsync (drawing.cpp: finish_drawing_frame). The recorded data of a line does not change once the line is
 * finished (hsync_record_line_state), and the drawing does not feed anything back into the emulated machine, so the
 * lines can be drawn by another thread while the emulation goes on with the rest of the frame: the emulation publishes
 * "lines below N are final" every 16 lines, the thread draws what has been published, and at the end of the frame the
 * emulation waits for the last few lines. Frame N is therefore drawn while frame N is emulated, not after it.
 *
 * Only on a New 3DS (4 cores), on core 2 (needs "CanAccessCore2" in the exheader) or, if that is refused, on the system
 * core 1 (APT_SetAppCpuTimeLimit). Everywhere else drawthread_start() fails and the drawing stays in the emulation thread
 * exactly as before. See PORTING.md "Drawing on a second core".
 */
#ifndef UAE3DS_DRAWTHREAD_H
#define UAE3DS_DRAWTHREAD_H

#ifdef DRAWTHREAD3DS

#ifdef __cplusplus
extern "C" {
#endif

/* The function the thread runs: draws all lines of the frame below `limit` that are not drawn yet (resumable: it is called again with a
 * larger limit). It runs on the draw thread; nothing else may touch what it reads or writes until drawthread_finish() has returned. */
typedef void (*drawthread_fn)(int limit);

int  drawthread_start(drawthread_fn fn);    /* once; 1 = the thread runs (core in drawthread_core()), 0 = drawing stays synchronous */
int  drawthread_running(void);
int  drawthread_core(void);
void drawthread_frame_start(void);          /* emulation thread: a new frame begins; the draw thread is idle */
void drawthread_publish(int limit);         /* emulation thread: lines below `limit` are final (cheap: only every 16th call wakes the thread) */
void drawthread_finish(int limit);          /* emulation thread: lines below `limit` are final and there are no more; returns when all of them are drawn */

extern unsigned long drawthread_busy_us;    /* diagnostics: time the thread spent drawing since the last speed line (read by sdlgfx.cpp) */
extern unsigned long drawthread_wait_us;    /* diagnostics: time the emulation waited in drawthread_finish() */
extern unsigned long drawthread_wait_max_us; /* diagnostics: the longest single wait, and how many waits took more than 1 ms */
extern unsigned long drawthread_slow_waits;

#ifdef __cplusplus
}
#endif

#endif   /* DRAWTHREAD3DS */

#endif
