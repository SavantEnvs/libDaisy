// Fuzz harness: daisy::MidiHandler<Transport> — the MIDI byte-stream parser that a
// UART/USB MIDI port feeds with untrusted bytes (src/hid/midi.h, src/hid/midi_parser.cpp,
// src/hid/MidiEvent.h). The stub transport mirrors tests/Midi_gtest.cpp: on the device the
// transport's RX DMA/USB callback hands received bytes to MidiHandler::ParseCallback.
//
// Input layout: byte 0 selects options (bit0: register a realtime callback via
// StartReceiveRt; bit1: deliver bytes through the transport RX callback in chunks instead of
// Parse(byte)); the rest is the MIDI stream. Every queued event is popped and converted with
// the As*() accessor matching its type, as application code does.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <vector>
#include "hid/midi.h"
#include "sys/system.h"

using namespace daisy;

class FuzzTransport
{
  public:
    struct Config
    {
    };
    typedef void (*RxCb)(uint8_t* data, size_t size, void* context);
    void Init(Config) {}
    // Like the UART/USB transports, StartRx stores the handler's parse callback; the
    // harness plays the RX interrupt and hands it received chunks (Deliver).
    void StartRx(RxCb cb, void* ctx)
    {
        cb_  = cb;
        ctx_ = ctx;
    }
    size_t  Readable() { return 0; }
    void    FlushRx() {}
    void    Tx(uint8_t*, size_t) {}
    uint8_t Rx() { return 0; }
    bool    RxActive() { return true; }
    static void Deliver(uint8_t* d, size_t n)
    {
        if(cb_)
            cb_(d, n, ctx_);
    }
    static RxCb  cb_;
    static void* ctx_;
};
FuzzTransport::RxCb FuzzTransport::cb_  = nullptr;
void*               FuzzTransport::ctx_ = nullptr;

static volatile uint32_t sink;

static void Consume(MidiEvent& e)
{
    uint32_t acc = e.type;
    switch(e.type)
    {
        case NoteOff: acc += e.AsNoteOff().note; break;
        case NoteOn: acc += e.AsNoteOn().velocity; break;
        case PolyphonicKeyPressure:
            acc += e.AsPolyphonicKeyPressure().pressure;
            break;
        case ControlChange: acc += e.AsControlChange().value; break;
        case ProgramChange: acc += e.AsProgramChange().program; break;
        case ChannelPressure: acc += e.AsChannelPressure().pressure; break;
        case PitchBend: acc += (uint32_t)e.AsPitchBend().value; break;
        case ChannelMode:
        {
            ChannelModeEvent cm = e.AsChannelMode();
            acc += cm.event_type + cm.value;
            switch(e.cm_type)
            {
                case AllSoundOff: acc += e.AsAllSoundOff().channel; break;
                case ResetAllControllers:
                    acc += e.AsResetAllControllers().value;
                    break;
                case LocalControl: acc += e.AsLocalControl().local_control_off; break;
                case AllNotesOff: acc += e.AsAllNotesOff().channel; break;
                case OmniModeOff: acc += e.AsOmniModeOff().channel; break;
                case OmniModeOn: acc += e.AsOmniModeOn().channel; break;
                case MonoModeOn: acc += e.AsMonoModeOn().num_channels; break;
                case PolyModeOn: acc += e.AsPolyModeOn().channel; break;
                default: break;
            }
            break;
        }
        case SystemCommon:
            switch(e.sc_type)
            {
                case SystemExclusive:
                {
                    SystemExclusiveEvent s = e.AsSystemExclusive();
                    for(int i = 0; i < SYSEX_BUFFER_LEN; i++)
                        acc += s.data[i];
                    acc += s.length;
                    break;
                }
                case MTCQuarterFrame: acc += e.AsMTCQuarterFrame().value; break;
                case SongPositionPointer:
                    acc += e.AsSongPositionPointer().position;
                    break;
                case SongSelect: acc += e.AsSongSelect().song; break;
                default: break;
            }
            break;
        default: break;
    }
    const char* s = MidiEvent::GetTypeAsString(e);
    if(s)
        acc += (uint8_t)s[0];
    sink = sink + acc;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if(size < 1)
        return 0;
    const uint8_t opts = data[0];
    std::vector<uint8_t> buf(data + 1, data + size);

    // Fresh handler per input: no parser/queue state survives between inputs. Firmware declares
    // its handler as a global (`MidiUartHandler midi;` in every upstream example), i.e. in
    // zero-initialized static storage; MidiParser::Reset() leaves running_status_ and
    // incoming_message_.sc_type unset, so a heap/stack instance reads indeterminate enums on the
    // first data byte. Reproduce the static-storage state: zero the storage, then construct.
    alignas(MidiHandler<FuzzTransport>) static unsigned char storage[sizeof(MidiHandler<FuzzTransport>)];
    std::memset(storage, 0, sizeof(storage));
    auto* midi = new(storage) MidiHandler<FuzzTransport>();
    MidiHandler<FuzzTransport>::Config conf;
    FuzzTransport::cb_  = nullptr;
    FuzzTransport::ctx_ = nullptr;
    midi->Init(conf);
    if(opts & 1)
        midi->StartReceiveRt([](MidiEvent& e) { Consume(e); });
    else
        midi->StartReceive();

    size_t i = 0;
    while(i < buf.size())
    {
        if(opts & 2)
        {
            // chunked delivery through MidiHandler::ParseCallback, as the UART/USB RX path does
            size_t n = 1 + (opts >> 3);
            if(n > buf.size() - i)
                n = buf.size() - i;
            FuzzTransport::Deliver(&buf[i], n);
            i += n;
        }
        else
        {
            midi->Parse(buf[i]);
            i++;
        }
        while(midi->HasEvents())
        {
            MidiEvent e = midi->PopEvent();
            Consume(e);
        }
    }
    midi->~MidiHandler<FuzzTransport>();
    return 0;
}
