// mixer output through XAudio2
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmreg.h>
#include <xaudio2.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

#include "audio/audio.h"
#include "core/log.h"

namespace audio {

static void LogOutputDevice(IXAudio2MasteringVoice* master) {
    XAUDIO2_VOICE_DETAILS details{};
    master->GetVoiceDetails(&details);
    LOGI("audio: mastering channels=%u rate=%u mixer_rate=%u", details.InputChannels, details.InputSampleRate, kRate);
    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IPropertyStore* properties = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator))) &&
        SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) &&
        SUCCEEDED(device->OpenPropertyStore(STGM_READ, &properties))) {
        PROPVARIANT name{};
        if (SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &name)) && name.vt == VT_LPWSTR)
            LOGI("audio: default output device=%ls", name.pwszVal);
        PropVariantClear(&name);
    }
    if (properties) properties->Release();
    if (device) device->Release();
    if (enumerator) enumerator->Release();
}

void StartOutput(std::function<void(float*, uint32_t)> render) {
    std::thread([render] {
        HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IXAudio2* xa = nullptr;
        IXAudio2MasteringVoice* master = nullptr;
        IXAudio2SourceVoice* voice = nullptr;
        auto stop = [&] {
            SetOutputChannels(2);
            if (voice) voice->DestroyVoice();  // release queued buffer references before their storage
            if (master) master->DestroyVoice();
            if (xa) xa->Release();
            if (SUCCEEDED(com)) CoUninitialize();
        };
        if (FAILED(XAudio2Create(&xa, 0, XAUDIO2_DEFAULT_PROCESSOR)) || FAILED(xa->CreateMasteringVoice(&master))) {
            LOGE("audio: XAudio2 unavailable; processed=%u submitted=0 played=0, clock stopped", SampleCounter());
            stop();
            return;
        }
        DWORD mask = 0;
        const bool surround = SUCCEEDED(master->GetChannelMask(&mask)) && (mask & 0xF) == 0xF &&
                              ((mask & 0x30) == 0x30 || (mask & 0x600) == 0x600);
        // Keep side and back speakers distinct on a full 7.1 surround layout.
        // Legacy 7.1 wide (0xFF) has extra front speakers instead and stays 5.1.
        uint32_t channels = surround ? ((mask & 0x63F) == 0x63F ? 8 : 6) : 2;
        const bool diagnostics = logx::SessionEnabled();
        if (diagnostics) LogOutputDevice(master);
        auto create = [&] {
            WAVEFORMATEXTENSIBLE wf{};
            wf.Format.wFormatTag = channels > 2 ? WAVE_FORMAT_EXTENSIBLE : WAVE_FORMAT_IEEE_FLOAT;
            wf.Format.nChannels = WORD(channels);
            wf.Format.nSamplesPerSec = kRate;
            wf.Format.wBitsPerSample = 32;
            wf.Format.nBlockAlign = WORD(channels * sizeof(float));
            wf.Format.nAvgBytesPerSec = kRate * wf.Format.nBlockAlign;
            if (channels > 2) {
                wf.Format.cbSize = 22;
                wf.Samples.wValidBitsPerSample = 32;
                // FL, FR, centre, LFE, back left/right, then (7.1) side left/right.
                wf.dwChannelMask = channels == 8 ? 0x63F : 0x3F;
                wf.SubFormat = {WAVE_FORMAT_IEEE_FLOAT, 0, 0x0010, {0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71}};
            }
            return xa->CreateSourceVoice(&voice, &wf.Format);
        };
        HRESULT hr = create();
        while (FAILED(hr) && channels > 2) {
            channels = channels == 8 ? 6 : 2;
            hr = create();
        }
        if (FAILED(hr)) {
            LOGE("audio: Source voice unavailable; processed=%u submitted=0 played=0, clock stopped", SampleCounter());
            stop();
            return;
        }
        // Keep the frame width fixed while Stereo/5.1/7.1 changes the mixer routing live.
        SetOutputChannels(channels);
        hr = voice->Start();
        if (FAILED(hr)) {
            LOGE("audio: Start failed %08X; processed=%u submitted=0 played=0, clock stopped", unsigned(hr), SampleCounter());
            stop();
            return;
        }
        constexpr uint32_t kFrames = kRate / 100;
        // Adaptive queue (pin 99078b1): a starved voice crackles, queue one buffer more each time, up to 10.
        constexpr uint32_t kMinQueued = 3;
        constexpr uint32_t kMaxQueued = 10;
        // one slot more than can be queued, so the one rendered is never one XAudio2 still reads
        constexpr uint32_t kSlots = kMaxQueued + 1;
        std::vector<float> bufs(kSlots * kFrames * channels);
        uint32_t depth = kMinQueued;
        uint64_t submitted = 0;
        using Clock = std::chrono::steady_clock;
        auto last_render = Clock::time_point{}, report_at = Clock::now();
        double max_gap_ms = 0, max_render_ms = 0;
        float peak = 0;
        uint64_t clipped = 0, empty_queues = 0;
        uint32_t min_queue = kSlots;
        for (uint32_t n = 0;;) {
            XAUDIO2_VOICE_STATE st{};
            voice->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            // a starved voice crackles: queue one buffer more each time, up to kMaxQueued
            if (n && !st.BuffersQueued && depth < kMaxQueued) {
                depth++;
                LOGI("audio: output starved, queueing %u ms", depth * 10);
            }
            if (st.BuffersQueued >= depth) {
                Sleep(2);
                continue;
            }
            float* b = &bufs[(n % kSlots) * kFrames * channels];
            auto begin = diagnostics ? Clock::now() : Clock::time_point{};
            if (diagnostics) {
                if (last_render != Clock::time_point{}) max_gap_ms = std::max(max_gap_ms, std::chrono::duration<double, std::milli>(begin - last_render).count());
                last_render = begin;
                min_queue = std::min(min_queue, st.BuffersQueued);
                if (n > 3 && !st.BuffersQueued) ++empty_queues;
            }
            render(b, kFrames);
            if (diagnostics) {
                max_render_ms = std::max(max_render_ms, std::chrono::duration<double, std::milli>(Clock::now() - begin).count());
                for (uint32_t i = 0; i < kFrames * channels; ++i) {
                    peak = std::max(peak, std::abs(b[i]));
                    if (std::abs(b[i]) >= 1.f) ++clipped;
                }
            }
            XAUDIO2_BUFFER xb{};
            xb.AudioBytes = kFrames * channels * sizeof(float);
            xb.pAudioData = reinterpret_cast<const BYTE*>(b);
            hr = voice->SubmitSourceBuffer(&xb);
            if (FAILED(hr)) {
                voice->GetState(&st, 0);
                LOGE("audio: Submit failed %08X; processed=%u submitted=%llu played=%llu, clock stopped",
                     unsigned(hr), SampleCounter(), (unsigned long long)submitted, (unsigned long long)st.SamplesPlayed);
                stop();
                return;
            }
            submitted += kFrames;
            if (diagnostics && Clock::now() - report_at >= std::chrono::seconds(1)) {
                XAUDIO2_PERFORMANCE_DATA perf{};
                xa->GetPerformanceData(&perf);
                voice->GetState(&st, 0);
                LOGI("audio session: processed=%u submitted=%llu played=%llu queued=%u min_queue=%u empty_queues=%llu glitches=%u max_gap_ms=%.3f max_render_ms=%.3f peak=%.6f samples_at_limit=%llu channels=%u mask=%08X requested=%u active=%u",
                     SampleCounter(), (unsigned long long)submitted, (unsigned long long)st.SamplesPlayed, st.BuffersQueued, min_queue,
                     (unsigned long long)empty_queues, perf.GlitchesSinceEngineStarted, max_gap_ms, max_render_ms, peak,
                     (unsigned long long)clipped, channels, unsigned(mask), unsigned(GetSoundOutput()), unsigned(ActiveSoundOutput()));
                report_at = Clock::now();max_gap_ms = max_render_ms = 0;peak = 0;clipped = 0;min_queue = kSlots;
            }
#ifndef XBE_RELEASE
            if (n < 3) {
                voice->GetState(&st, 0);
                LOGI("audio: processed=%u submitted=%llu played=%llu queued=%u channels=%u master_mask=%08X (processed counter wraps at 32 bits)",
                     SampleCounter(), (unsigned long long)submitted, (unsigned long long)st.SamplesPlayed, st.BuffersQueued,
                     channels, unsigned(mask));
            }
#endif
            n++;  // only a submitted buffer takes a slot, XAudio2 still reads the queued ones
        }
    }).detach();
}

}  // namespace audio
