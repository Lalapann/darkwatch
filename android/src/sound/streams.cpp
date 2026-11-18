// CDirectSoundStream, the object carries the XDK's own vtable
#include "sound/sound.h"
#include "xdk/layout.h"

using namespace kernel;
using namespace sound;

constexpr uint32_t kStreamVtable = SYM(DSound_StreamVtable);  // CDirectSoundStream XMediaObject vtable
constexpr uint32_t kStreamVtable2 = SYM(DSound_StreamVtable2);
constexpr uint32_t kPacketPending = 0x8000000A;  // E_PENDING
constexpr uint32_t kFlushed = 0x80004004;        // E_ABORT
static thread_local std::vector<Done> t_flushed;  // run by the STREAM call that flushed them, once g_lock is let go

// DSSTREAMDESC
constexpr uint32_t kStreamDescFlags = 0;
constexpr uint32_t kStreamDescMaxPackets = 4;
constexpr uint32_t kStreamDescFormat = 8;
constexpr uint32_t kStreamDescCallback = 12;
constexpr uint32_t kStreamDescContext = 16;
constexpr uint32_t kStreamDescMixBins = 20;

static uint32_t NewStream(uint32_t desc, uint32_t out, X86Context& ctx) {
    XDK_REQUIRE("dsound", XDK_KEY(CDirectSoundStream_Vtable), XDK_KEY(CDirectSoundStream_Vtable2),
                XDK_DATA(DSound_StreamVtable), XDK_DATA(DSound_StreamVtable2));
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Start();
    uint32_t obj = mem::AllocSystem(0x80);
    std::memset(HostPtr(obj), 0, 0x80);
    W32(obj + XDK_CDirectSoundStream_Vtable, kStreamVtable);
    W32(obj + XDK_CDirectSoundStream_Vtable2, kStreamVtable2);
    Voice& v = g_voices[obj];
    v.obj = obj;
    v.stream = true;
    uint32_t flags = R32(desc + kStreamDescFlags);
    v.max_packets = std::max<uint32_t>(R32(desc + kStreamDescMaxPackets), 1);
    ReadFormat(v, R32(desc + kStreamDescFormat));
    v.callback = R32(desc + kStreamDescCallback);
    v.context = R32(desc + kStreamDescContext);
    SetBins(v, R32(desc + kStreamDescMixBins));
    InitVoice(v, flags, ctx);
    W32(out, obj);
    return 0;
}

HLE_STDCALL(DirectSoundCreateStream, 2) { return NewStream(a[0], a[1], ctx); }
HLE_STDCALL(IDirectSound_CreateSoundStream, 4) { return NewStream(a[1], a[2], ctx); }

#define STREAM(name, nargs)                                     \
    static uint32_t str_##name(Voice& v, const Args& a);        \
    HLE_STDCALL(CDirectSoundStream_##name, nargs) {             \
        uint32_t r;                                             \
        std::vector<Done> flushed;                              \
        {                                                       \
            std::lock_guard<std::recursive_mutex> lock(g_lock); \
            Voice* v = Find(a[0]);                              \
            r = v ? str_##name(*v, a) : kErrorFail;             \
            flushed.swap(t_flushed);                            \
        }                                                       \
        Run(ctx, flushed);                                      \
        return r;                                               \
    }                                                           \
    static uint32_t str_##name([[maybe_unused]] Voice& v, [[maybe_unused]] const Args& a)

// the stream's callbacks still queued and those of its flushed packets, in order, go to the calling thread
static void FlushStream(Voice& v, const char* trace_reason = "flush") {
    FinishTrace(v, trace_reason);
    for (auto& pk : v.packets) Complete(v, pk, kFlushed);
    v.packets.clear();
    v.pos = 0;
    for (auto it = g_done.begin(); it != g_done.end();) {
        if (it->voice != v.obj) {
            ++it;
            continue;
        }
        t_flushed.push_back(*it);
        it = g_done.erase(it);
    }
    Deactivate(v);
}

STREAM(AddRef, 1) { return uint32_t(++v.refs); }
STREAM(SetFormat, 2) {
    FlushStream(v, "format");
    ReadFormat(v, a[1]);
    SetVoiceFrequency(v, 0, a.ctx);  // the XDK sets the pitch back to the new format's own rate
    ApplyVoiceGains(v);
    v.block = -1;
    return 0;
}
STREAM(Release, 1) {
    if (--v.refs > 0) return uint32_t(v.refs);
    FlushStream(v, "release");
    uint32_t obj = v.obj, output = v.output;
    g_voices.erase(obj);
    mem::FreeSystem(obj);
    if (auto* parent = Find(output)) ReleaseBuffer(*parent);
    return 0;
}
STREAM(GetInfo, 2) {
    uint32_t info = a[1];
    W32(info, 0x3);  // fixed sample size, fixed packet alignment
    W32(info + 4, v.tag == kFormatXboxAdpcm ? kAdpcmBlockBytes * v.channels : v.align);
    W32(info + 8, 0);
    W32(info + 12, 0);
    return 0;
}
STREAM(GetStatus, 2) {
    uint32_t status = v.packets.size() < v.max_packets ? 1u : 0u;  // XMEDIASTATUS_ACCEPT_INPUT
    if (v.active) {
        // The original reports starvation as a pause as well. Only an activated
        // stream whose queued packets have drained is starved; a new stream is not.
        const bool starved = v.packets.empty();
        status |= v.paused || v.sync || starved ? 0x20000u : 0x10000u;
        if (starved) status |= 0x40000u;
    }
    // Release-envelope completion (0x80000) needs an actual release schedule.
    W32(a[1], status);
    return 0;
}
STREAM(Process, 3) {
    uint32_t in = a[1];
    if (!in) return 0;
    // XMEDIAPACKET: data, size, completed size, status, context
    Packet pk{R32(in), R32(in + 4), R32(in + 8), R32(in + 12), R32(in + 16)};
    if (pk.completed_ptr) W32(pk.completed_ptr, 0);
    if (pk.status_ptr) W32(pk.status_ptr, kPacketPending);
    v.packets.push_back(pk);
    ActivateVoice(v);
    if (!v.noactivate) {
        if (!v.active) StartAmplitude(v);
        v.active = true;
    }
    v.ending = false;
    return 0;
}
STREAM(Discontinuity, 1) {
    if (!v.packets.empty()) v.ending = true;
    else if (v.active) FlushStream(v);
    return 0;
}
STREAM(Flush, 1) {
    FlushStream(v);
    return 0;
}
STREAM(FlushEx, 4) {
    if (a[3] && !v.active) return 0;
    FlushStream(v);
    return 0;
}
STREAM(Pause, 2) {
    switch (a[1]) {
        case 0:
            if (v.noactivate) {
                v.noactivate = false;
                if (!v.packets.empty()) {
                    if (!v.active) StartAmplitude(v);
                    v.active = true;
                }
            }
            v.paused = v.sync = false;
            break;
        case 1: v.paused = true; v.sync = false; break;
        case 2: v.paused = false; v.sync = true; break;
        case 3:
            if (v.active) v.paused = v.sync = false;
            else v.noactivate = true;
            break;
        default: return 0x80004005u;
    }
    return 0;
}
STREAM(SetVolume, 2) {
    v.volume_mb = std::bit_cast<int32_t>(a[1]);
    ApplyVoiceGains(v);
    return 0;
}
STREAM(SetFrequency, 2) {
    SetVoiceFrequency(v, a[1], a.ctx);
    return 0;
}
STREAM(SetFilter, 2) { return SetVoiceFilter(v, a[1]); }
STREAM(SetHeadroom, 2) {
    v.headroom_mb = std::bit_cast<int32_t>(a[1]);
    ApplyVoiceGains(v);
    return 0;
}
STREAM(SetMixBinVolumes, 2) {
    SetBinVolumes(v, a[1]);
    return 0;
}
STREAM(SetMixBins, 2) {
    SetBins(v, a[1]);
    return 0;
}
STREAM(SetMaxDistance, 3) {
    v.max_dist = F32(a[1]);
    return 0;
}
STREAM(SetMinDistance, 3) {
    v.min_dist = F32(a[1]);
    return 0;
}
STREAM(SetPosition, 5) {
    for (int i = 0; i < 3; i++) v.p[i] = F32(a[1 + i]);
    return 0;
}
STREAM(SetVelocity, 5) { return 0; }
STREAM(SetI3DL2Source, 3) { return 0; }

// These are public stream wrappers, distinct from the CDirectSoundStream vtable methods.
HLE_STDCALL(IDirectSoundStream_Set3DVoiceData, 2) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Voice* v = Find(a[0]);
    return v ? SetVoiceData(*v, a[1]) : 0x80004005u;
}
HLE_STDCALL(IDirectSoundStream_Use3DVoiceData, 2) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Voice* v = Find(a[0]);
    return v ? UseVoiceData(*v, a[1]) : 0x80004005u;
}
HLE_STDCALL(IDirectSoundStream_SetOutputBuffer, 2) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Voice* v = Find(a[0]);
    return v ? SetOutputBuffer(*v, a[1]) : 0x80004005u;
}
HLE_STDCALL(IDirectSoundStream_SetPitch, 2) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Voice* v = Find(a[0]);
    if (!v) return 0x80004005u;
    SetVoicePitch(*v, a[1]);
    return 0;
}
HLE_STDCALL(IDirectSoundStream_GetVoiceProperties, 2) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Voice* v = Find(a[0]);
    return v ? GetVoiceProperties(*v, a[1]) : 0x80004005u;
}
HLE_STDCALL(IDirectSoundStream_SetEG, 2) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Voice* v = Find(a[0]);
    return v ? SetEnvelope(*v, a[1]) : 0x80004005u;
}
#if HAS_IDirectSoundStream_SetLFO
HLE_STDCALL(IDirectSoundStream_SetLFO, 2) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Voice* v = Find(a[0]);
    return v ? SetLfo(*v, a[1]) : 0x80004005u;
}
#endif
