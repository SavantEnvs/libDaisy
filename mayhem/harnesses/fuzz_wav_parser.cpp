// Fuzz harness: daisy::WavParser::parse (src/util/WavParser.h) — the RIFF/WAVE header,
// fmt/WAVE_FORMAT_EXTENSIBLE, data and metadata chunk walker that WavPlayer runs on every
// .wav file read from SD/USB media. The bytes are served through upstream's own
// daisy::FileReader (FILEIO_ENABLE_CSTDIO_READER, src/util/FileReader.h) over an in-memory
// FILE* (fmemopen), i.e. the same IReader path a host build of the parser uses.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#define FILEIO_ENABLE_CSTDIO_READER 1
#include "util/WavParser.h"

static volatile uint32_t sink;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if(size == 0)
        return 0; // fmemopen() rejects a zero-length buffer
    FILE* f = fmemopen(const_cast<uint8_t*>(data), size, "rb");
    if(!f)
        return 0;
    {
        daisy::FileReader r(f);
        daisy::WavParser  p;
        if(p.parse(r))
        {
            const daisy::WavFormatInfo& fi = p.info();
            uint32_t acc = fi.audioFormat + fi.numChannels + fi.sampleRate
                           + fi.bitsPerSample + p.dataOffset() + p.dataSize();
            const daisy::MetadataEntry* m = p.metadata();
            for(int i = 0; i < p.metadataCount(); i++)
                acc += m[i].fourcc + m[i].size + m[i].offset;
            sink = sink + acc;
        }
    }
    fclose(f);
    return 0;
}
