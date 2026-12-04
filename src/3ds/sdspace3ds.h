/*
 * uae3DSng - free space on the SD card.
 */
#ifndef SDSPACE3DS_H
#define SDSPACE3DS_H

#ifdef __cplusplus
extern "C" {
#endif

/* Free bytes on the SD card, or -1 when the system does not tell. */
long long sdspace3ds_free(void);

#ifdef __cplusplus
}
#endif

#endif
