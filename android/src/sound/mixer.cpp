// TODO-DARKWATCH: the comments below describe BLACK's mixing (HRTF table address,
// speaker bins). The mixer itself is generic; verify the tables/bins against the
// Darkwatch hooks (sound_pool.cpp / cri_lifetime.cpp) when porting the audio.
// decoding, levels and the mix
#include <chrono>
#include <cstdio>

#include "audio/audio.h"
#include "cpu/x86_ops.h"
#include "sound/sound.h"

namespace audio {
// Process-scoped completed mixer frames, including silence; wraps at 32 bits, never advances on reads.
// Shared by native output and the null-audio harness; no voice/device-object reset in this one-shot runtime.
static std::atomic<uint32_t> g_processed_frames{0};
uint32_t SampleCounter() { return g_processed_frames.load(std::memory_order_relaxed); }
}  // namespace audio

namespace sound {

const int kIndex[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};
const int kStep[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21,
    23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
    73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209,
    230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
    724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
    7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
    22385, 24623, 27086, 29794, 32767};

// one 36 byte per channel IMA block, the voice plays 64 of its 65 frames
void DecodeBlock(const uint8_t* b, int ch, int16_t* out) {
    for (int c = 0; c < ch; c++) {
        // header per channel: 16 bit first sample, step index
        int pred = int16_t(b[c * 4] | b[c * 4 + 1] << 8);
        int idx = std::min<int>(b[c * 4 + 2], 88);
        out[c] = int16_t(pred);
        const uint8_t* d = b + ch * 4;
        for (int k = 0; k < 8; k++) {
            // 4 bytes of 8 nibbles per channel, channels interleaved
            for (int j = 0; j < 8; j++) {
                int n = (d[(k * ch + c) * 4 + j / 2] >> ((j & 1) * 4)) & 15;
                int step = kStep[idx];
                int diff = step >> 3;
                if (n & 1) diff += step >> 2;
                if (n & 2) diff += step >> 1;
                if (n & 4) diff += step;
                pred = std::clamp(n & 8 ? pred - diff : pred + diff, -32768, 32767);
                idx = std::clamp(idx + kIndex[n], 0, 88);
                out[(1 + k * 8 + j) * ch + c] = int16_t(pred);
            }
        }
    }
}

// The decoded ADPCM block at guest address at. A frame between two blocks reads both, so the one before stays too.
const int16_t* DecodedBlock(Voice& v, int64_t at) {
    if (at == v.block) return v.decoded[v.slot];
    int64_t before = v.block_decoded_now ? v.block : -1;
    if (at != v.spare_block) {
        int16_t* into = v.decoded[v.slot ^ 1];
        DecodeBlock(static_cast<const uint8_t*>(HostPtr(uint32_t(at))), std::min<int>(v.channels, 8), into);
    }
    v.spare_block = before;
    v.block = at;
    v.slot ^= 1;
    v.block_decoded_now = true;
    return v.decoded[v.slot];
}

// sample of channel c at frame f of memory starting at data
float Sample(Voice& v, uint32_t data, uint32_t f, int c) {
    c = std::min<int>(c, v.channels - 1);
    const uint8_t* p = static_cast<const uint8_t*>(HostPtr(data));
    if (v.tag == kFormatXboxAdpcm) {
        int64_t at = int64_t(data) + int64_t(f / kAdpcmFrames) * kAdpcmBlockBytes * v.channels;
        return DecodedBlock(v, at)[(f % kAdpcmFrames) * v.channels + c] / 32768.0f;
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

// --- Darkwatch voice model, ported verbatim from the patch's dsound.cpp ---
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
    // v3 diagnostic: the game never calls DirectSoundDoWork (zero call sites in the
    // recompiled code), so the v2 HRTF check inside its HLE handler could never run
    // and the "HRTF spatial table installed" line never appeared in log_23/log_27.
    // A voice requesting HRTF processing proves the game already ran its spatial
    // callback through [0x3C62D4] (the v1 build trapped on the first such call);
    // log the installed table once, here, where the device log shows the warnings.
    if (mask & 0x40) {
        static bool logged_hrtf_table = false;
        if (!logged_hrtf_table) {
            const uint32_t cb = R32(0x3C62D4);
            if (cb) {
                LOGI("dsound: HRTF spatial table installed: [0x3C62D4]=%08X count=%u", cb, R32(0x3C62FC));
                logged_hrtf_table = true;
            }
        }
    }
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

float SpeakerGain(const Voice& v, uint32_t bin) {
    float gain = v.applied_gain[bin];
    // Only spatial XTLK sends use native direction. Direct speakers, centre and LFE retain their authored gains.
    if (bin >= 6 && bin <= 9 && (v.creation_flags & 0x00200010) && v.mode != 2
        && v.use_voice_data && v.applied_voice_data)
        gain *= v.direction_balance[bin & 1];
    return gain;
}

// --- end Darkwatch voice model ---

// Degrees from straight ahead, plus to the right. The library's octant estimate (0x21BC01), not atan2: it picks
// the 3 degree HRTF entry and the interaural delay.
float Azimuth(const float d[3], const float front[3], const float right[3]) {
    float ahead = d[0] * front[0] + d[1] * front[1] + d[2] * front[2];
    float side = d[0] * right[0] + d[1] * right[1] + d[2] * right[2];
    float a = std::fabs(ahead);
    float s = std::fabs(side);
    float deg = 0;
    if (a > s) deg = 45 * s / a;
    else if (s > 0) deg = 90 - 45 * a / s;
    if (ahead < 0) deg = 180 - deg;
    return side < 0 ? -deg : deg;
}

// Interaural delay in samples, above 0 the left ear hears later. Black's light HRTF table (0x2233B0) holds it
// in the last byte of the far ear's filter, one entry every 3 degrees. With speakers behind the listener a sound
// behind takes the entry of its mirror in front (0x4D4D6C in Double Agent).
float Itd(float azimuth, bool surround) {
    if (surround && std::fabs(azimuth) > 90) azimuth = std::copysign(180 - std::fabs(azimuth), azimuth);
    static const uint8_t kDelay[61] = {0,  2,  3,  4,  4,  5,  6,  9,  10, 11, 12, 12, 13, 14, 17, 18,
                                       19, 20, 21, 21, 22, 23, 24, 25, 26, 28, 29, 29, 31, 30, 30, 31,
                                       30, 28, 27, 28, 27, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16, 15,
                                       14, 13, 13, 12, 11, 8,  7,  6,  6,  3,  2,  2,  0};
    if (!(std::fabs(azimuth) <= 180)) return 0;
    int deg = int(std::fabs(azimuth) + 1.5f) / 3 * 3;
    float delay = kDelay[deg / 3];
    return azimuth < 0 ? -delay : delay;
}

// distance attenuation, 1.0 inside the minimum distance
float Attenuation(const Voice& v, float dist) {
    if (dist <= v.min_dist) return 1.0f;
    if (v.curve.empty()) return v.min_dist / std::min(dist, v.max_dist);
    if (v.max_dist <= v.min_dist) return 1.0f;
    // points spread evenly from min to max distance, 1.0 at min
    float pos = (std::min(dist, v.max_dist) - v.min_dist) / (v.max_dist - v.min_dist) * v.curve.size();
    size_t i = std::min(size_t(pos), v.curve.size() - 1);
    float from = i ? v.curve[i - 1] : 1.0f;
    return from + (v.curve[i] - from) * (pos - i);
}

// Share of a 3D voice for the crosstalk pair behind, by power (0x4D1986 in Double Agent): none to 45 degrees,
// half at 90, all from 135, drawn towards half and half within half a unit of the head. Black turns sounds on the
// horizontal plane only, so no elevation.
float BackShare(float azimuth, float dist) {
    float back = std::clamp(std::fabs(azimuth) / 90 - 0.5f, 0.0f, 1.0f);
    if (dist < 0.5f) back = ((back - 0.5f) * dist + 1) * 0.5f;
    return back;
}

// Where a 3D voice sits for the library's 3D pass (DSOUND 0x219074): distance attenuation and azimuth
Place Locate(const Voice& v) {
    Place at;
    if (!v.is3d || v.mode == 2) return at;
    at.on = true;
    bool rel = v.mode == 1;  // the position is already in listener space
    float d[3] = {v.p[0], v.p[1], v.p[2]};
    for (int i = 0; i < 3 && !rel; i++) d[i] -= g_listener[i];
    float dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    at.att = Attenuation(v, dist);
    static const float kHeadFront[3] = {0, 0, 1};
    static const float kHeadRight[3] = {1, 0, 0};
    float right[3] = {g_top[1] * g_front[2] - g_top[2] * g_front[1], g_top[2] * g_front[0] - g_top[0] * g_front[2],
                      g_top[0] * g_front[1] - g_top[1] * g_front[0]};
    float level[3] = {d[0], 0, d[2]};  // the library turns the sound on the horizontal plane only
    const float* front = rel ? kHeadFront : g_front;
    const float* side = rel ? kHeadRight : right;
    at.azimuth = Azimuth(level, front, side);
    // surround without headphones splits the crosstalk pairs (0x4CF3F7 in Double Agent)
    if (audio::IsSurround() && !g_headphones) {
        float back = BackShare(at.azimuth, dist);
        at.front = std::sqrt(1 - back);
        at.back = std::sqrt(back);
    }
    return at;
}

// mix bins 6 to 9 are the crosstalk front left, front right, back left and back right
constexpr uint32_t kCrosstalkFrontLeft = 6;
constexpr uint32_t kCrosstalkFrontRight = 7;
constexpr uint32_t kCrosstalkBackLeft = 8;
constexpr uint32_t kCrosstalkBackRight = 9;

// The library's level of a 3D voice in a bin (0x21E94D): the crosstalk pairs take their shares, every bin takes the
// distance attenuation. Left and right come from the HRTF.
float BinScale(const Place& at, uint32_t bin) {
    if (!at.on) return 1.0f;
    if (bin == kCrosstalkFrontLeft || bin == kCrosstalkFrontRight) return at.att * at.front;
    if (bin == kCrosstalkBackLeft || bin == kCrosstalkBackRight) return at.att * at.back;
    return at.att;
}

// Row of a voice channel's level. A mono 3D voice leaves the HRTF as two ears: the left ear feeds the left
// crosstalk bins, the right ear the right ones, every other bin hears the voice as it is.
uint32_t RowOf(const Place& at, const Voice& v, uint32_t c, uint32_t bin) {
    if (!at.on || v.channels != 1) return c;
    if (bin == kCrosstalkFrontLeft || bin == kCrosstalkBackLeft) return kLeftEar;
    if (bin == kCrosstalkFrontRight || bin == kCrosstalkBackRight) return kRightEar;
    return kDry;
}

// Black pans its in-game sounds over bins 19 to 24, the six speakers again in speaker order (its music lists 0 1 4 5
// 2 3 where they list 19 20 23 24 21 22), which its DSP image passes on to the speakers
constexpr uint32_t kSpeakerCopy = 19;
bool SpeakerCopy(uint32_t bin) { return bin >= kSpeakerCopy && bin < kSpeakerCopy + 6; }

// the speaker a bin plays on: bins 0 to 5 and their copy are the speakers, the crosstalk bins join the front and
// back pairs
static_assert(audio::Centre == 2 && audio::Sub == 3 && audio::BackRight == 5);
void PlaceBin(uint32_t bin, float x, float g[kOuts]) {
    static const audio::Speaker kCrosstalk[4] = {audio::FrontLeft, audio::FrontRight, audio::BackLeft,
                                                 audio::BackRight};
    if (SpeakerCopy(bin)) bin -= kSpeakerCopy;
    uint32_t to = bin < kCrosstalkFrontLeft ? bin : kCrosstalk[bin - kCrosstalkFrontLeft];
    g[to] = std::max(g[to], x);
}

// Gain of each row on host left and right and into the reverb.
// Rows are the voice's channels, or the two ears and the voice itself for a mono 3D voice. A hardware voice
// holds two channels and owns a run of slots, which alternate between them.
Gains Levels(const Voice& v, const Place& at) {
    static const uint8_t kFront[2] = {0, 1};
    const uint8_t* bin = v.nbins ? v.bin : kFront;
    uint32_t n = v.nbins ? v.nbins : 2;
    uint32_t voices = (std::max<uint32_t>(v.channels, 1) - 1) / 2 + 1;
    uint32_t per = std::max<uint32_t>(n / voices, 2);
    uint32_t step = v.channels == 1 ? 1 : 2;
    bool speakers = false;
    // muted speaker bins do not count: such a voice is heard through its effect send
    for (uint32_t s = 0; s < n; s++) {
        uint32_t b = bin[s];
        bool speaker = (b < 10 && b != 3) || (SpeakerCopy(b) && b != kSpeakerCopy + 3);
        speakers |= speaker && v.bin_mb[b] > -10000;
    }
    Gains g;
    for (uint32_t c = 0; c < v.channels && c < 2; c++) {
        for (uint32_t s = c; s < per && s < n; s += step) {
            uint32_t b = bin[s];
            // Darkwatch: the applied gain already folds bin volume, voice volume, headroom and the
            // precomputed 3D attenuation into one number; the 3D pass only adds distance/azimuth.
            float x = SpeakerGain(v, b) * BinScale(at, b);
            uint32_t r = RowOf(at, v, c, b);
            if (kSends >> b & 1) {
                g.send[r] += std::ldexp(x, -g_bin_headroom[b]);
                continue;
            }
            if (speakers && b > 9 && !SpeakerCopy(b)) continue;  // other effect sends
            float* row = g.out[r];
            if (speakers) {
                PlaceBin(b, x, row);
                continue;
            }
            // a voice with no speaker bin plays on the front pair
            row[audio::FrontLeft] = std::max(row[audio::FrontLeft], x);
            row[audio::FrontRight] = std::max(row[audio::FrontRight], x);
        }
    }
    // a sound placed at NaN goes silent alone; its NaN gain would silence the whole mix
    for (uint32_t r = 0; r < kRows; r++) {
        for (uint32_t o = 0; o < kOuts; o++)
            if (!std::isfinite(g.out[r][o])) g.out[r][o] = 0;
        if (!std::isfinite(g.send[r])) g.send[r] = 0;
    }
    return g;
}

// 3D levels follow the listener once a game frame: stepped per block, a fast turn clicks
Gains UpdateRamp(Voice& v, const Gains& g, uint32_t frames) {
    if (!v.has_gain) v.gain = g;
    v.has_gain = true;
    Gains step;
    for (uint32_t r = 0; r < kRows; r++) {
        for (uint32_t o = 0; o < kOuts; o++) step.out[r][o] = (g.out[r][o] - v.gain.out[r][o]) / float(frames);
        step.send[r] = (g.send[r] - v.gain.send[r]) / float(frames);
    }
    return step;
}

// a row's level on one output or on the reverb send, ramped across the block
struct Lane {
    uint32_t row;
    uint32_t out;
    float gain;
    float step;
};

// The levels a block can hear. A level that is zero at both ends of its ramp only ever adds zero to a mix that
// starts at +0, so leaving it out changes no bit.
struct Lanes {
    Lane out[kRows * kOuts];
    uint32_t outs = 0;
    Lane send[kRows];
    uint32_t sends = 0;
};

Lanes AudibleLanes(const Gains& from, const Gains& step) {
    Lanes l;
    for (uint32_t r = 0; r < kRows; r++) {
        for (uint32_t o = 0; o < kOuts; o++) {
            if (from.out[r][o] != 0 || step.out[r][o] != 0) l.out[l.outs++] = {r, o, from.out[r][o], step.out[r][o]};
        }
        if (from.send[r] != 0 || step.send[r] != 0) l.send[l.sends++] = {r, 0, from.send[r], step.send[r]};
    }
    return l;
}

// one frame of the voice's rows into the mix, each level a step further along its ramp
void MixFrame(Lanes& l, const float s[kRows], float* frame, float& send) {
    for (uint32_t k = 0; k < l.outs; k++) {
        Lane& a = l.out[k];
        a.gain += a.step;
        frame[a.out] += s[a.row] * a.gain;
    }
    for (uint32_t k = 0; k < l.sends; k++) {
        Lane& a = l.send[k];
        a.gain += a.step;
        send += s[a.row] * a.gain;
    }
}

// the 3D voice's recent samples, the ear further from the sound reads them later
void PushEar(Voice& v, float x) {
    v.ear[v.ear_pos % kEarLength] = x;
    v.ear_pos++;
}
float EarAt(const Voice& v, float delay) {
    float back = std::max(delay, 0.0f);
    uint32_t whole = uint32_t(back);
    float part = back - float(whole);
    float now = v.ear[(v.ear_pos - 1 - whole) % kEarLength];
    float before = v.ear[(v.ear_pos - 2 - whole) % kEarLength];
    return now + (before - now) * part;
}

// The stream's two channels at its position, between this frame and the next. Finished packets complete on the
// way; false once it has run dry.
bool StreamFrame(Voice& v, float s[2]) {
    uint32_t f = uint32_t(v.pos);
    while (!v.packets.empty() && f >= FramesOf(v, v.packets.front().size)) {
        Packet pk = v.packets.front();
        v.packets.pop_front();
        pk.used = pk.size;
        Complete(v, pk, 0);
        v.pos -= FramesOf(v, pk.size);
        f = uint32_t(v.pos);
    }
    if (v.packets.empty()) {
        v.pos = 0;
        if (v.ending) Deactivate(v);
        return false;
    }
    Packet& pk = v.packets.front();
    float t = float(v.pos - f);
    int channels = std::min<int>(v.channels, 2);
    for (int c = 0; c < channels; c++) {
        float now = Sample(v, pk.data, f, c);
        float next = now;
        if (f + 1 < FramesOf(v, pk.size)) next = Sample(v, pk.data, f + 1, c);
        else if (v.packets.size() > 1) next = Sample(v, v.packets[1].data, 0, c);
        s[c] = now + (next - now) * t;
    }
    if (channels == 1) s[1] = s[0];  // a mono voice reads its one channel as both
    return true;
}

// a buffer's frames it plays to, or loops between; the mix holds the lock, so they stay for the block
struct Region {
    uint32_t start;
    uint32_t end;
};

Region RegionOf(const Voice& v) {
    Region at;
    at.start = v.looping ? FramesOf(v, v.loop_start) : 0;
    at.end = FramesOf(v, v.looping ? v.loop_start + v.loop_len : v.play_len);
    return at;
}

// The buffer's two channels at its position, looping or stopping at the end of its region; false once stopped.
bool BufferFrame(Voice& v, const Region& region, float s[2]) {
    uint32_t f = uint32_t(v.pos);
    uint32_t start = region.start;
    uint32_t end = region.end;
    if (f >= end) {
        if (!v.looping || end <= start) {
            v.playing = false;
            v.pos = 0;
            return false;
        }
        v.pos = start + std::fmod(v.pos - start, double(end - start));
        f = uint32_t(v.pos);
    }
    if (!v.data) return false;
    uint32_t base = v.data + v.play_start;
    // the frame after the last is the loop start, or the last again
    uint32_t next = f;
    if (f + 1 < end) next = f + 1;
    else if (v.looping) next = start;
    float t = float(v.pos - f);
    int channels = std::min<int>(v.channels, 2);
    for (int c = 0; c < channels; c++) {
        float now = Sample(v, base, f, c);
        s[c] = now + (Sample(v, base, next, c) - now) * t;
    }
    if (channels == 1) s[1] = s[0];  // a mono voice reads its one channel as both
    return true;
}

// one voice's block into the mix and the reverb send
void MixVoice(Voice& v, float* out, float* send, uint32_t frames) {
    // Explicit precomputed volume data replaces the coordinate approximation.
    Place at = v.applied_voice_data ? Place{} : Locate(v);
    Gains g = Levels(v, at);
    bool ears = at.on && v.channels == 1;
    float itd = Itd(at.azimuth, audio::IsSurround());
    if (!v.has_gain) v.itd = itd;
    float itd_step = (itd - v.itd) / float(frames);
    Gains dg = UpdateRamp(v, g, frames);
    Lanes lanes = AudibleLanes(v.gain, dg);
    Region region = RegionOf(v);
    // v18: upstream dsound.cpp:879 uses step = applied_step — SetVoiceFrequency already
    // folds rate/48000 into base_pitch, so the extra factor here squared the ratio
    // (22050 Hz voices played at 0.211x: pitch ~2.25 octaves down, "slow").
    double step = v.applied_step;
    if (!v.diag_logged) {
        v.diag_logged = true;
        LOGI("audio: voice rate=%u freq=%u pitch=%d step=%.6g", v.rate, v.freq, v.applied_pitch, step);
    }
    // the game may have rewritten sample memory since the last block: a block left behind is decoded again
    v.spare_block = -1;
    v.block_decoded_now = false;
    for (uint32_t i = 0; i < frames; i++) {
        float s[kRows];
        bool more = v.stream ? StreamFrame(v, s) : BufferFrame(v, region, s);
        if (!more) {
            if (v.trace) {
                if (v.stream) v.trace->empty += frames - i;
                else v.trace->inactive += frames - i;
            }
            // Envelope time follows the 48 kHz output clock through the silence after the voice stops.
            for (uint32_t j = i; j < frames; j++) Amplitude(v);
            break;
        }
        float amp = Amplitude(v);
        if (v.trace) {
            ++v.trace->sampled;
            // Source peak is the raw sample, before the envelope; the host mixer folds the voice
            // into the mix inside MixFrame, so contribution_peak is not populated here (stays 0).
            if (std::isfinite(s[0]) && std::isfinite(s[1]))
                v.trace->source_peak = std::max({v.trace->source_peak, std::abs(s[0]), std::abs(s[1])});
            if (std::isfinite(amp)) {
                ++v.trace->amplitude_samples;
                v.trace->amplitude_zero += amp == 0;
                v.trace->amplitude_min = std::min(v.trace->amplitude_min, amp);
                v.trace->amplitude_max = std::max(v.trace->amplitude_max, amp);
            }
            if (!std::isfinite(s[0]) || !std::isfinite(s[1]) || !std::isfinite(amp)) ++v.trace->nonfinite;
        }
        s[0] *= amp;
        s[1] *= amp;
        s[kDry] = s[0];
        if (ears) {
            v.itd += itd_step;
            PushEar(v, s[0]);
            s[kLeftEar] = EarAt(v, v.itd);
            s[kRightEar] = EarAt(v, -v.itd);
        }
        MixFrame(lanes, s, out + i * kOuts, send[i]);
        v.pos += step;
    }
    v.gain = g;
    v.itd = itd;
}

// the device clips once, after the fold to stereo sums the speakers
void Render(float* out, uint32_t frames) {
    std::memset(out, 0, frames * kOuts * sizeof(float));
    static std::vector<float> send;  // the output thread alone renders
    send.assign(frames, 0.0f);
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
        // The patch's skip: a stream that never took a packet is inactive, not just quiet;
        // this is what makes Pause(3) (noactivate) packets stay silent until Pause(0).
        if (v.paused || v.sync || (v.stream ? !v.active : !v.playing)) {
            if (trace) {
                if (v.paused) trace->paused += traced;
                else if (v.sync) trace->sync += traced;
                else trace->inactive += traced;
            }
            if (trace && trace->frames == audio::kRate * 2) FinishTrace(v, "window");
            continue;
        }
        MixVoice(v, out, send.data(), frames);
        if (trace && trace->frames == audio::kRate * 2) FinishTrace(v, "window");
    }
    g_reverb.Run(send.data(), out, frames);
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
constexpr uint32_t kWfxChannels = 2;
constexpr uint32_t kWfxRate = 4;
constexpr uint32_t kWfxBlockAlign = 12;
constexpr uint32_t kWfxBits = 14;

void ReadFormat(Voice& v, uint32_t wfx) {
    if (!wfx) return;
    v.tag = R16(wfx);
    v.channels = std::max<uint16_t>(R16(wfx + kWfxChannels), 1);
    v.rate = R32(wfx + kWfxRate);
    v.align = std::max<uint16_t>(R16(wfx + kWfxBlockAlign), 1);
    v.bits = R16(wfx + kWfxBits);
    if (v.tag != kFormatPcm && v.tag != kFormatXboxAdpcm) LOG_FIRST(8, "dsound: format tag %X not supported", v.tag);
}

// DSMIXBINS: count, then a pointer to (bin, volume) pairs of 8 bytes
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

uint32_t SetOutputBuffer(Voice& v, uint32_t output) {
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
    // The host's matrix is 3 rows x 6 outs (dry row + two ears); the dry front pair is the stereo summary.
    Gains g = Levels(v, Place{});
    LOGW("audio voice observation=%llu object=%08X phase=%s matrix=%.9g/%.9g/%.9g/%.9g volume=%d headroom=%d pitch=%d step=%.9g "
         "is3d=%u mode=%u use3d=%u applied3d=%u position=%.9g/%.9g/%.9g distance=%.9g/%.9g",
         observation, v.obj, phase, g.out[kDry][audio::FrontLeft], g.out[kDry][audio::FrontRight],
         g.out[kLeftEar][audio::FrontLeft], g.out[kRightEar][audio::FrontRight], v.volume_mb, v.headroom_mb,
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

}  // namespace sound

void audio::TraceVoice(uint32_t object, uint64_t observation, const char* phase) {
#ifndef XBE_RELEASE
    std::lock_guard<std::recursive_mutex> lock(sound::g_lock);
    static uint32_t attempts = 0;
    if (attempts == 2) return;
    sound::Voice* v = sound::Find(object);
    if (v && v->trace) return;
    ++attempts;
    if (!v) {
        LOGW("audio voice observation=%llu object=%08X phase=%s missing=1",
             static_cast<unsigned long long>(observation), object, phase ? phase : "request");
        return;
    }
    v->trace.emplace();
    v->trace->observation = observation;
    sound::TraceState(*v, phase ? phase : "request");
#endif
}
