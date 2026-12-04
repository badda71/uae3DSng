/*
 * uae3DSng - free space on the SD card. See sdspace3ds.h.
 */
#include "sdspace3ds.h"

#include <3ds.h>

extern "C" long long sdspace3ds_free(void)
{
    FS_ArchiveResource res;
    if (R_FAILED(FSUSER_GetSdmcArchiveResource(&res)))
        return -1;
    return (long long)res.freeClusters * (long long)res.clusterSize;
}
