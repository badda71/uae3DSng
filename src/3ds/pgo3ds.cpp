/* Profile-guided optimization, training build (`make release PGO=generate`, which defines PGO_GENERATE3DS).
 *
 * The compiler counts how often every branch runs. Normally libgcov writes one file per source file at exit; here the
 * counters are collected from a section of their own (-fprofile-info-section=pgo_info) and written into one file on the SD
 * card when the app is quit. tools/pgo_unpack.py splits that file into the .gcda files that `PGO=use` reads.
 * In every other build this file is empty. */
#ifdef PGO_GENERATE3DS

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pgo3ds.h"

extern "C" {
#include <gcov.h>   /* has no C++ guard of its own */
}

#ifndef PGO_FILE
#define PGO_FILE "sdmc:/3ds/uae3DSng/uae3DSng.pgo"
#endif

/* set by the linker around the section "pgo_info": one pointer per instrumented source file */
extern "C" const struct gcov_info *const __start_pgo_info[];
extern "C" const struct gcov_info *const __stop_pgo_info[];

struct PgoUnit {
	char name[128];
	unsigned char *data;
	size_t len, cap;
	bool failed;
};

static void pgo_name (const char *path, void *arg)
{
	PgoUnit *u = (PgoUnit *) arg;
	const char *base = strrchr (path, '/');   /* the path on the build machine means nothing here */
	snprintf (u->name, sizeof u->name, "%s", base ? base + 1 : path);
}

static void pgo_data (const void *p, unsigned n, void *arg)
{
	PgoUnit *u = (PgoUnit *) arg;
	if (u->len + n > u->cap) {
		size_t cap = (u->len + n) * 2 + 4096;
		unsigned char *d = (unsigned char *) realloc (u->data, cap);
		if (!d) {
			u->failed = true;
			return;
		}
		u->data = d;
		u->cap = cap;
	}
	memcpy (u->data + u->len, p, n);
	u->len += n;
}

static void *pgo_alloc (unsigned n, void *arg)
{
	return malloc (n);   /* the app is ending, nothing is freed */
}

void pgo3ds_write (char *msg, size_t size)
{
	static bool done = false;
	if (done) {
		snprintf (msg, size, "The profile is already written.");
		return;
	}
	FILE *f = fopen (PGO_FILE, "wb");
	if (!f) {
		snprintf (msg, size, "Profile NOT written: cannot create the file (%s).", strerror (errno));
		return;
	}
	PgoUnit u = { "", NULL, 0, 0, false };
	unsigned count = 0;
	unsigned long total = 0;
	const struct gcov_info *const *p = __start_pgo_info;
	__asm__ ("" : "+r" (p));   /* the compiler must not reason about where the two symbols are */

	fputs ("UAEPGO1\n", f);
	fflush (f);   /* flushed part by part: after a crash the file shows how far it got */
	for (; p != __stop_pgo_info && !u.failed; ++p) {
		u.len = 0;
		__gcov_info_to_gcda (*p, pgo_name, pgo_data, pgo_alloc, &u);
		fprintf (f, "%s %u\n", u.name, (unsigned) u.len);
		fwrite (u.data, 1, u.len, f);
		fflush (f);
		total += u.len;
		count++;
	}
	if (!u.failed)
		fprintf (f, "END %u\n", count);   /* without this line the unpacker rejects the file */
	bool bad = ferror (f) != 0;
	if (fclose (f))
		bad = true;
	free (u.data);

	if (u.failed)
		snprintf (msg, size, "Profile NOT complete: out of memory after %u parts.", count);
	else if (bad)
		snprintf (msg, size, "Profile NOT complete: writing the file failed.");
	else {
		done = true;
		snprintf (msg, size, "Profile written: %u parts, %lu KB, in /3ds/uae3DSng/uae3DSng.pgo", count, (total + 1023) / 1024);
	}
}

static void pgo_at_exit (void)
{
	char msg[160];
	pgo3ds_write (msg, sizeof msg);
}

/* do_leave_program() writes the profile before it shuts anything down; atexit() is for the ways out that do not pass there */
static struct PgoRegister {
	PgoRegister () { atexit (pgo_at_exit); }
} pgo_register;

#endif
