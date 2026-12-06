/*
 * uae3DSng - crash-safe debug log on the SD card (sdmc:/3ds/uae3DSng/uae3DSng.log)
 *
 * Only built when DIAG3DS is defined (diagnostics build: `make`, or `make release DIAG=1`). In a release build every call
 * below compiles to nothing (its arguments are not evaluated) and no log file is written.
 *
 * Every line is written (fflush) before returning, except between log3ds_batch(1) and log3ds_batch(0) (the periodic speed report:
 * 13 lines, one SD card write instead of 13 x 29 ms). Outside of emulation (start-up, menus, shutdown) it is also
 * fsync'ed, so the last line survives a freeze/hard reset and shows where the emulator stopped. While frames are
 * being emulated ("lazy" mode) the fsync - which costs 10..90 ms on the SD card - is deferred: log3ds_tick() does it
 * at most every 2 s, inside the frame limiter's idle time. stdout/stderr (printf from the core and the SDL fork) go to
 * stdout.log in the same folder. write_log() is mapped to log3ds() on 3DS (see include/sysdeps.h).
 */
#ifndef LOG3DS_H
#define LOG3DS_H

#ifdef DIAG3DS

#ifdef __cplusplus
extern "C" {
#endif

void log3ds(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void log3ds_mem(const char *tag);   /* free application memory / linear heap / malloc usage */
unsigned log3ds_linear_free_kb(void);   /* free linear memory (textures, audio, bottom-screen images), in KB */

void log3ds_batch(int on);               /* 1: collect the following lines in memory; 0: write them with one SD card round trip */
void log3ds_lazy(int on);                /* 1: do not fsync every line (emulation running); 0: sync now and from here on */
void log3ds_tick(unsigned slack_us);     /* once per emulated frame: enters lazy mode, syncs pending lines when due */

#ifdef __cplusplus
}
#endif

#else   /* release build: no log */

#define log3ds(...)              ((void) 0)
#define log3ds_mem(tag)          ((void) 0)
#define log3ds_batch(on)         ((void) 0)
#define log3ds_lazy(on)          ((void) 0)
#define log3ds_tick(slack_us)    ((void) 0)
#define log3ds_linear_free_kb()  0u

#endif
#endif
