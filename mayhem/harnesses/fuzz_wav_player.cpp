// Fuzz harness: daisy::WavPlayer<N> (src/util/WavPlayer.h) — the streaming .wav player firmware
// runs on files from SD/USB media: Open() parses the header with WavParser via the FatFs
// FileReader and primes the sample FIFO; Prepare() services disk-read requests (ReadIntoFifo);
// Stream() converts 16-bit samples per channel, interpolates by playback speed and loops.
//
// The input is the .wav file. Each input gets a fresh copy of a blank FAT volume (formatted once
// with FatFs's own f_mkfs) in a RAM disk; the file is written to it with f_write and played back
// through the unmodified FatFs (ff.c). hoststub/daisy.h replaces only the HAL umbrella header.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
#define FILEIO_ENABLE_FATFS_READER 1
#include "ff.h"
#include "util/WavPlayer.h"
#include "ramdisk_diskio.h"

static constexpr size_t kVolBytes  = 2u * 1024u * 1024u;
static constexpr size_t kMaxInput  = 1u * 1024u * 1024u;
static std::vector<BYTE> g_blank; // pristine formatted volume (read-only after init)
static std::vector<BYTE> g_disk;
static volatile float    sink;

extern "C" int LLVMFuzzerInitialize(int*, char***)
{
    g_blank.assign(kVolBytes, 0);
    ramdisk_attach(g_blank.data(), g_blank.size());
    static BYTE work[_MAX_SS * 4];
    if(f_mkfs("0:", FM_FAT | FM_SFD, 0, work, sizeof(work)) != FR_OK)
        __builtin_trap();
    ramdisk_attach(nullptr, 0);
    g_disk.resize(kVolBytes);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if(size > kMaxInput)
        size = kMaxInput; // the blank volume holds at most this much file data
    std::memcpy(g_disk.data(), g_blank.data(), kVolBytes);
    ramdisk_attach(g_disk.data(), g_disk.size());

    FATFS fs;
    std::memset(&fs, 0, sizeof(fs));
    if(f_mount(&fs, "0:", 1) != FR_OK)
        __builtin_trap(); // the volume is our own pristine image
    FIL  f;
    UINT bw = 0;
    if(f_open(&f, "0:/fuzz.wav", FA_CREATE_ALWAYS | FA_WRITE) != FR_OK
       || f_write(&f, data, (UINT)size, &bw) != FR_OK || bw != size
       || f_close(&f) != FR_OK)
        __builtin_trap();

    // Firmware keeps the player in static storage (DMA-able SRAM); fresh object per input.
    using Player = daisy::WavPlayer<4096>;
    alignas(Player) static unsigned char storage[sizeof(Player)];
    std::memset(storage, 0, sizeof(storage));
    Player* p = new(storage) Player();
    if(p->Init("0:/fuzz.wav") == Player::Result::Ok)
    {
        p->SetLooping(true);
        p->SetPlaying(true);
        float out[8];
        for(int i = 0; i < 4096; i++)
        {
            if(i == 1024)
                p->SetPlaybackSpeedSemitones(7.f);
            if(i == 2048)
                p->SetPlaybackSpeedRatio(0.5f);
            if(i == 3000)
                p->Restart();
            p->Prepare();
            auto r = p->Stream(out, 2);
            sink   = sink + out[0] + out[1] + (float)r;
        }
        sink = sink + (float)p->GetChannels();
        p->Close();
    }
    p->~Player();
    f_mount(nullptr, "0:", 0);
    ramdisk_attach(nullptr, 0);
    return 0;
}
