// DirectSound (XDK 5849) on a host software mixer. Buffers and streams are read from guest memory as they play.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

#include "audio/output.h"
#include "sound/reverb.h"
#include "xdk/hle.h"

namespace sound {
using namespace kernel;

// WAVEFORMATEX tags the mixer reads
constexpr uint16_t kFormatPcm = 1;
constexpr uint16_t kFormatXboxAdpcm = 0x69;
// an Xbox ADPCM block holds 64 played frames in 36 bytes per channel
constexpr uint32_t kAdpcmFrames = 64;
constexpr uint32_t kAdpcmBlockBytes = 36;

// XMEDIAPACKET as the title queued it
struct Packet {
    uint32_t data;
    uint32_t size;
    uint32_t completed_ptr;
    uint32_t status_ptr;
    uint32_t context;
    uint32_t used = 0;
};

constexpr uint32_t kEarLength = 64;  // past the longest interaural delay, 31 samples
// a voice's levels: rows are its channels, or for a mono 3D voice the two ears and the voice itself
constexpr uint32_t kRows = 3;
constexpr uint32_t kLeftEar = 0;
constexpr uint32_t kRightEar = 1;
constexpr uint32_t kDry = 2;
constexpr uint32_t kOuts = audio::kChannels;  // the speakers, in audio::Speaker order

// levels of a voice's rows on the host outputs
struct Gains {
    float out[kRows][kOuts] = {};
    float send[kRows] = {};  // into the reverb
};

struct Voice {
    uint32_t obj = 0;
    bool stream = false;
    int refs = 1;
    // format
    uint16_t tag = kFormatPcm;
    uint16_t channels = 1;
    uint16_t bits = 16;
    uint16_t align = 2;
    uint32_t rate = 48000;
    // buffer
    // play region in bytes from data, loop region in bytes from the play region
    uint32_t data = 0;
    uint32_t bytes = 0;
    uint32_t loop_start = 0;
    uint32_t loop_len = 0;
    uint32_t play_start = 0;
    uint32_t play_len = 0;
    uint32_t owned = 0;  // the buffer's own memory, made with it: freed by SetBufferData and Release
    bool playing = false;
    bool looping = false;
    bool paused = false;
    // stream: took a packet since it went quiet, quiet again once they run out
    bool active = false;
    bool ending = false;
    bool sync = false;  // held until IDirectSound_SynchPlayback
    double pos = 0;  // frames
    uint32_t freq = 0;
    // stream
    uint32_t max_packets = 1;
    uint32_t callback = 0;
    uint32_t context = 0;
    std::deque<Packet> packets;
    // levels: millibels, as the XDK stores them; the applied gains are cached below
    uint32_t creation_flags = 0;
    int32_t volume_mb = 0;
    int32_t headroom_mb = 0;
    // XDK private 0x38-byte precomputed 3D data. Use changes requested state only;
    // the consumers below cache the values actually applied to the voice.
    std::optional<std::array<uint32_t, 14>> voice_data;
    bool use_voice_data = false;
    bool voice_data_volume_set = false;
    bool applied_voice_data = false;
    std::array<uint32_t, 32> applied_attenuation = {};
    std::array<float, 32> applied_gain = [] {
        std::array<float, 32> gain;
        gain.fill(1.0f);
        return gain;
    }();
    int32_t base_pitch = 0;
    int32_t applied_pitch = 0;
    double applied_step = 1.0;
    bool diag_logged = false;  // v18: one "audio: voice ..." line at the voice's first render
    // Requested LFO fields: delay enabled, delay, delta, scales at descriptor C/10/14.
    std::array<std::array<uint32_t, 6>, 2> requested_lfo = {};
    std::array<std::array<uint32_t, 10>, 2> envelope = {};
    uint8_t amplitude_phase = 0;
    uint8_t amplitude_frame = 0;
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
    bool noactivate = false;  // stream Pause(3): queue packets without starting until Pause(0)
    // shortcut: Allocation persists until Release; add the original release-flag/task paths before lifecycle fidelity claims.
    bool voice_allocated = false;  // Stop/Flush do not synchronously release the hardware voice
    uint8_t nbins = 0;
    uint8_t bin[8] = {};
    int32_t bin_mb[32] = {};  // by mix bin
    std::vector<float> curve;  // rolloff
    bool is3d = false;
    uint32_t mode = 0;  // DS3DMODE: 1 head relative, 2 disabled
    float p[3] = {};
    float min_dist = 1;
    float max_dist = 1e9f;
    Gains gain;  // the last block's levels, the next block ramps from them
    bool has_gain = false;
    // a mono 3D voice's interaural delay in samples and its recent samples
    float itd = 0;
    float ear[kEarLength] = {};
    uint32_t ear_pos = 0;
    // ADPCM block cache: the block read last, and the block read before it when this mix block decoded that one
    int64_t block = -1;
    int64_t spare_block = -1;
    bool block_decoded_now = false;  // this mix block decoded block
    uint8_t slot = 0;                // decoded[slot] holds block
    int16_t decoded[2][65 * 8];
    // Read-only, bounded diagnostics for a caller-confirmed voice (audio::TraceVoice).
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

// a 3D voice as the library's 3D pass sees it
struct Place {
    bool on = false;
    float att = 1;
    float azimuth = 0;
    float front = 1;  // crosstalk front pair
    float back = 0;   // crosstalk back pair, silent on a stereo console
};

struct Done {
    uint32_t voice;
    uint32_t callback;
    uint32_t context;
    uint32_t packet_context;
    uint32_t status;
};

inline std::recursive_mutex g_lock;
inline std::map<uint32_t, Voice> g_voices;
inline float g_listener[3] = {};
inline float g_front[3] = {0, 0, 1};
inline float g_top[3] = {0, 1, 0};
// Completed packets' callbacks, run as the XDK runs them: in DirectSoundDoWork on the title's thread, so they never
// overlap the title's own stream code. A stream flushed or released runs its own at once, before it is gone.
inline std::deque<Done> g_done;
inline std::condition_variable_any g_done_cv;
inline std::atomic<int64_t> g_pumped{0};          // the last DirectSoundDoWork, steady ms
inline bool g_started = false;
inline uint32_t g_ds = 0;
inline bool g_headphones = false;  // IDirectSound_EnableHeadphones
// BkXboxFx.bin's reverb (effect 16) reads its input from mix bin 11 alone
constexpr uint32_t kSends = 1u << 11;
// IDirectSound_SetMixBinHeadroom, a step halves the bin
inline uint8_t g_bin_headroom[32] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                                     1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0};

inline uint32_t FramesOf(const Voice& v, uint32_t bytes) {
    if (v.tag == kFormatXboxAdpcm) return bytes / (kAdpcmBlockBytes * v.channels) * kAdpcmFrames;
    return bytes / std::max<uint32_t>(v.align, 1);
}
inline uint32_t BytesOf(const Voice& v, uint32_t frames) {
    if (v.tag == kFormatXboxAdpcm) return frames / kAdpcmFrames * kAdpcmBlockBytes * v.channels;
    return frames * v.align;
}

constexpr uint32_t kErrorFail = 0x80004005u;  // E_FAIL

// a stream goes quiet: the synch hold ends, a started one loses its pause as well
inline void Deactivate(Voice& v) {
    v.sync = false;
    if (v.active) v.active = v.paused = v.ending = v.noactivate = false;
}

inline Voice* Find(uint32_t obj) {
    auto it = g_voices.find(obj);
    return it == g_voices.end() ? nullptr : &it->second;
}

inline float F32(uint32_t v) {
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

void Start();
void Complete(Voice& v, Packet& pk, uint32_t status);
void Run(X86Context& ctx, const std::vector<Done>& done);
int64_t NowMs();
void ReadFormat(Voice& v, uint32_t wfx);
void SetBins(Voice& v, uint32_t mixbins);
void SetBinVolumes(Voice& v, uint32_t mixbins);
int32_t DefaultHeadroom(uint32_t flags);

// Darkwatch voice model (port of the patch's dsound.cpp): precomputed 3D attenuation, pitch, envelopes,
// voice-data routing and the trace that audio::TraceVoice watches. The host mixer keeps its own stereo/HRTF
// Levels() and Render(); these functions only feed it the applied gains, pitch step and envelope.
int32_t VoiceDataAttenuation(const Voice& v, uint32_t bin);
uint32_t MillibelAttenuation(uint32_t total);
uint32_t VoiceAttenuation(const Voice& v, uint32_t bin);
float AttenuationGain(uint32_t attenuation);
void ApplyVoiceGains(Voice& v);
void ApplyVoicePitch(Voice& v);
void SetVoicePitch(Voice& v, uint32_t pitch);
bool SoundSpan(uint32_t address, uint32_t size);
uint32_t SetLfo(Voice& v, uint32_t descriptor);
uint32_t SetEnvelope(Voice& v, uint32_t descriptor);
void StartAmplitude(Voice& v);
float Amplitude(Voice& v);
uint32_t GetVoiceProperties(const Voice& v, uint32_t output);
void SetVoiceFrequency(Voice& v, uint32_t frequency, X86Context& ctx);
void WarnVoiceProcessing(const Voice& v, uint32_t mask);
std::array<float, 2> RearSpread(float azimuth, float elevation);
uint32_t SetVoiceData(Voice& v, uint32_t data);
uint32_t UseVoiceData(Voice& v, uint32_t use);
uint32_t SetVoiceFilter(Voice& v, uint32_t descriptor);
void ActivateVoice(Voice& v);
float SpeakerGain(const Voice& v, uint32_t bin);
void InitVoice(Voice& v, uint32_t flags, X86Context& ctx);
uint32_t ReleaseBuffer(Voice& v);
uint32_t SetOutputBuffer(Voice& v, uint32_t output);
void TraceState(Voice& v, const char* phase);
void FinishTrace(Voice& v, const char* reason);

}  // namespace sound
