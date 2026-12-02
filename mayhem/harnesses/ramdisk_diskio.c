/* RAM-disk diskio for host fuzzing of the vendored ChaN FatFs (Middlewares/Third_Party/FatFs).
 * On the device, src/util/sd_diskio.c / usbh_diskio.c serve sectors of the SD card / USB stick;
 * here the sectors are the fuzz input (a copy, so FatFs may write back to it). Replaces only the
 * hardware I/O layer — ff.c itself is compiled unmodified. */
#include <string.h>
#include "ff.h"
#include "diskio.h"
#include "ramdisk_diskio.h"

static BYTE* g_disk;
static DWORD g_sectors;

void ramdisk_attach(BYTE* buf, size_t len)
{
    g_disk    = buf;
    g_sectors = (DWORD)(len / 512);
}

DSTATUS disk_initialize(BYTE pdrv) { return (pdrv == 0 && g_disk) ? 0 : STA_NOINIT; }
DSTATUS disk_status(BYTE pdrv) { return (pdrv == 0 && g_disk) ? 0 : STA_NOINIT; }

DRESULT disk_read(BYTE pdrv, BYTE* buff, DWORD sector, UINT count)
{
    if(pdrv != 0 || !g_disk)
        return RES_NOTRDY;
    if(sector >= g_sectors || count > g_sectors - sector)
        return RES_PARERR;
    memcpy(buff, g_disk + (size_t)sector * 512, (size_t)count * 512);
    return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE* buff, DWORD sector, UINT count)
{
    if(pdrv != 0 || !g_disk)
        return RES_NOTRDY;
    if(sector >= g_sectors || count > g_sectors - sector)
        return RES_PARERR;
    memcpy(g_disk + (size_t)sector * 512, buff, (size_t)count * 512);
    return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void* buff)
{
    if(pdrv != 0 || !g_disk)
        return RES_NOTRDY;
    switch(cmd)
    {
        case CTRL_SYNC: return RES_OK;
        case GET_SECTOR_COUNT: *(DWORD*)buff = g_sectors; return RES_OK;
        case GET_SECTOR_SIZE: *(WORD*)buff = 512; return RES_OK;
        case GET_BLOCK_SIZE: *(DWORD*)buff = 1; return RES_OK;
        default: return RES_PARERR;
    }
}

/* Fixed timestamp: results must depend only on the input. 2020-01-01 00:00:00 */
DWORD get_fattime(void) { return ((DWORD)(2020 - 1980) << 25) | (1u << 21) | (1u << 16); }
