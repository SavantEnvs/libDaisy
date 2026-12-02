// Fuzz harness: daisy::FileTable<N> (src/util/FileTable.h) — the directory index sample/wavetable
// players build from removable media: Fill() filters directory entries by attributes, size and
// suffix, copies names into fixed slots and sorts them; WriteLog() writes the index back to the
// card. FatFs (ff.c, unmodified) runs over a RAM disk holding the fuzz input as the volume image,
// so the FILINFO records Fill() consumes come from the crafted volume.
#include <cstddef>
#include <cstdint>
#include <cstdio> // FileTable.h uses sprintf without including it
#include <cstring>
#include <vector>
#include "ff.h"
#include "util/FileTable.h"
#include "ramdisk_diskio.h"

static volatile uint32_t sink;

template <size_t N>
static void Exercise(const char* path, const char* suffix, bool log)
{
    daisy::FileTable<N> table;
    table.Clear();
    table.Fill(path, suffix);
    for(size_t i = 0; i < table.GetNumFiles(); i++)
        sink = sink + table.GetFileSize(i) + (uint8_t)table.GetFileName(i)[0]
               + table.IsFileInSlot(i);
    if(log)
        table.WriteLog("0:/log.txt");
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if(size > RAMDISK_MAX_BYTES)
        size = RAMDISK_MAX_BYTES;
    std::vector<BYTE> disk(data, data + size);
    ramdisk_attach(disk.data(), disk.size());

    FATFS fs;
    std::memset(&fs, 0, sizeof(fs));
    if(f_mount(&fs, "0:", 1) == FR_OK)
    {
        Exercise<8>("0:/", ".wav", false);
        Exercise<16>("0:/", nullptr, true);
    }
    f_mount(nullptr, "0:", 0);
    ramdisk_attach(nullptr, 0);
    return 0;
}
