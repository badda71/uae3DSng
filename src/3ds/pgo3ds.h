#ifndef PGO3DS_H
#define PGO3DS_H

#ifdef PGO_GENERATE3DS   /* training build only, see pgo3ds.cpp */
#include <stddef.h>

/* Writes the profile to the SD card, once; msg gets a sentence about what happened. */
void pgo3ds_write (char *msg, size_t size);
#endif

#endif
