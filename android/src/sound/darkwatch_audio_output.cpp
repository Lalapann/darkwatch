// audio:: output-mode glue for Android: the functions audio/audio.h declares and only the SDK's
// xdk/dsound.cpp defines (excluded from this build). Ported verbatim from dsound.cpp: the mode is
// a process atomic, 7.1 degrades to 5.1 below 8 channels and to stereo below 6, SetOutputChannels
// accepts 6 or 8 and anything else means stereo (2).
// SampleCounter and TraceVoice are NOT here: they live with the mixer (src/sound/mixer.cpp), where
// Render counts the processed frames and Voice carries the trace state.
// Note for the integration side: native/audio.cpp's StartOutput should call SetOutputChannels with
// the device's real channel count (2 on a phone); until then OutputChannels stays 2 and the active
// output is stereo, which matches the host's current 5.1-folded-to-stereo output.
#include <atomic>

#include "audio/audio.h"

namespace audio {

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

}  // namespace audio
