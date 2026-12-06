/*
 * uae3DSng - drawing the picture on a second core, see drawthread.h.
 *
 * Protocol (emulation thread = E, draw thread = D, one frame):
 *   E  drawthread_frame_start()     D is idle (waiting on ev_work); dt_word = a new frame number, no lines
 *   E  ... emulates lines, every 16th finished line: drawthread_publish(n)
 *        barrier; dt_word = frame | n; barrier; ev_work signalled
 *   D  wakes, reads dt_word, barrier, draws the lines below n (dt_fn), again if dt_word has changed meanwhile, sleeps
 *   E  drawthread_finish(n)         dt_word = frame | DT_FINAL | n; ...; waits for ev_done
 *   D  when dt_word is unchanged after a drawing pass: remembers it; if it has DT_FINAL: signals ev_done; sleeps
 * The frame number, the final flag and the limit are one word, so D can never mix up an older "final" with the current one, and a
 * wake-up left over from the previous frame (an event signalled while D was busy) finds the word it has already handled and does
 * nothing: D never calls dt_fn without new work, so it can never run while E sets up the next frame.
 * Everything E wrote before the barrier (the recorded data of the lines below the limit) is visible to D after its barrier,
 * and everything D wrote (the pixels) is visible to E after ev_done.
 *
 * If D does not answer within a second (starved core, ...) drawing is switched off for the rest of the session: the frame is
 * finished by waiting longer, later frames are drawn by the emulation thread as without this file.
 */
#ifdef DRAWTHREAD3DS

extern "C" {
#include <3ds/types.h>
#include <3ds/svc.h>
#include <3ds/synchronization.h>
#include <3ds/thread.h>
#include <3ds/services/apt.h>
}
#include <stdio.h>
#include <stdlib.h>
#include "drawthread.h"
#include "log3ds.h"
#include "prof3ds.h"

#define DT_FINAL	0x10000			/* in dt_word: the frame has no more lines; bits 17..31: frame number, bits 0..15: limit */
#define DT_FRAME	0x20000
#define DT_STACK	0x10000			/* 64 KB: the drawing functions only use small local arrays */
#define DT_BATCH	15			/* publish() wakes the thread on every 16th line */
#define DT_TIMEOUT_NS	1000000000LL

/* dt_word is handed over with explicit barriers (libctru's __dmb) on the device. The host test (DT_TEST_ATOMICS, not used in any real build)
 * uses C11 acquire/release accesses instead so that ThreadSanitizer can check the same ordering. */
#ifdef DT_TEST_ATOMICS
#define DT_LOAD(p)	__atomic_load_n((p), __ATOMIC_ACQUIRE)
#define DT_STORE(p, v)	__atomic_store_n((p), (v), __ATOMIC_RELEASE)
#else
#define DT_LOAD(p)	(*(p))
#define DT_STORE(p, v)	(*(p) = (v))
#endif

static drawthread_fn dt_fn;
static Thread dt_thread;
static LightEvent ev_work, ev_done;
static volatile unsigned dt_word;		/* frame number | DT_FINAL | lines below (dt_word & 0xFFFF) are final */
static unsigned dt_frame_no;			/* emulation thread only */
static volatile int dt_running, dt_off;
static int dt_core = -1;

unsigned long drawthread_busy_us, drawthread_wait_us;

#ifdef DIAG3DS
static inline unsigned long now_us(void) { return (unsigned long)(svcGetSystemTick() / 268ULL); }   /* 268.1 ticks per us */
#endif

static void thread_main(void *arg)
{
	(void)arg;
#ifdef DIAG3DS
	{	/* the zone timer of prof3ds.h is not thread safe: calls made on this stack are ignored there */
		unsigned long sp = (unsigned long)__builtin_frame_address(0);
		prof_skip_hi = sp + 1024;
		prof_skip_lo = sp - DT_STACK + 2048;
	}
#endif
	unsigned handled = ~0u;			/* the last word D has completely handled */
	for (;;) {
		LightEvent_Wait(&ev_work);
		for (;;) {
			unsigned v = DT_LOAD(&dt_word);
			__dmb();
			if (v == handled)
				break;			/* a wake-up left over from earlier: nothing new */
			if (v & 0xFFFF) {
#ifdef DIAG3DS
				unsigned long t0 = now_us();
#endif
				dt_fn(v & 0xFFFF);
#ifdef DIAG3DS
				drawthread_busy_us += now_us() - t0;
#endif
			}
			__dmb();
			if (DT_LOAD(&dt_word) != v)
				continue;		/* more lines were published while drawing */
			handled = v;
			if (v & DT_FINAL)
				LightEvent_Signal(&ev_done);
			break;
		}
	}
}

int drawthread_start(drawthread_fn fn)
{
	if (dt_running)
		return 1;
	bool n3 = false;
	APT_CheckNew3DS(&n3);
	if (!n3) {
		log3ds("drawthread: not a New 3DS, drawing stays in the emulation thread\n");
		return 0;
	}
	dt_fn = fn;
	dt_word = 0;
	LightEvent_Init(&ev_work, RESET_ONESHOT);
	LightEvent_Init(&ev_done, RESET_ONESHOT);
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	dt_thread = threadCreate(thread_main, NULL, DT_STACK, prio, 2, false);
	if (dt_thread) {
		dt_core = 2;
	} else {
		/* core 2 is refused without "CanAccessCore2" in the exheader (.3dsx started by a loader without it): try the system core */
		Result r = APT_SetAppCpuTimeLimit(80); (void)r;
		dt_thread = threadCreate(thread_main, NULL, DT_STACK, prio, 1, false);
		if (dt_thread)
			dt_core = 1;
		log3ds("drawthread: core 2 refused, APT_SetAppCpuTimeLimit(80) = %08x, core 1 %s\n", (unsigned)r, dt_thread ? "ok" : "refused");
	}
	if (!dt_thread) {
		log3ds("drawthread: no core available, drawing stays in the emulation thread\n");
		return 0;
	}
	log3ds("drawthread: drawing runs on core %d\n", dt_core);
	dt_running = 1;
	return 1;
}

int drawthread_running(void) { return dt_running && !dt_off; }
int drawthread_core(void) { return dt_core; }

void drawthread_frame_start(void)
{
	if (!drawthread_running())
		return;
	/* D is idle here: the previous frame ended with drawthread_finish() */
	LightEvent_Clear(&ev_done);
	dt_frame_no += DT_FRAME;
	__dmb();
	DT_STORE(&dt_word, dt_frame_no);
	__dmb();
}

void drawthread_publish(int limit)
{
	if ((limit & DT_BATCH) != 0 || !drawthread_running())
		return;
	__dmb();				/* the recorded data of the lines must be visible before the limit that announces them */
	DT_STORE(&dt_word, dt_frame_no | (unsigned)limit);
	__dmb();
	LightEvent_Signal(&ev_work);
}

void drawthread_finish(int limit)
{
	if (!dt_running)
		return;
#ifdef DIAG3DS
	unsigned long t0 = now_us();
#endif
	__dmb();
	DT_STORE(&dt_word, dt_frame_no | DT_FINAL | (unsigned)limit);
	__dmb();
	LightEvent_Signal(&ev_work);
	if (LightEvent_WaitTimeout(&ev_done, DT_TIMEOUT_NS)) {
		/* D has not answered in a second: stop using it, wait for it once more (it may only be slow), then carry on */
		dt_off = 1;
		log3ds("drawthread: no answer within 1 s (limit %d), drawing switched off\n", limit);
		LightEvent_WaitTimeout(&ev_done, 4 * DT_TIMEOUT_NS);
	}
	__dmb();
#ifdef DIAG3DS
	drawthread_wait_us += now_us() - t0;
#endif
}

#endif   /* DRAWTHREAD3DS */
