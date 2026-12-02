// Fuzz harness: the vendored ChaN FatFs (Middlewares/Third_Party/FatFs/src/ff.c, configured by
// src/sys/ffconf.h) on an attacker-supplied volume — what plugging a crafted SD card / USB stick
// into a Daisy feeds it. The input is the raw volume image (boot sector/BPB, FAT, directories,
// LFN entries, file data). The harness mounts it, walks the tree, stats/opens/reads/seeks every
// file, runs daisy::WavParser over each file through upstream's FatFs daisy::FileReader
// (FILEIO_ENABLE_FATFS_READER, the WavPlayer path), queries free space, then unmounts.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#define FILEIO_ENABLE_FATFS_READER 1
#include "ff.h"
#include "util/WavParser.h"
#include "ramdisk_diskio.h"

static volatile uint32_t sink;
static int               g_budget;

static void ReadFile(const char* path)
{
    FIL f;
    if(f_open(&f, path, FA_READ) != FR_OK)
        return;
    BYTE buf[512];
    UINT br  = 0;
    int  rds = 0;
    while(rds++ < 64 && f_read(&f, buf, sizeof(buf), &br) == FR_OK && br > 0)
        sink = sink + buf[0] + br;
    f_lseek(&f, f_size(&f) / 2);
    if(f_read(&f, buf, 17, &br) == FR_OK)
        sink = sink + br;
    {
        daisy::FileReader r(&f);
        daisy::WavParser  p;
        if(p.parse(r))
            sink = sink + p.dataSize() + p.info().numChannels;
    }
    f_close(&f);
}

static void Walk(const char* path, int depth)
{
    DIR dir;
    if(depth > 6 || f_opendir(&dir, path) != FR_OK)
        return;
    FILINFO fno;
    while(g_budget-- > 0)
    {
        if(f_readdir(&dir, &fno) != FR_OK || fno.fname[0] == 0)
            break;
        if(strcmp(fno.fname, ".") == 0 || strcmp(fno.fname, "..") == 0)
            continue;
        std::string child = std::string(path) + "/" + fno.fname;
        FILINFO     st;
        if(f_stat(child.c_str(), &st) == FR_OK)
            sink = sink + st.fsize + st.fattrib;
        if(fno.fattrib & AM_DIR)
            Walk(child.c_str(), depth + 1);
        else
            ReadFile(child.c_str());
    }
    f_closedir(&dir);
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if(size > RAMDISK_MAX_BYTES)
        size = RAMDISK_MAX_BYTES;
    std::vector<BYTE> disk(data, data + size);
    ramdisk_attach(disk.data(), disk.size());

    FATFS fs;
    std::memset(&fs, 0, sizeof(fs));
    g_budget = 256;
    if(f_mount(&fs, "0:", 1) == FR_OK)
    {
        Walk("0:", 0);
        DWORD  nclst = 0;
        FATFS* pfs   = nullptr;
        if(f_getfree("0:", &nclst, &pfs) == FR_OK)
            sink = sink + nclst;
    }
    f_mount(nullptr, "0:", 0);
    ramdisk_attach(nullptr, 0);
    return 0;
}
