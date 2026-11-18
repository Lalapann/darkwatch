// DirectSound (XDK 5849) on a host software mixer. Buffers and streams are read from guest memory as they play.
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <map>
#include <optional>
#include <vector>

#include "audio/audio.h"
#include "cpu/x86_ops.h"
#include "xbe/xbe.h"
#include "xdk/hle.h"
#include "xdk/layout.h"

using namespace kernel;

namespace kernel {
extern const xbe::Image* g_image;
}
namespace dispatch {
X86Func* Find(uint32_t guest);
uint32_t KernelThunkAddress(uint32_t ordinal);
}

namespace audio {
// Shared by native output and the null-audio harness; no voice/device-object reset in this one-shot runtime.
static std::atomic<uint32_t> g_processed_frames{0};
uint32_t SampleCounter() { return g_processed_frames.load(std::memory_order_relaxed); }
static std::atomic<SoundOutput> g_sound_output{SoundOutput::Stereo};
static std::atomic<uint32_t> g_output_channels{2};
void SetSoundOutput(SoundOutput mode) {
    if (mode != SoundOutput::Surround51 && mode != SoundOutput::Surround71) mode = SoundOutput::Stereo;
    g_sound_output.store(mode, std::memory_order_relaxed);
}
SoundOutput GetSoundOutput() { return g_sound_output.load(std::memory_order_relaxed); }
SoundOutput ActiveSoundOutput() {
    const auto mode = GetSoundOutput();
    const auto channels = OutputChannels();
    if (channels < 6) return SoundOutput::Stereo;
    return mode == SoundOutput::Surround71 && channels < 8 ? SoundOutput::Surround51 : mode;
}
void SetSurroundEnabled(bool enabled) { SetSoundOutput(enabled ? SoundOutput::Surround51 : SoundOutput::Stereo); }
bool SurroundEnabled() { return GetSoundOutput() != SoundOutput::Stereo; }
uint32_t OutputChannels() { return g_output_channels.load(std::memory_order_relaxed); }
bool SurroundAvailable() { const auto channels = OutputChannels(); return channels == 6 || channels == 8; }
void SetOutputChannels(uint32_t channels) { g_output_channels.store(channels == 6 || channels == 8 ? channels : 2, std::memory_order_relaxed); }
}

// configs written before the SDK knew the name
#ifndef SYM_IDirectSound_SynchPlayback
#define SYM_IDirectSound_SynchPlayback FFFFFF00
#define HAS_IDirectSound_SynchPlayback 0
#endif
#ifndef SYM_IDirectSound_DownloadEffectsImage
#define SYM_IDirectSound_DownloadEffectsImage FFFFFF01
#define HAS_IDirectSound_DownloadEffectsImage 0
#endif
#ifndef SYM_IDirectSound_GetEffectData
#define SYM_IDirectSound_GetEffectData FFFFFF02
#define HAS_IDirectSound_GetEffectData 0
#endif
#ifndef SYM_IDirectSound_CommitEffectData
#define SYM_IDirectSound_CommitEffectData FFFFFF03
#define HAS_IDirectSound_CommitEffectData 0
#endif
#ifndef SYM_IDirectSound_GetOutputLevels
#define SYM_IDirectSound_GetOutputLevels FFFFFF04
#define HAS_IDirectSound_GetOutputLevels 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetPlayRegion
#define SYM_IDirectSoundBuffer_SetPlayRegion FFFFFF05
#define HAS_IDirectSoundBuffer_SetPlayRegion 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetAllParameters
#define SYM_IDirectSoundBuffer_SetAllParameters FFFFFF06
#define HAS_IDirectSoundBuffer_SetAllParameters 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetFormat
#define SYM_IDirectSoundBuffer_SetFormat FFFFFF07
#define HAS_IDirectSoundBuffer_SetFormat 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetOutputBuffer
#define SYM_IDirectSoundBuffer_SetOutputBuffer FFFFFF08
#define HAS_IDirectSoundBuffer_SetOutputBuffer 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetRolloffCurve
#define SYM_IDirectSoundBuffer_SetRolloffCurve FFFFFF09
#define HAS_IDirectSoundBuffer_SetRolloffCurve 0
#endif
#ifndef SYM_IDirectSoundBuffer_StopEx
#define SYM_IDirectSoundBuffer_StopEx FFFFFF0A
#define HAS_IDirectSoundBuffer_StopEx 0
#endif
#ifndef SYM_DirectSoundUseLightHRTF
#define SYM_DirectSoundUseLightHRTF FFFFFF0B
#define HAS_DirectSoundUseLightHRTF 0
#endif
#ifndef SYM_IDirectSoundStream_SetEG
#define SYM_IDirectSoundStream_SetEG FFFFFF0C
#define HAS_IDirectSoundStream_SetEG 0
#endif
#ifndef SYM_IDirectSoundBuffer_Set3DVoiceData
#define SYM_IDirectSoundBuffer_Set3DVoiceData FFFFFF0D
#define HAS_IDirectSoundBuffer_Set3DVoiceData 0
#endif
#ifndef SYM_IDirectSoundBuffer_Use3DVoiceData
#define SYM_IDirectSoundBuffer_Use3DVoiceData FFFFFF0E
#define HAS_IDirectSoundBuffer_Use3DVoiceData 0
#endif
#ifndef SYM_IDirectSoundStream_Set3DVoiceData
#define SYM_IDirectSoundStream_Set3DVoiceData FFFFFF0F
#define HAS_IDirectSoundStream_Set3DVoiceData 0
#endif
#ifndef SYM_IDirectSoundStream_Use3DVoiceData
#define SYM_IDirectSoundStream_Use3DVoiceData FFFFFF10
#define HAS_IDirectSoundStream_Use3DVoiceData 0
#endif
#ifndef SYM_IDirectSound_CreateSoundStream
#define SYM_IDirectSound_CreateSoundStream FFFFFF11
#define HAS_IDirectSound_CreateSoundStream 0
#endif
#ifndef SYM_IDirectSoundStream_SetOutputBuffer
#define SYM_IDirectSoundStream_SetOutputBuffer FFFFFF12
#define HAS_IDirectSoundStream_SetOutputBuffer 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetPitch
#define SYM_IDirectSoundBuffer_SetPitch FFFFFF13
#define HAS_IDirectSoundBuffer_SetPitch 0
#endif
#ifndef SYM_IDirectSoundStream_SetPitch
#define SYM_IDirectSoundStream_SetPitch FFFFFF14
#define HAS_IDirectSoundStream_SetPitch 0
#endif
#ifndef SYM_IDirectSoundBuffer_GetVoiceProperties
#define SYM_IDirectSoundBuffer_GetVoiceProperties FFFFFF15
#define HAS_IDirectSoundBuffer_GetVoiceProperties 0
#endif
#ifndef SYM_IDirectSoundStream_GetVoiceProperties
#define SYM_IDirectSoundStream_GetVoiceProperties FFFFFF16
#define HAS_IDirectSoundStream_GetVoiceProperties 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetEG
#define SYM_IDirectSoundBuffer_SetEG FFFFFF17
#define HAS_IDirectSoundBuffer_SetEG 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetLFO
#define SYM_IDirectSoundBuffer_SetLFO FFFFFF18
#define HAS_IDirectSoundBuffer_SetLFO 0
#endif
#ifndef SYM_IDirectSoundStream_SetLFO
#define SYM_IDirectSoundStream_SetLFO FFFFFF19
#define HAS_IDirectSoundStream_SetLFO 0
#endif

namespace {

constexpr uint32_t kStreamVtable = SYM(DSound_StreamVtable);  // CDirectSoundStream XMediaObject vtable
constexpr uint32_t kStreamVtable2 = SYM(DSound_StreamVtable2);
constexpr uint32_t kPacketPending = 0x8000000A, kFlushed = 0x80004004;  // E_PENDING, E_ABORT

struct Packet {
    uint32_t data, size, completed_ptr, status_ptr, context;
    uint32_t used = 0;
};

struct Voice {
    uint32_t obj = 0;
    bool stream = false;
    int refs = 1;
    // format
    uint16_t tag = 1, channels = 1, bits = 16, align = 2;
    uint32_t rate = 48000;
    // buffer
    // play region in bytes from data, loop region in bytes from the play region
    uint32_t data = 0, bytes = 0, loop_start = 0, loop_len = 0, play_start = 0, play_len = 0;
    uint32_t owned = 0;  // memory the library made for the buffer
    bool playing = false, looping = false, paused = false;
    bool sync = false;  // held until IDirectSound_SynchPlayback
    bool noactivate = false;  // stream Pause(3): queue packets without starting until Pause(0)
    bool active = false, ending = false;  // stream: took a packet since it went quiet, quiet again once they run out
    // shortcut: Allocation persists until Release; add the original release-flag/task paths before lifecycle fidelity claims.
    bool voice_allocated = false;  // Stop/Flush do not synchronously release the hardware voice
    double pos = 0;  // frames
    uint32_t freq = 0;
    // stream
    uint32_t max_packets = 1, callback = 0, context = 0;
    std::deque<Packet> packets;
    // levels
    uint32_t creation_flags = 0;
    int32_t volume_mb = 0, headroom_mb = 0;
    // XDK private 0x38-byte precomputed 3D data. Use changes requested state only;
    // the consumers below cache the values actually applied to the voice.
    std::optional<std::array<uint32_t, 14>> voice_data;
    bool use_voice_data = false, voice_data_volume_set = false, applied_voice_data = false;
    std::array<uint32_t, 32> applied_attenuation = {};
    std::array<float, 32> applied_gain = [] {
        std::array<float, 32> gain;
        gain.fill(1.0f);
        return gain;
    }();
    int32_t base_pitch = 0, applied_pitch = 0;
    double applied_step = 1.0;
    // Requested LFO fields: delay enabled, delay, delta, scales at descriptor C/10/14.
    std::array<std::array<uint32_t, 6>, 2> requested_lfo = {};
    std::array<std::array<uint32_t, 10>, 2> envelope = {};
    uint8_t amplitude_phase = 0, amplitude_frame = 0;
    uint16_t amplitude_count = 0;
    float amplitude_level = 1;
    // shortcut: Native angles approximate speaker balance; Xbox HRTF filtering/delay and filter DSP remain unsupported.
    std::array<uint32_t, 2> hrtf_data = {};
    std::array<float, 2> direction_balance = {1, 1};
    std::array<float, 2> rear_spread = {1, 0};  // Back, side; neutral until native direction arrives.
    std::array<uint32_t, 6> filter_data = {};
    uint32_t unsupported_voice_data = 0;
    uint32_t output = 0;  // Retained mono mix-in buffer; not an independently playing PCM voice.
    float output_gain = 1;
    bool default_bins = true;
    uint8_t nbins = 0, bin[8] = {};
    int32_t bin_mb[32] = {};  // by mix bin
    std::vector<float> curve;  // rolloff
    bool is3d = false;
    uint32_t mode = 0;  // DS3DMODE: 1 head relative, 2 disabled
    float p[3] = {}, min_dist = 1, max_dist = 1e9f;
    // ADPCM block cache
    int64_t block = -1;
    int16_t decoded[65 * 8];
    struct Trace {
        uint64_t observation = 0;
        uint32_t frames = 0, sampled = 0, paused = 0, sync = 0, inactive = 0, empty = 0, nonfinite = 0;
        float source_peak = 0, contribution_peak = 0;
        float amplitude_min = 1, amplitude_max = 0;
        uint32_t amplitude_samples = 0, amplitude_zero = 0;
        bool first = true;
    };
    std::optional<Trace> trace;
};

struct Done {
    uint32_t voice, callback, context, packet_context, status;
};

std::recursive_mutex g_lock;
std::map<uint32_t, Voice> g_voices;
float g_listener[3] = {}, g_front[3] = {0, 0, 1}, g_top[3] = {0, 1, 0};
// Completed packets' callbacks, run as the XDK runs them: in DirectSoundDoWork on the title's thread, so they never
// overlap the title's own stream code. A stream flushed or released runs its own at once, before it is gone.
std::deque<Done> g_done;
std::condition_variable_any g_done_cv;
thread_local std::vector<Done> t_flushed;  // run by the STREAM call that flushed them, once g_lock is let go
std::atomic<int64_t> g_pumped{0};          // the last DirectSoundDoWork, steady ms
bool g_started = false;
uint32_t g_ds = 0;

// Signed clamps follow wrapping 32-bit guest additions, not signed C++ overflow.
int32_t VoiceDataAttenuation(const Voice& v, uint32_t bin) {
    if (!v.voice_data || !v.use_voice_data) return 0;
    const auto& d = *v.voice_data;
    auto clamp = [](uint32_t value) { return std::clamp(std::bit_cast<int32_t>(value), -10000, 0); };
    uint32_t distance_cone = uint32_t(clamp(d[1] + d[2]));
    switch (bin) {
        case 2: return clamp(d[7] + d[6] + d[3] + distance_cone);
        case 6:
        case 7: return clamp(d[7] + d[5] + d[3] + distance_cone);
        case 8:
        case 9: return clamp(d[7] + d[4] + distance_cone);
        case 10: return clamp(d[8] + distance_cone);
        default: return std::bit_cast<int32_t>(distance_cone);
    }
}

uint32_t MillibelAttenuation(uint32_t total) {
    uint32_t attenuation = 0u - total;
    return std::min((attenuation << 6) / 100u, 4095u);
}

uint32_t VoiceAttenuation(const Voice& v, uint32_t bin) {
    return MillibelAttenuation(uint32_t(v.bin_mb[bin]) + uint32_t(v.volume_mb) - uint32_t(v.headroom_mb)
                              + uint32_t(VoiceDataAttenuation(v, bin)));
}

float AttenuationGain(uint32_t attenuation) {
    return attenuation == 4095 ? 0.0f : std::pow(10.0f, -float(attenuation) / 1280.0f);
}

void ApplyVoiceGains(Voice& v) {
    for (uint32_t bin = 0; bin < 32; bin++) {
        uint32_t attenuation = VoiceAttenuation(v, bin);
        v.applied_attenuation[bin] = attenuation;
        v.applied_gain[bin] = AttenuationGain(attenuation);
    }
    if (v.output) {
        // The original virtual mix-in send averages source channels, independently of the wet send.
        const int32_t normalize = int32_t(float(2000.0 * std::log10(float(1.0f / v.channels))));
        v.output_gain = AttenuationGain(MillibelAttenuation(uint32_t(normalize) + uint32_t(v.volume_mb)
            - uint32_t(v.headroom_mb) + uint32_t(VoiceDataAttenuation(v, 0))));
    }
    // Explicit precomputed volume data replaces the coordinate approximation, including
    // after Use(false) is applied. Callers without that data retain the existing spatial path.
    v.applied_voice_data = v.voice_data_volume_set;
}

void ApplyVoicePitch(Voice& v) {
    uint32_t pitch = uint32_t(v.base_pitch);
    if (v.voice_data && v.use_voice_data) pitch += (*v.voice_data)[9];
    v.applied_pitch = v.creation_flags & 0x00182000 ? 0 : std::clamp(std::bit_cast<int32_t>(pitch), -32767, 8191);
    v.applied_step = std::exp2(double(v.applied_pitch) / 4096.0);
}

void SetVoicePitch(Voice& v, uint32_t pitch) {
    v.base_pitch = std::bit_cast<int32_t>(pitch);
    ApplyVoicePitch(v);
}

bool SoundSpan(uint32_t address, uint32_t size) {
    uint64_t end = uint64_t(address) + size;
    if (!address || end > (uint64_t(1) << 32)) return false;
    for (uint64_t page = address & ~(mem::kPage - 1u); page < end; page += mem::kPage)
        if (!mem::IsCommitted(uint32_t(page))) return false;
    return true;
}

uint32_t SetLfo(Voice& v, uint32_t descriptor) {
    if (!SoundSpan(descriptor, 4)) return 0x80070057u;
    uint32_t selector = R32(descriptor);
    if (selector > 1) return 0;
    if (!SoundSpan(descriptor, selector ? 0x0D : 0x15)) return 0x80070057u;
    const auto* bytes = static_cast<const uint8_t*>(HostPtr(descriptor));
    uint32_t delay = R32(descriptor + 4);
    auto& data = v.requested_lfo[selector];
    data[0] = delay != 0;
    data[1] = delay & 0x7FFF;
    data[2] = R32(descriptor + 8) & 0x3FF;
    data[3] = bytes[0x0C];
    if (!selector) {
        data[4] = bytes[0x10];
        data[5] = bytes[0x14];
    }
    // shortcut: Retain requested parameters; oscillator synthesis needs verified waveform/timing evidence.
    if (data[3] || (!selector && (data[4] || data[5]))) {
        static std::atomic<unsigned> warnings{0};
        if (warnings.fetch_add(1, std::memory_order_relaxed) < 32)
            LOGR("dsound warning: voice %08X LFO selector=%u delay=%u delta=%u scales=%02X/%02X/%02X requested; synthesis unsupported, returning E_NOTIMPL",
                 v.obj, selector, data[1], data[2], data[3], data[4], data[5]);
        return 0x80004001u;
    }
    return 0;
}

uint32_t SetEnvelope(Voice& v, uint32_t descriptor) {
    // Match the original read extent: amplitude ends with byte +1C, filter with byte +24.
    if (!SoundSpan(descriptor, 4)) return 0x80070057u;
    uint32_t selector = R32(descriptor);
    if (selector > 1) return 0;
    if (!SoundSpan(descriptor, selector ? 0x1D : 0x25)) return 0x80070057u;
    const auto* bytes = static_cast<const uint8_t*>(HostPtr(descriptor));
    auto& data = v.envelope[selector];
    data[0] = selector;
    data[1] = R32(descriptor + 4) & 15;
    for (uint32_t i = 2; i < 7; i++) data[i] = R32(descriptor + i * 4) & 4095;
    data[7] = bytes[0x1C];
    if (!selector) {
        data[8] = bytes[0x20];
        data[9] = bytes[0x24];
    }
    // Coefficients apply now, but the start phase is consumed by VOICE_ON, not by this setter.
    // shortcut: Filter/pitch envelopes and release/force-release scheduling need hardware comparison before support.
    if ((!selector && (data[8] || data[9])) || (selector && data[1] > 3)) {
        static std::atomic<unsigned> warnings{0};
        if (warnings.fetch_add(1, std::memory_order_relaxed) < 8)
            LOGR("dsound warning: voice %08X envelope %u phase %u retained; modulation/release unsupported",
                 v.obj, selector, data[1]);
    }
    return 0;
}

void StartAmplitude(Voice& v) {
    const auto& data = v.envelope[1];
    v.amplitude_phase = uint8_t(data[1]);
    v.amplitude_count = uint16_t((data[1] == 1 ? data[2] : data[1] == 3 ? data[4] : 0) * 16);
    v.amplitude_frame = 0;
    v.amplitude_level = 1;
}

float Amplitude(Voice& v) {
    if (!v.amplitude_frame) {
        const auto& data = v.envelope[1];
        uint32_t attack = data[3] * 16, hold = data[4] * 16, decay = data[5] * 16;
        switch (v.amplitude_phase) {
            case 0: v.amplitude_level = 1; v.amplitude_count = 0; break;
            case 1:
                v.amplitude_level = 0;
                if (v.amplitude_count) --v.amplitude_count;
                else v.amplitude_phase = 2;
                break;
            case 2:
                v.amplitude_level = attack ? std::min(float(v.amplitude_count) / attack, 1.0f) : v.amplitude_count ? 0 : 1;
                if (v.amplitude_count == attack) { v.amplitude_phase = 3; v.amplitude_count = uint16_t(hold); }
                else ++v.amplitude_count;
                break;
            case 3:
                v.amplitude_level = 1;
                if (v.amplitude_count) --v.amplitude_count;
                else { v.amplitude_phase = 4; v.amplitude_count = uint16_t(decay); }
                break;
            case 4: {
                // shortcut: Measured XboxDevWiki decay approximation; compare captured Xbox audio before fidelity claims.
                double level = decay ? std::pow(0.99988799, (double(decay) - v.amplitude_count) * 4096 / data[5]) : 0;
                v.amplitude_level = float(std::clamp(level, 0.0, 1.0));
                if (level * 255 <= data[7] + 0.2 || level > 1) v.amplitude_phase = 5;
                else --v.amplitude_count;
                break;
            }
            case 5: v.amplitude_level = float(data[7]) / 255; v.amplitude_count = 0; break;
            default: v.amplitude_level = 1; break;  // Unsupported start phases are diagnosed by SetEnvelope.
        }
    }
    // Envelope time follows the 48 kHz output clock, independently of source pitch or callback chunk size.
    v.amplitude_frame = uint8_t((v.amplitude_frame + 1) & 31);
    return v.amplitude_level;
}

uint32_t GetVoiceProperties(const Voice& v, uint32_t output) {
    // The original rejects an unallocated hardware voice before touching the output.
    if (!v.voice_allocated) return 0x88780032u;
    // Defensive host validation: the original assumes its caller supplies 0x5C writable bytes.
    if (!SoundSpan(output, 0x5C)) return 0x80070057u;

    // The original query reads only the first hardware voice's slots. Keep
    // explicit sends available to XACT's volume and preserve-routing consumers.
    // shortcut: The separate parent send has no emulated hardware bin ID; add
    // hardware-slot allocation before exposing virtual slots to other consumers.
    static constexpr uint8_t front[2] = {0, 1};
    const uint8_t* bins = v.nbins ? v.bin : front;
    uint32_t count = v.nbins ? v.nbins : v.default_bins ? 2 : 0;
    uint32_t voices = (std::max<uint32_t>(v.channels, 1) - 1) / 2 + 1;
    uint32_t per = count / voices;
    std::array<uint32_t, 8> attenuation;
    attenuation.fill(4095);
    for (uint32_t i = 0; i < count && i < per; i++) attenuation[i] = v.applied_attenuation[bins[i]];
    // The original unpacker reuses slot 6's middle nibble for slot 7.
    attenuation[7] = (attenuation[7] & 0xF0F) | (attenuation[6] & 0x0F0);

    W32(output, count);
    for (uint32_t i = 0; i < 8; i++) {
        W32(output + 4 + i * 8, i < count ? bins[i] : 0xFFFFFFFFu);
        W32(output + 8 + i * 8, i < count ? 0u - ((attenuation[i] * 100) >> 6) : uint32_t(-10000));
    }
    W32(output + 0x44, uint32_t(v.applied_pitch));
    static constexpr uint8_t fields[5] = {1, 2, 9, 7, 8};
    for (uint32_t i = 0; i < 5; i++)
        W32(output + 0x48 + i * 4, v.voice_data && v.use_voice_data ? (*v.voice_data)[fields[i]] : 0);
    return 0;
}

void SetVoiceFrequency(Voice& v, uint32_t frequency, X86Context& ctx) {
    v.freq = frequency;
    uint32_t rate = frequency ? frequency : v.rate;
    // The original spills this product to float32 before its x87 log2/FISTP helper.
    // shortcut: Host log2 uses translator double precision; add an x87 oracle before claiming all rounding boundaries.
    float ratio = float(double(rate) * double(std::bit_cast<float>(uint32_t(0x37AEC33E))));
    v.base_pitch = rate == 48000 ? 0 : x87_to_i32(ctx, 4096.0 * std::log2(double(ratio)));
    ApplyVoicePitch(v);
}

void WarnVoiceProcessing(const Voice& v, uint32_t mask) {
    if (mask & 0x40) {
        static std::atomic<unsigned> count{0};
        if (count.fetch_add(1, std::memory_order_relaxed) < 8)
            LOGR("dsound warning: voice %08X requested HRTF processing; inputs retained, host HRTF unsupported", v.obj);
    }
    if (mask & 0x80) {
        static std::atomic<unsigned> count{0};
        if (count.fetch_add(1, std::memory_order_relaxed) < 8)
            LOGR("dsound warning: voice %08X requested filter processing; coefficients retained, host filter unsupported", v.obj);
    }
}

std::array<float, 2> RearSpread(float azimuth, float elevation) {
    if (!std::isfinite(azimuth) || !std::isfinite(elevation) || std::abs(elevation) > 90) return {1, 0};
    constexpr float radians = 0.017453292519943295f;
    const float angle = std::abs(std::remainder(azimuth, 360.0f));
    const float t = std::clamp((angle - 90) / 90, 0.0f, 1.0f);
    const float side = std::clamp(std::cos(t * 90 * radians), 0.0f, 1.0f)
                     * std::max(0.0f, std::cos(elevation * radians));
    // Redistribute existing rear energy; do not duplicate it or synthesize center/LFE.
    return {std::sqrt(std::max(0.0f, 1 - side * side)), side};
}

uint32_t SetVoiceData(Voice& v, uint32_t data) {
    uint32_t mask = R32(data);
    if (!(mask & 0xFF)) return 0;
    if (v.voice_data) {
        auto& d = *v.voice_data;
        d[0] = mask;
        static constexpr uint8_t groups[13] = {1, 2, 4, 4, 8, 8, 16, 16, 32, 64, 64, 128, 128};
        for (uint32_t word = 1; word < 14; word++)
            if (mask & groups[word - 1]) d[word] = R32(data + word * 4);
        if (mask & 0x1F) {
            v.voice_data_volume_set = true;
            ApplyVoiceGains(v);
        }
        if (mask & 0x20) ApplyVoicePitch(v);
        d[0] = 0;
        v.unsupported_voice_data |= mask & 0x80;
    }
    // HRTF's explicit-data path also exists when no optional block was allocated.
    if (mask & 0x40) {
        v.hrtf_data = {R32(data + 0x28), R32(data + 0x2C)};
        v.direction_balance = {1, 1};
        const float azimuth = std::bit_cast<float>(v.hrtf_data[0]);
        const float elevation = std::bit_cast<float>(v.hrtf_data[1]);
        v.rear_spread = RearSpread(azimuth, elevation);
        if (std::isfinite(azimuth) && std::isfinite(elevation) && std::abs(elevation) <= 90) {
            constexpr float radians = 0.017453292519943295f;
            const float side = std::sin(std::remainder(azimuth, 360.0f) * radians)
                             * std::max(0.0f, std::cos(elevation * radians));
            // Match coordinate panning: attenuate the opposite side, never boost a send.
            v.direction_balance = {std::clamp(1 - side, 0.0f, 1.0f), std::clamp(1 + side, 0.0f, 1.0f)};
        }
        v.unsupported_voice_data |= 0x40;
    }
    uint32_t unsupported = mask & 0x40;
    if (v.voice_data && v.use_voice_data) unsupported |= mask & 0x80;
    WarnVoiceProcessing(v, unsupported);
    return 0;
}

uint32_t UseVoiceData(Voice& v, uint32_t use) {
    v.use_voice_data = use != 0;
    return 0;
}

uint32_t SetVoiceFilter(Voice& v, uint32_t descriptor) {
    if (descriptor)
        for (uint32_t word = 0; word < v.filter_data.size(); word++) v.filter_data[word] = R32(descriptor + word * 4);
    // Mode zero disables the descriptor; a precomputed-data request is retained separately.
    if (v.filter_data[0]) WarnVoiceProcessing(v, 0x80);
    return 0;
}

void ActivateVoice(Voice& v) {
    if (v.voice_allocated) return;
    v.voice_allocated = true;
    ApplyVoiceGains(v);
    ApplyVoicePitch(v);
    uint32_t unsupported = v.unsupported_voice_data & 0x40;
    if (v.creation_flags & 0x00200010) unsupported |= 0x40;
    if (v.filter_data[0] || (v.voice_data && v.use_voice_data && (v.unsupported_voice_data & 0x80))) unsupported |= 0x80;
    WarnVoiceProcessing(v, unsupported);
}

uint32_t FramesOf(const Voice& v, uint32_t bytes) {
    if (v.tag == 0x69) return bytes / (36u * v.channels) * 64;  // WAVE_FORMAT_XBOX_ADPCM
    return bytes / std::max<uint32_t>(v.align, 1);
}
uint32_t BytesOf(const Voice& v, uint32_t frames) {
    if (v.tag == 0x69) return frames / 64 * 36 * v.channels;
    return frames * v.align;
}

const int kIndex[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};
const int kStep[89] = {7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
                       31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
                       130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
                       544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
                       2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
                       9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

// one 36 byte per channel IMA block, the voice plays 64 of its 65 frames
void DecodeBlock(const uint8_t* b, int ch, int16_t* out) {
    for (int c = 0; c < ch; c++) {
        int pred = int16_t(b[c * 4] | b[c * 4 + 1] << 8), idx = std::min<int>(b[c * 4 + 2], 88);
        out[c] = int16_t(pred);
        const uint8_t* d = b + ch * 4;
        for (int k = 0; k < 8; k++)
            for (int j = 0; j < 8; j++) {
                int n = (d[(k * ch + c) * 4 + j / 2] >> ((j & 1) * 4)) & 15;
                int step = kStep[idx], diff = step >> 3;
                if (n & 1) diff += step >> 2;
                if (n & 2) diff += step >> 1;
                if (n & 4) diff += step;
                pred = std::clamp(n & 8 ? pred - diff : pred + diff, -32768, 32767);
                idx = std::clamp(idx + kIndex[n], 0, 88);
                out[(1 + k * 8 + j) * ch + c] = int16_t(pred);
            }
    }
}

// sample of channel c at frame f of memory starting at data
float Sample(Voice& v, uint32_t data, uint32_t f, int c) {
    c = std::min<int>(c, v.channels - 1);
    const uint8_t* p = static_cast<const uint8_t*>(HostPtr(data));
    if (v.tag == 0x69) {
        int64_t at = int64_t(data) + int64_t(f / 64) * 36 * v.channels;
        if (at != v.block) {
            DecodeBlock(static_cast<const uint8_t*>(HostPtr(uint32_t(at))), std::min<int>(v.channels, 8), v.decoded);
            v.block = at;
        }
        return v.decoded[(f % 64) * v.channels + c] / 32768.0f;
    }
    if (v.bits == 8) return (p[f * v.align + c] - 128) / 128.0f;
    int16_t s;
    std::memcpy(&s, p + f * v.align + c * 2, 2);
    return s / 32768.0f;
}

void Complete(Voice& v, Packet& pk, uint32_t status) {
    if (pk.completed_ptr) W32(pk.completed_ptr, status == 0 ? pk.size : pk.used);
    if (pk.status_ptr) W32(pk.status_ptr, status);
    if (v.callback) {
        g_done.push_back({v.obj, v.callback, v.context, pk.context, status});
        g_done_cv.notify_one();
    } else if (pk.context) {
        if (ObjectRef e = FromHandle(pk.context)) SetEvent(*e);
    }
}

// the console's stereo downmix: centre, back pair and back crosstalk at -3 dB, the sub dropped
float StereoFold(uint32_t bin) {
    bool folded = bin == 2 || bin == 4 || bin == 5 || bin == 8 || bin == 9;
    return folded ? 0.707f : 1.0f;
}

float SpeakerGain(const Voice& v, uint32_t bin) {
    float gain = v.applied_gain[bin];
    // Only spatial XTLK sends use native direction. Direct speakers, centre and LFE retain their authored gains.
    if (bin >= 6 && bin <= 9 && (v.creation_flags & 0x00200010) && v.mode != 2
        && v.use_voice_data && v.applied_voice_data)
        gain *= v.direction_balance[bin & 1];
    return gain;
}

// gain of voice channel c on host left and right. A hardware voice holds two channels and owns a run of slots,
// which alternate left and right.
void Levels(Voice& v, float g[2][2]) {
    static const uint8_t kFront[2] = {0, 1};
    const uint8_t* bin = v.nbins ? v.bin : kFront;
    uint32_t n = v.nbins ? v.nbins : v.default_bins ? 2 : 0;
    uint32_t voices = (std::max<uint32_t>(v.channels, 1) - 1) / 2 + 1;
    uint32_t per = std::max<uint32_t>(n / voices, 2), step = v.channels == 1 ? 1 : 2;
    bool speakers = false;
    for (uint32_t s = 0; s < n; s++) speakers |= bin[s] < 10 && bin[s] != 3;
    for (uint32_t c = 0; c < 2; c++) {
        g[c][0] = g[c][1] = 0;
        for (uint32_t s = c; c < v.channels && s < per && s < n; s += step) {
            uint32_t b = bin[s];
            if ((speakers || v.output) && (b == 3 || b > 9)) continue;  // sub and effect sends
            float x = SpeakerGain(v, b) * StereoFold(b);
            // even bins are left, odd right, 2 is the centre
            bool left = !speakers || b == 2 || !(b & 1);
            bool right = !speakers || b == 2 || (b & 1);
            // slots that reach one speaker add, as on the DSP; effect sends alone play the loudest
            if (speakers) {
                if (left) g[c][0] += x;
                if (right) g[c][1] += x;
            } else {
                g[c][0] = std::max(g[c][0], x);
                g[c][1] = std::max(g[c][1], x);
            }
        }
    }
    if (!v.is3d || v.mode == 2 || v.applied_voice_data) return;
    bool rel = v.mode == 1;  // the position is already in listener space
    float d[3] = {v.p[0], v.p[1], v.p[2]};
    for (int i = 0; i < 3 && !rel; i++) d[i] -= g_listener[i];
    float dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    float att = 1;
    if (dist > v.min_dist && v.curve.empty()) {
        att = v.min_dist / std::min(dist, v.max_dist);
    } else if (dist > v.min_dist && v.max_dist > v.min_dist) {
        // points spread evenly from min to max distance, 1.0 at min
        float at = (std::min(dist, v.max_dist) - v.min_dist) / (v.max_dist - v.min_dist) * v.curve.size();
        size_t i = std::min(size_t(at), v.curve.size() - 1);
        float from = i ? v.curve[i - 1] : 1.0f;
        att = from + (v.curve[i] - from) * (at - i);
    }
    float right[3] = {g_top[1] * g_front[2] - g_top[2] * g_front[1], g_top[2] * g_front[0] - g_top[0] * g_front[2],
                      g_top[0] * g_front[1] - g_top[1] * g_front[0]};
    float side = rel ? d[0] : d[0] * right[0] + d[1] * right[1] + d[2] * right[2];
    float pan = dist > 1e-3f ? side / dist : 0.0f;
    for (int c = 0; c < 2; c++) {
        g[c][0] *= att * std::min(1.0f, 1.0f - pan);
        g[c][1] *= att * std::min(1.0f, 1.0f + pan);
    }
}

void SurroundLevels(Voice& v, bool surround71, float g[8][8]) {
    std::fill_n(&g[0][0], 8 * 8, 0.0f);
    if (v.is3d && v.mode != 2 && !v.applied_voice_data) {
        float stereo[2][2];
        Levels(v, stereo);
        float d[3] = {v.p[0], v.p[1], v.p[2]};
        for (int i = 0; i < 3 && v.mode != 1; ++i) d[i] -= g_listener[i];
        const float distance = std::sqrt(d[0]*d[0] + d[1]*d[1] + d[2]*d[2]);
        const float forward = v.mode == 1 ? d[2] : d[0]*g_front[0] + d[1]*g_front[1] + d[2]*g_front[2];
        const float angle = std::isfinite(distance) && std::isfinite(forward) && distance > 1e-3f
                          ? std::clamp(forward / distance, -1.0f, 1.0f) : 1.0f;
        const float front = std::sqrt((1 + angle) * .5f), rear = std::sqrt((1 - angle) * .5f);
        std::array<float, 2> spread{1, 0};
        if (surround71 && std::isfinite(distance) && distance > 1e-3f) {
            const float right[3] = {g_top[1]*g_front[2] - g_top[2]*g_front[1],
                                   g_top[2]*g_front[0] - g_top[0]*g_front[2],
                                   g_top[0]*g_front[1] - g_top[1]*g_front[0]};
            const float side = v.mode == 1 ? d[0] : d[0]*right[0] + d[1]*right[1] + d[2]*right[2];
            const float up = v.mode == 1 ? d[1] : d[0]*g_top[0] + d[1]*g_top[1] + d[2]*g_top[2];
            constexpr float degrees = 57.29577951308232f;
            spread = RearSpread(std::atan2(side, forward) * degrees,
                                std::atan2(up, std::hypot(side, forward)) * degrees);
        }
        for (unsigned c = 0; c < std::min<unsigned>(v.channels, 2); ++c) {
            g[c][0] = stereo[c][0] * front; g[c][1] = stereo[c][1] * front;
            g[c][4] = stereo[c][0] * rear; g[c][5] = stereo[c][1] * rear;
            if (surround71) {
                g[c][6] = g[c][4] * spread[1]; g[c][7] = g[c][5] * spread[1];
                g[c][4] *= spread[0]; g[c][5] *= spread[0];
            }
        }
        return;
    }
    // The title's precomputed 3D gains target XTLK front/rear bins 6..9.
    static constexpr uint8_t speaker[] = {0, 1, 2, 3, 4, 5, 0, 1, 4, 5};
    static constexpr uint8_t defaults[] = {0, 1, 2, 3, 4, 5, 4, 5};
    const uint8_t* bins = v.nbins ? v.bin : defaults;
    const unsigned channels = std::min<unsigned>(v.channels, 8);
    const unsigned n = v.nbins ? v.nbins : v.default_bins ? std::max(channels, 2u) : 0;
    const unsigned voices = (std::max(channels, 1u) + 1) / 2;
    const unsigned per = std::max(n / voices, 2u), step = channels == 1 ? 1 : 2;
    bool speakers = false;
    for (unsigned s = 0; s < n; ++s) speakers |= bins[s] < std::size(speaker) && bins[s] != 3;
    for (unsigned c = 0; c < channels; ++c) {
        const unsigned first = (c / 2) * per;
        for (unsigned s = first + (c & 1); s < std::min(first + per, n); s += step) {
            const unsigned bin = bins[s];
            if (bin < std::size(speaker)) {
                const float gain = SpeakerGain(v, bin);
                if (surround71 && bin >= 8 && (v.creation_flags & 0x00200010) && v.mode != 2
                    && v.use_voice_data && v.applied_voice_data) {
                    const unsigned back = speaker[bin], side = back + 2;
                    g[c][back] = std::max(g[c][back], gain * v.rear_spread[0]);
                    g[c][side] = std::max(g[c][side], gain * v.rear_spread[1]);
                } else g[c][speaker[bin]] = std::max(g[c][speaker[bin]], gain);
            }
            else if (!speakers && !v.output) {
                // Retain the existing dry fallback for voices routed only to unsupported DSP sends.
                g[c][0] = g[c][1] = std::max(g[c][0], v.applied_gain[bin]);
            }
        }
    }
}

void OutputLevels(Voice& v, audio::SoundOutput mode, float g[8][8]) {
    const bool surround = mode != audio::SoundOutput::Stereo;
    const bool surround71 = mode == audio::SoundOutput::Surround71;
    if (surround) SurroundLevels(v, surround71, g);
    else {
        std::fill_n(&g[0][0], 8 * 8, 0.0f);
        float stereo[2][2]; Levels(v, stereo);
        for (unsigned c = 0; c < 2; ++c) for (unsigned s = 0; s < 2; ++s) g[c][s] = stereo[c][s];
    }
    if (!v.output) return;
    const auto parent = g_voices.find(v.output);
    if (parent == g_voices.end()) return;
    float spatial[8][8]{};
    if (surround) SurroundLevels(parent->second, surround71, spatial);
    else {
        float stereo[2][2]; Levels(parent->second, stereo);
        spatial[0][0] = stereo[0][0]; spatial[0][1] = stereo[0][1];
    }
    for (unsigned c = 0; c < std::min<unsigned>(v.channels, 8); ++c)
        for (unsigned s = 0; s < 8; ++s) g[c][s] += v.output_gain * spatial[0][s];
}

// a stream goes quiet: the synch hold ends, a started one loses its pause as well
void Deactivate(Voice& v) {
    v.sync = false;
    if (v.active) v.active = v.paused = v.ending = v.noactivate = false;
}

void TraceState(Voice& v, const char* phase) {
#ifndef XBE_RELEASE
    if (!v.trace) return;
    const auto observation = static_cast<unsigned long long>(v.trace->observation);
    uint64_t bytes = 0;
    uint32_t scanned = 0;
    for (const auto& packet : v.packets) {
        if (scanned == 64) break;
        bytes += packet.size;
        ++scanned;
    }
    LOGW("audio voice observation=%llu object=%08X phase=%s stream=%u flags=%08X format=%X channels=%u bits=%u align=%u rate=%u "
         "allocated=%u active=%u playing=%u paused=%u sync=%u noactivate=%u ending=%u pos=%.9g queue=%zu bytes=%llu scanned=%u truncated=%u",
         observation, v.obj, phase, unsigned(v.stream), v.creation_flags, v.tag, v.channels, v.bits, v.align, v.rate,
         unsigned(v.voice_allocated), unsigned(v.active), unsigned(v.playing), unsigned(v.paused), unsigned(v.sync),
         unsigned(v.noactivate), unsigned(v.ending), v.pos, v.packets.size(), static_cast<unsigned long long>(bytes), scanned,
         unsigned(scanned < v.packets.size()));
    float gains[2][2];
    Levels(v, gains);
    LOGW("audio voice observation=%llu object=%08X phase=%s matrix=%.9g/%.9g/%.9g/%.9g volume=%d headroom=%d pitch=%d step=%.9g "
         "is3d=%u mode=%u use3d=%u applied3d=%u position=%.9g/%.9g/%.9g distance=%.9g/%.9g",
         observation, v.obj, phase, gains[0][0], gains[0][1], gains[1][0], gains[1][1], v.volume_mb, v.headroom_mb,
         v.applied_pitch, v.applied_step, unsigned(v.is3d), v.mode, unsigned(v.use_voice_data), unsigned(v.applied_voice_data),
         v.p[0], v.p[1], v.p[2], v.min_dist, v.max_dist);
    const auto& e = v.envelope[1];
    LOGW("audio voice observation=%llu object=%08X phase=%s envelope=%u/%u/%u/%u/%u/%u/%u/%u current=%u/%u/%u/%.9g",
         observation, v.obj, phase, e[0], e[1], e[2], e[3], e[4], e[5], e[6], e[7], v.amplitude_phase,
         v.amplitude_count, v.amplitude_frame, v.amplitude_level);
    char bins[512]{};
    size_t written = 0;
    const uint32_t count = v.nbins ? v.nbins : 2;
    for (uint32_t i = 0; i < count && i < 8; ++i) {
        const uint32_t bin = v.nbins ? v.bin[i] : i;
        int n = std::snprintf(bins + written, sizeof(bins) - written, "%s%u:%d:%u:%.9g", i ? "," : "",
                              bin, v.bin_mb[bin], v.applied_attenuation[bin], v.applied_gain[bin]);
        if (n < 0 || size_t(n) >= sizeof(bins) - written) break;
        written += size_t(n);
    }
    LOGW("audio voice observation=%llu object=%08X phase=%s bins=id:volume:atten:gain %s", observation, v.obj, phase, bins);
    for (uint32_t i = 0; i < std::min<size_t>(v.packets.size(), 2); ++i) {
        const auto& p = v.packets[i];
        LOGW("audio voice observation=%llu object=%08X phase=%s packet=%u data=%08X size=%u used=%u completed=%08X status=%08X context=%08X",
             observation, v.obj, phase, i, p.data, p.size, p.used, p.completed_ptr, p.status_ptr, p.context);
    }
#endif
}

void FinishTrace(Voice& v, const char* reason) {
#ifndef XBE_RELEASE
    if (!v.trace) return;
    TraceState(v, reason);
    const auto& t = *v.trace;
    LOGW("audio voice summary observation=%llu object=%08X reason=%s frames=%u sampled=%u paused=%u sync=%u inactive=%u empty=%u "
         "source_peak=%.9g contribution_peak=%.9g amplitude_samples=%u amplitude_min=%.9g amplitude_max=%.9g amplitude_zero=%u nonfinite=%u",
         static_cast<unsigned long long>(t.observation), v.obj, reason, t.frames, t.sampled, t.paused, t.sync, t.inactive,
         t.empty, t.source_peak, t.contribution_peak, t.amplitude_samples, t.amplitude_samples ? t.amplitude_min : 0,
         t.amplitude_max, t.amplitude_zero, t.nonfinite);
    v.trace.reset();
#endif
}

void Render(float* out, uint32_t frames) {
    const uint32_t output_channels = audio::OutputChannels();
    const auto sound_output = audio::ActiveSoundOutput();
    const bool surround = sound_output != audio::SoundOutput::Stereo;
    std::memset(out, 0, size_t(frames) * output_channels * sizeof(float));
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (auto& [obj, v] : g_voices) {
#ifdef XBE_RELEASE
        Voice::Trace* const trace = nullptr;
#else
        auto* trace = v.trace ? &*v.trace : nullptr;
#endif
        uint32_t traced = 0;
        if (trace) {
            if (trace->first) { TraceState(v, "first-render"); trace->first = false; }
            traced = std::min(frames, audio::kRate * 2 - trace->frames);
            trace->frames += traced;
        }
        if (v.paused || v.sync || (v.stream ? !v.active : !v.playing)) {
            if (trace) {
                if (v.paused) trace->paused += traced;
                else if (v.sync) trace->sync += traced;
                else trace->inactive += traced;
            }
            if (trace && trace->frames == audio::kRate * 2) FinishTrace(v, "window");
            continue;
        }
        float g[2][2];
        Levels(v, g);
        float spatial[8][8];
        if (surround || v.output) OutputLevels(v, sound_output, spatial);
        uint32_t base = v.data + v.play_start;
        double step = v.applied_step;
        for (uint32_t i = 0; i < frames; i++) {
            uint32_t f = uint32_t(v.pos);
            float a, b, a1, b1;  // this frame and the next, interpolated between
            uint32_t source = 0, next_source = 0, next_frame = 0;
            if (v.stream) {
                while (!v.packets.empty() && f >= FramesOf(v, v.packets.front().size)) {
                    Packet pk = v.packets.front();
                    v.packets.pop_front();
                    pk.used = pk.size;
                    Complete(v, pk, 0);
                    v.pos -= FramesOf(v, pk.size);
                    f = uint32_t(v.pos);
                }
                if (v.packets.empty()) {
                    if (trace && i < traced) trace->empty += traced - i;
                    v.pos = 0;
                    if (v.ending) Deactivate(v);
                    else for (uint32_t silent = i; silent < frames; silent++) Amplitude(v);
                    break;
                }
                Packet& pk = v.packets.front();
                source = next_source = pk.data; next_frame = f;
                a = Sample(v, pk.data, f, 0);
                b = Sample(v, pk.data, f, 1);
                if (f + 1 < FramesOf(v, pk.size)) {
                    next_frame = f + 1;
                    a1 = Sample(v, pk.data, f + 1, 0);
                    b1 = Sample(v, pk.data, f + 1, 1);
                } else if (v.packets.size() > 1) {
                    next_source = v.packets[1].data; next_frame = 0;
                    a1 = Sample(v, v.packets[1].data, 0, 0);
                    b1 = Sample(v, v.packets[1].data, 0, 1);
                } else {
                    a1 = a;
                    b1 = b;
                }
            } else {
                uint32_t start = v.looping ? FramesOf(v, v.loop_start) : 0;
                uint32_t end = FramesOf(v, v.looping ? v.loop_start + v.loop_len : v.play_len);
                if (f >= end) {
                    if (!v.looping || end <= start) {
                        if (trace && i < traced) trace->inactive += traced - i;
                        v.playing = false;
                        v.pos = 0;
                        break;
                    }
                    v.pos = start + std::fmod(v.pos - start, double(end - start));
                    f = uint32_t(v.pos);
                }
                if (!v.data) {
                    if (trace && i < traced) trace->empty += traced - i;
                    break;
                }
                a = Sample(v, base, f, 0);
                b = Sample(v, base, f, 1);
                uint32_t next = f + 1 < end ? f + 1 : v.looping ? start : f;
                source = next_source = base; next_frame = next;
                a1 = Sample(v, base, next, 0);
                b1 = Sample(v, base, next, 1);
            }
            float t = float(v.pos - f);
            a += (a1 - a) * t;
            b += (b1 - b) * t;
            float amplitude = Amplitude(v);
            if (surround || v.output) {
                for (unsigned c = 0; c < std::min<unsigned>(v.channels, 8); ++c) {
                    float sample = c == 0 ? a : c == 1 ? b : Sample(v, source, f, c);
                    if (c > 1) sample += (Sample(v, next_source, next_frame, c) - sample) * t;
                    for (unsigned channel = 0; channel < output_channels; ++channel)
                        out[i * output_channels + channel] += amplitude * sample * spatial[c][channel];
                }
            } else {
                out[i * output_channels] += amplitude * (a * g[0][0] + b * g[1][0]);
                out[i * output_channels + 1] += amplitude * (a * g[0][1] + b * g[1][1]);
            }
            if (trace && i < traced) {
                const float left = amplitude * (a * g[0][0] + b * g[1][0]);
                const float right = amplitude * (a * g[0][1] + b * g[1][1]);
                ++trace->sampled;
                if (std::isfinite(a) && std::isfinite(b))
                    trace->source_peak = std::max({trace->source_peak, std::abs(a), std::abs(b)});
                if (std::isfinite(left) && std::isfinite(right))
                    trace->contribution_peak = std::max({trace->contribution_peak, std::abs(left), std::abs(right)});
                if (std::isfinite(amplitude)) {
                    ++trace->amplitude_samples;
                    trace->amplitude_zero += amplitude == 0;
                    trace->amplitude_min = std::min(trace->amplitude_min, amplitude);
                    trace->amplitude_max = std::max(trace->amplitude_max, amplitude);
                }
                if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(left) || !std::isfinite(right) || !std::isfinite(amplitude))
                    ++trace->nonfinite;
            }
            v.pos += step;
        }
        if (trace && trace->frames == audio::kRate * 2) FinishTrace(v, "window");
    }
    for (size_t i = 0; i < size_t(frames) * output_channels; i++) out[i] = std::clamp(out[i], -1.0f, 1.0f);
    audio::g_processed_frames.fetch_add(frames, std::memory_order_relaxed);
}

int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void Run(X86Context& ctx, const std::vector<Done>& done) {
    for (const Done& d : done) CallGuest(ctx, d.callback, {d.context, d.packet_context, d.status});
}

void Start() {
    if (g_started) return;
    g_started = true;
    audio::StartOutput(Render);
    // for a title that never calls DirectSoundDoWork: its callbacks come from here instead
    StartHostThread("dsound", [](X86Context& ctx) {
        constexpr int64_t kPumpMs = 250;
        for (;;) {
            std::vector<Done> done;
            {
                std::unique_lock<std::recursive_mutex> lock(g_lock);
                g_done_cv.wait_for(lock, std::chrono::milliseconds(50));
                if (NowMs() - g_pumped < kPumpMs) continue;
                done.assign(g_done.begin(), g_done.end());
                g_done.clear();
            }
            Run(ctx, done);
        }
    });
}

// WAVEFORMATEX
void ReadFormat(Voice& v, uint32_t wfx) {
    if (!wfx) return;
    v.tag = R16(wfx);
    v.channels = std::max<uint16_t>(R16(wfx + 2), 1);
    v.rate = R32(wfx + 4);
    v.align = std::max<uint16_t>(R16(wfx + 12), 1);
    v.bits = R16(wfx + 14);
    if (v.tag != 1 && v.tag != 0x69) LOG_FIRST(8, "dsound: format tag %X not supported", v.tag);
}

// DSMIXBINS: the voice's bins and their volumes
void SetBins(Voice& v, uint32_t mixbins) {
    v.nbins = 0;
    v.default_bins = !mixbins && !v.output;
    if (mixbins) {
        uint32_t n = std::min<uint32_t>(R32(mixbins), 8), pairs = R32(mixbins + 4);
        for (uint32_t i = 0; i < n; i++) {
            v.bin[i] = R32(pairs + i * 8) & 31;
            v.bin_mb[v.bin[i]] = std::bit_cast<int32_t>(R32(pairs + i * 8 + 4));
        }
        v.nbins = uint8_t(n);
    }
    ApplyVoiceGains(v);
}
// volumes only, the bins stay
void SetBinVolumes(Voice& v, uint32_t mixbins) {
    if (!mixbins) return;
    uint32_t n = std::min<uint32_t>(R32(mixbins), 32), pairs = R32(mixbins + 4);
    for (uint32_t i = 0; i < n; i++) v.bin_mb[R32(pairs + i * 8) & 31] = std::bit_cast<int32_t>(R32(pairs + i * 8 + 4));
    ApplyVoiceGains(v);
}
// 600 mB unless 3D or a mix in or effect in buffer
int32_t DefaultHeadroom(uint32_t flags) { return flags & 0x382010 ? 0 : 600; }

void InitVoice(Voice& v, uint32_t flags, X86Context& ctx) {
    v.creation_flags = flags;
    v.is3d = flags & 0x10;  // DSBCAPS_CTRL3D
    v.headroom_mb = DefaultHeadroom(flags);
    if (flags & 0x00400010) v.voice_data.emplace(std::array<uint32_t, 14>{});
    v.use_voice_data = v.voice_data.has_value();
    ApplyVoiceGains(v);
    SetVoiceFrequency(v, 0, ctx);
}

Voice* Find(uint32_t obj) {
    auto it = g_voices.find(obj);
    return it == g_voices.end() ? nullptr : &it->second;
}

uint32_t ReleaseBuffer(Voice& v) {
    if (--v.refs > 0) return uint32_t(v.refs);
    FinishTrace(v, "release");
    if (v.owned) mem::FreeContiguous(v.owned);
    const uint32_t obj = v.obj, output = v.output;
    g_voices.erase(obj);
    mem::FreeSystem(obj);
    if (auto* parent = Find(output)) ReleaseBuffer(*parent);
    return 0;
}

uint32_t NewBuffer(uint32_t desc, uint32_t out, X86Context& ctx) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Start();
    uint32_t obj = mem::AllocSystem(0x40);
    std::memset(HostPtr(obj), 0, 0x40);
    Voice& v = g_voices[obj];
    v.obj = obj;
    uint32_t flags = R32(desc + 4), bytes = R32(desc + 8);  // DSBUFFERDESC: size, flags, bytes, format, mix bins
    ReadFormat(v, R32(desc + 12));
    SetBins(v, R32(desc + 16));
    InitVoice(v, flags, ctx);
    if (bytes) {
        v.data = v.owned = mem::AllocContiguous(bytes, 0, 0xFFFFFFFF, 4);
        v.bytes = v.play_len = v.loop_len = bytes;
    }
    W32(out, obj);
    return 0;
}

float F32(uint32_t v) {
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

}  // namespace

void audio::TraceVoice(uint32_t object, uint64_t observation, const char* phase) {
#ifndef XBE_RELEASE
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    static uint32_t attempts = 0;
    if (attempts == 2) return;
    Voice* v = Find(object);
    if (v && v->trace) return;
    ++attempts;
    if (!v) {
        LOGW("audio voice observation=%llu object=%08X phase=%s missing=1",
             static_cast<unsigned long long>(observation), object, phase ? phase : "request");
        return;
    }
    v->trace.emplace();
    v->trace->observation = observation;
    TraceState(*v, phase ? phase : "request");
#endif
}

// device

// DSOUND objects are the host's; .XTLID names linked exports that would still run console code on them
static void AuditExports() {
#ifndef XBE_RELEASE
    static const uint32_t handled[] = {
        SYM(DirectSoundCreate), SYM(IDirectSound_Release), SYM(DirectSoundUseFullHRTF), SYM(DirectSoundUseLightHRTF),
        SYM(IDirectSound_GetSpeakerConfig),
        SYM(IDirectSound_SetEffectData), SYM(IDirectSound_EnableHeadphones), SYM(IDirectSound_SetMixBinHeadroom),
        SYM(IDirectSound_CommitDeferredSettings), SYM(IDirectSound_SetDopplerFactor), SYM(IDirectSound_SetRolloffFactor),
        SYM(IDirectSound_SetDistanceFactor), SYM(IDirectSound_SetVelocity), SYM(IDirectSound_SetI3DL2Listener),
        SYM(IDirectSound_SetPosition), SYM(IDirectSound_SetOrientation), SYM(IDirectSound_SynchPlayback), SYM(DirectSoundDoWork),
        SYM(IDirectSound_DownloadEffectsImage), SYM(IDirectSound_GetEffectData), SYM(IDirectSound_CommitEffectData),
        SYM(IDirectSound_GetOutputLevels), SYM(IDirectSoundBuffer_SetPlayRegion), SYM(IDirectSoundBuffer_SetAllParameters),
        SYM(IDirectSoundBuffer_SetFormat), SYM(IDirectSoundBuffer_SetOutputBuffer), SYM(IDirectSoundBuffer_SetRolloffCurve),
        SYM(IDirectSoundBuffer_StopEx), SYM(IDirectSoundBuffer_Set3DVoiceData), SYM(IDirectSoundBuffer_Use3DVoiceData),
        SYM(IDirectSoundStream_Set3DVoiceData), SYM(IDirectSoundStream_Use3DVoiceData), SYM(IDirectSoundStream_SetOutputBuffer),
        SYM(IDirectSoundBuffer_SetPitch), SYM(IDirectSoundStream_SetPitch),
        SYM(IDirectSoundBuffer_GetVoiceProperties), SYM(IDirectSoundStream_GetVoiceProperties),
        SYM(IDirectSoundBuffer_SetEG),
        SYM(XAudioDownloadEffectsImage), SYM(DirectSoundCreateBuffer), SYM(IDirectSound_CreateSoundBuffer),
        SYM(IDirectSoundBuffer_Release), SYM(IDirectSoundBuffer_Unlock), SYM(IDirectSoundBuffer_SetBufferData),
        SYM(IDirectSoundBuffer_Play), SYM(IDirectSoundBuffer_Stop), SYM(IDirectSoundBuffer_SetLoopRegion),
        SYM(IDirectSoundBuffer_GetStatus), SYM(IDirectSoundBuffer_GetCurrentPosition), SYM(IDirectSoundBuffer_SetCurrentPosition),
        SYM(IDirectSoundBuffer_Lock), SYM(IDirectSoundBuffer_SetVolume), SYM(IDirectSoundBuffer_SetFrequency),
        SYM(IDirectSoundBuffer_SetFilter), SYM(IDirectSoundBuffer_SetHeadroom), SYM(IDirectSoundBuffer_SetMixBinVolumes),
        SYM(IDirectSoundBuffer_SetMixBins), SYM(IDirectSoundBuffer_SetMaxDistance), SYM(IDirectSoundBuffer_SetMinDistance),
        SYM(IDirectSoundBuffer_SetPosition), SYM(IDirectSoundBuffer_SetVelocity), SYM(IDirectSoundBuffer_SetI3DL2Source),
        SYM(DirectSoundCreateStream), SYM(IDirectSound_CreateSoundStream), SYM(CDirectSoundStream_AddRef), SYM(CDirectSoundStream_SetFormat),
        SYM(CDirectSoundStream_Release), SYM(CDirectSoundStream_GetInfo), SYM(CDirectSoundStream_GetStatus),
        SYM(CDirectSoundStream_Process), SYM(CDirectSoundStream_Discontinuity), SYM(CDirectSoundStream_Flush),
        SYM(CDirectSoundStream_FlushEx), SYM(CDirectSoundStream_Pause), SYM(CDirectSoundStream_SetVolume),
        SYM(CDirectSoundStream_SetFrequency), SYM(CDirectSoundStream_SetFilter), SYM(CDirectSoundStream_SetHeadroom),
        SYM(CDirectSoundStream_SetMixBinVolumes), SYM(CDirectSoundStream_SetMixBins), SYM(CDirectSoundStream_SetMaxDistance),
        SYM(CDirectSoundStream_SetMinDistance), SYM(CDirectSoundStream_SetPosition), SYM(CDirectSoundStream_SetVelocity),
        SYM(CDirectSoundStream_SetI3DL2Source), SYM(IDirectSoundStream_SetEG),
        SYM(IDirectSoundBuffer_SetLFO), SYM(IDirectSoundStream_SetLFO)};
    std::string left;
    // the library's own section: the WMA decoder shares the export ids and touches no DSOUND object
    uint32_t lo = 0, hi = 0;
    for (auto& s : g_image->sections)
        if (SYM(DirectSoundCreate) - s.va < s.vsize) lo = s.va, hi = s.va + s.vsize;
    for (auto& s : g_image->sections)
        for (uint32_t o = 0; s.name == ".XTLID" && o + 8 <= std::min(s.vsize, s.rsize); o += 8) {
            uint32_t id = g_image->U32(s.raw + o), va = g_image->U32(s.raw + o + 4);
            auto done = [&](uint32_t f) { return std::find(std::begin(handled), std::end(handled), f) != std::end(handled); };
            // a jmp to a host version is covered by it
            if (id >> 16 != 0xB || va < lo || va >= hi || !dispatch::Find(va) || done(va) ||  // 0xB: DSOUND's library id
                (G<uint8_t>(va) == 0xE9 && done(va + 5 + R32(va + 1))))
                continue;
            char b[24];
            std::snprintf(b, sizeof b, " %05X at %08X", id, va);
            left += b;
        }
    if (!left.empty()) LOGW("dsound: exports running their original code:%s", left.c_str());
#endif
}

#if HAS_IDirectSoundBuffer_SetLFO
HLE_STDCALL(IDirectSoundBuffer_SetLFO, 2) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Voice* v = Find(a[0]);
    return v ? SetLfo(*v, a[1]) : 0x80004005u;
}
#endif
#if HAS_IDirectSoundStream_SetLFO
HLE_STDCALL(IDirectSoundStream_SetLFO, 2) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Voice* v = Find(a[0]);
    return v ? SetLfo(*v, a[1]) : 0x80004005u;
}
#endif

HLE_STDCALL(DirectSoundCreate, 3) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Start();
    if (!g_ds) {
        AuditExports();
        g_ds = mem::AllocSystem(0x40);
        std::memset(HostPtr(g_ds), 0, 0x40);
    }
    W32(a[1], g_ds);
    return 0;
}
HLE_STDCALL(IDirectSound_Release, 1) { return 0; }
// Keep the original FullHRTF selector: it initializes guest spatial-calculation callbacks.
HLE_STDCALL(DirectSoundUseLightHRTF, 0) { return 0; }
HLE_STDCALL(IDirectSound_GetSpeakerConfig, 2) {
    W32(a[1], 0);  // DSSPEAKER_STEREO
    return 0;
}
HLE_STDCALL(IDirectSound_SetEffectData, 6) { return 0; }
HLE_STDCALL(IDirectSound_EnableHeadphones, 2) { return 0; }
HLE_STDCALL(IDirectSound_SetMixBinHeadroom, 3) { return 0; }
HLE_STDCALL(IDirectSound_CommitDeferredSettings, 1) { return 0; }
HLE_STDCALL(IDirectSound_SetDopplerFactor, 3) { return 0; }
HLE_STDCALL(IDirectSound_SetRolloffFactor, 3) { return 0; }
HLE_STDCALL(IDirectSound_SetDistanceFactor, 3) { return 0; }
HLE_STDCALL(IDirectSound_SetVelocity, 5) { return 0; }
HLE_STDCALL(IDirectSound_SetI3DL2Listener, 3) { return 0; }
HLE_STDCALL(IDirectSound_SetPosition, 5) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (int i = 0; i < 3; i++) g_listener[i] = F32(a[1 + i]);
    return 0;
}
HLE_STDCALL(IDirectSound_SetOrientation, 8) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (int i = 0; i < 3; i++) {
        g_front[i] = F32(a[1 + i]);
        g_top[i] = F32(a[4 + i]);
    }
    return 0;
}
HLE_STDCALL(DirectSoundDoWork, 0) {
    g_pumped = NowMs();
    std::vector<Done> done;
    {
        std::lock_guard<std::recursive_mutex> lock(g_lock);
        done.assign(g_done.begin(), g_done.end());
        g_done.clear();
    }
    Run(ctx, done);
    return 0;
}
// starts together every voice played or unpaused with the synch playback flag
HLE_STDCALL(IDirectSound_SynchPlayback, 1) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (auto& [obj, v] : g_voices) v.sync = false;
    return 0;
}

// Effects run on the console's DSP and are not reproduced.
// the descriptor keeps the image's effect list so the title finds its indices, every segment points at zeroed memory
static uint32_t EffectsDesc(const std::vector<uint8_t>& img, const char* name) {
    XDK_REQUIRE("dsound", XDK_KEY(EffectsImage_Skip0), XDK_KEY(EffectsImage_Skip1), XDK_KEY(EffectsImage_Desc));
    auto u32 = [&](size_t o) { uint32_t v = 0; if (o + 4 <= img.size()) std::memcpy(&v, &img[o], 4); return v; };
    size_t t = XDK_EffectsImage_Desc + size_t(u32(XDK_EffectsImage_Skip0) + u32(XDK_EffectsImage_Skip1)) * 4;
    uint32_t count = std::min<uint32_t>(u32(t), 64);
    LOGI("dsound: effects image %s, %u effects", name, count);
    uint32_t desc = mem::AllocSystem(8 + std::max(count, 1u) * 32);
    W32(desc, count);
    W32(desc + 4, u32(t + 4));
    for (uint32_t i = 0; i < count; i++) {
        size_t m = t + 8 + i * 32;
        uint32_t d = desc + 8 + i * 32;
        for (int k = 0; k < 4; k++) {
            uint32_t size = u32(m + k * 8 + 4);
            uint32_t seg = mem::AllocSystem(std::max(size, 0x40u));
            std::memset(HostPtr(seg), 0, std::max(size, 0x40u));
            W32(d + k * 8, seg);
            W32(d + k * 8 + 4, size);
        }
    }
    return desc;
}

HLE_STDCALL(XAudioDownloadEffectsImage, 4) {
    std::string name = ReadCString(a[0]);
    std::vector<uint8_t> img;
    if (a[2] & 1) {
        bool found = false;
        if (g_image) for (size_t i = 0; i < g_image->sections.size(); i++) {
            const auto& sec = g_image->sections[i];
            if (!std::equal(name.begin(), name.end(), sec.name.begin(), sec.name.end(),
                            [](uint8_t a, uint8_t b) { return std::tolower(a) == std::tolower(b); })) continue;
            uint32_t header = g_image->U32(0x120) + uint32_t(i) * 56;
            uint32_t va = R32(header + 4), size = R32(header + 8);
            if (!size || va < g_image->base ||
                uint64_t(va) + size > uint64_t(g_image->base) + g_image->image_size ||
                uint64_t(va) + size > 0x100000000ull) return 0x80070057;
            try { img.resize(size); } catch (const std::bad_alloc&) { return 0x8007000E; }
            uint32_t status = CallGuest(ctx, dispatch::KernelThunkAddress(327), {header});
            if (int32_t(status) < 0) {
                uint32_t error = CallGuest(ctx, dispatch::KernelThunkAddress(301), {status});
                return int32_t(error) > 0 ? 0x80070000 | (error & 0xFFFF) : error;
            }
            // Non-preloaded sections need a load reference; the copied image outlives its release.
            std::memcpy(img.data(), HostPtr(va), size);
            CallGuest(ctx, dispatch::KernelThunkAddress(328), {header});
            found = true;
            break;
        }
        if (!found) return 0x80070490;
    } else {
        if (!ReadGameFile(name, img)) return 0x80004005;
    }
    uint32_t desc = EffectsDesc(img, name.c_str());
    if (a[3]) W32(a[3], desc);
    return 0;
}

// (this, image, size, location, descriptor out): the title loaded the image itself
HLE_STDCALL(IDirectSound_DownloadEffectsImage, 5) {
    std::vector<uint8_t> img(static_cast<uint8_t*>(HostPtr(a[1])), static_cast<uint8_t*>(HostPtr(a[1])) + a[2]);
    uint32_t desc = EffectsDesc(img, "from memory");
    if (a[4]) W32(a[4], desc);
    return 0;
}
// (this, effect, offset, data, size): SetEffectData keeps nothing, so effect memory reads as zero
HLE_STDCALL(IDirectSound_GetEffectData, 5) {
    if (a[3]) std::memset(HostPtr(a[3]), 0, a[4]);
    return 0;
}
HLE_STDCALL(IDirectSound_CommitEffectData, 1) { return 0; }
// (this, DSOUTPUTLEVELS out, reset peaks): 16 dwords of meters, silent
HLE_STDCALL(IDirectSound_GetOutputLevels, 3) {
    if (a[1]) std::memset(HostPtr(a[1]), 0, 64);
    return 0;
}

// buffers

HLE_STDCALL(DirectSoundCreateBuffer, 2) { return NewBuffer(a[0], a[1], ctx); }
HLE_STDCALL(IDirectSound_CreateSoundBuffer, 4) { return NewBuffer(a[1], a[2], ctx); }

#define BUFFER(name, nargs)                                 \
    static uint32_t buf_##name(Voice& v, const Args& a);    \
    HLE_STDCALL(IDirectSoundBuffer_##name, nargs) {         \
        std::lock_guard<std::recursive_mutex> lock(g_lock); \
        Voice* v = Find(a[0]);                              \
        return v ? buf_##name(*v, a) : 0x80004005u;         \
    }                                                       \
    static uint32_t buf_##name([[maybe_unused]] Voice& v, [[maybe_unused]] const Args& a)

BUFFER(Release, 1) {
    return ReleaseBuffer(v);
}
BUFFER(Unlock, 5) { return 0; }
BUFFER(SetBufferData, 3) {
    if (a[1] == v.data && a[2] == v.bytes) return 0;
    // the library frees its own memory, and makes it again for a size with no data
    if (v.owned && v.owned != a[1]) {
        mem::FreeContiguous(v.owned);
        v.owned = 0;
    }
    v.data = a[1];
    if (!a[1] && a[2]) v.data = v.owned = mem::AllocContiguous(a[2], 0, 0xFFFFFFFF, 4);
    v.bytes = v.play_len = v.loop_len = a[2];
    v.play_start = v.loop_start = 0;
    v.pos = 0;
    v.block = -1;
    return 0;
}
BUFFER(Play, 4) {
    ActivateVoice(v);
    if (!v.playing) StartAmplitude(v);
    v.playing = true;
    v.looping = a[3] & 1;
    if (a[3] & 2) v.pos = 0;
    v.sync = a[3] & 4;
    return 0;
}
BUFFER(Stop, 1) {
    v.playing = false;
    return 0;
}
// (this, time low, time high, flags): stops now, the release envelope is not reproduced
BUFFER(StopEx, 4) {
    v.playing = false;
    return 0;
}
// (this, start, length) in bytes, 0 length plays to the end. The loop becomes the whole region.
BUFFER(SetPlayRegion, 3) {
    if (a[1] > v.bytes || a[2] > v.bytes - a[1]) return 0x88780032u;  // DSERR_INVALIDCALL
    v.play_start = a[1];
    v.play_len = v.loop_len = a[2] ? a[2] : v.bytes - a[1];
    v.loop_start = 0;
    v.pos = 0;
    v.block = -1;
    return 0;
}
BUFFER(SetLoopRegion, 3) {
    if (a[1] > v.play_len || a[2] > v.play_len - a[1]) return 0x88780032u;
    v.loop_start = a[1];
    v.loop_len = a[2] ? a[2] : v.play_len - a[1];
    return 0;
}
BUFFER(GetStatus, 2) {
    W32(a[1], (v.playing ? 1u : 0u) | (v.playing && v.looping ? 4u : 0u));  // DSBSTATUS_PLAYING, DSBSTATUS_LOOPING
    return 0;
}
BUFFER(GetCurrentPosition, 3) {
    uint32_t p = BytesOf(v, uint32_t(v.pos));
    if (a[1]) W32(a[1], p);
    if (a[2]) W32(a[2], v.play_len ? (p + BytesOf(v, 64 * 4)) % v.play_len : 0);
    return 0;
}
BUFFER(SetCurrentPosition, 2) {
    v.pos = FramesOf(v, a[1]);
    return 0;
}
BUFFER(Lock, 8) {
    uint32_t off = a[1], n = a[2];
    if (a[7] & 1) n = v.bytes;  // DSBLOCK_ENTIREBUFFER
    if (!v.bytes) return 0x80004005u;  // E_FAIL
    off %= v.bytes;
    uint32_t first = std::min(n, v.bytes - off);
    W32(a[3], v.data + off);
    W32(a[4], first);
    if (a[5]) W32(a[5], n > first ? v.data : 0);
    if (a[6]) W32(a[6], n > first ? n - first : 0);
    return 0;
}
BUFFER(SetVolume, 2) {
    v.volume_mb = std::bit_cast<int32_t>(a[1]);
    ApplyVoiceGains(v);
    return 0;
}
BUFFER(SetFrequency, 2) {
    SetVoiceFrequency(v, a[1], a.ctx);
    return 0;
}
BUFFER(SetPitch, 2) {
    SetVoicePitch(v, a[1]);
    return 0;
}
BUFFER(GetVoiceProperties, 2) { return GetVoiceProperties(v, a[1]); }
BUFFER(SetEG, 2) { return SetEnvelope(v, a[1]); }
BUFFER(SetFilter, 2) { return SetVoiceFilter(v, a[1]); }
BUFFER(Set3DVoiceData, 2) { return SetVoiceData(v, a[1]); }
BUFFER(Use3DVoiceData, 2) { return UseVoiceData(v, a[1]); }
BUFFER(SetHeadroom, 2) {
    v.headroom_mb = std::bit_cast<int32_t>(a[1]);
    ApplyVoiceGains(v);
    return 0;
}
BUFFER(SetMixBinVolumes, 2) {
    SetBinVolumes(v, a[1]);
    return 0;
}
BUFFER(SetMixBins, 2) {
    SetBins(v, a[1]);
    return 0;
}
BUFFER(SetMaxDistance, 3) {
    v.max_dist = F32(a[1]);
    return 0;
}
BUFFER(SetMinDistance, 3) {
    v.min_dist = F32(a[1]);
    return 0;
}
BUFFER(SetPosition, 5) {
    for (int i = 0; i < 3; i++) v.p[i] = F32(a[1 + i]);
    return 0;
}
BUFFER(SetVelocity, 5) { return 0; }
BUFFER(SetI3DL2Source, 3) { return 0; }
// (this, DS3DBUFFER, apply): position at +4, distances at +0x34 and +0x38, mode at +0x3C
BUFFER(SetAllParameters, 3) {
    for (int i = 0; i < 3; i++) v.p[i] = F32(R32(a[1] + 4 + i * 4));
    v.min_dist = F32(R32(a[1] + 0x34));
    v.max_dist = F32(R32(a[1] + 0x38));
    v.mode = R32(a[1] + 0x3C);
    return 0;
}
// (this, points, count, apply)
BUFFER(SetRolloffCurve, 4) {
    v.curve.clear();
    for (uint32_t i = 0; a[1] && i < std::min<uint32_t>(a[2], 64); i++) v.curve.push_back(F32(R32(a[1] + i * 4)));
    return 0;
}
static uint32_t SetOutputBuffer(Voice& v, uint32_t output) {
    if (output == v.output) return 0;
    Voice* parent = output ? Find(output) : nullptr;
    if (output && (!parent || parent == &v || parent->stream)) return 0x80070057u;
    // shortcut: Only the observed one-stage mono mix-in graph is supported;
    // prove nested routing and inherited parent pitch before extending it.
    if (parent && (!(parent->creation_flags & 0x82000) || parent->channels != 1 || parent->output
                   || (v.creation_flags & 0x82000) || v.channels > 8)) return 0x80004001u;
    const uint32_t previous = v.output;
    if (parent) ++parent->refs;
    v.output = output;
    if (parent) { v.nbins = 0; v.default_bins = false; }
    ApplyVoiceGains(v);
    if (auto* old = Find(previous)) ReleaseBuffer(*old);
    return 0;
}
BUFFER(SetOutputBuffer, 2) { return SetOutputBuffer(v, a[1]); }
BUFFER(SetFormat, 2) {
    FinishTrace(v, "format");
    ReadFormat(v, a[1]);
    SetVoiceFrequency(v, 0, a.ctx);
    ApplyVoiceGains(v);
    v.block = -1;
    return 0;
}

// streams, the object carries the XDK's own vtable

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
    uint32_t flags = R32(desc);
    v.max_packets = std::max<uint32_t>(R32(desc + 4), 1);
    ReadFormat(v, R32(desc + 8));
    v.callback = R32(desc + 12);
    v.context = R32(desc + 16);
    SetBins(v, R32(desc + 20));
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
            r = v ? str_##name(*v, a) : 0x80004005u;            \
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
    W32(info + 4, v.tag == 0x69 ? 36u * v.channels : v.align);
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
