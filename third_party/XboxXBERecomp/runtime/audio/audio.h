#pragma once
#include <cstdint>
#include <functional>

namespace audio {

constexpr uint32_t kRate = 48000;

// Process-scoped completed mixer frames, including silence; wraps at 32 bits, never advances on reads.
uint32_t SampleCounter();

// Read-only, bounded diagnostics for a caller-confirmed voice. At most two watches per process.
void TraceVoice(uint32_t object, uint64_t observation, const char* phase = "post-start");

// Stereo is the default. Surround preserves authored 5.1 bins; 7.1 additionally
// distributes spatial rear sends between side/back speakers using native direction.
enum class SoundOutput { Stereo, Surround51, Surround71 };
void SetSoundOutput(SoundOutput mode);
SoundOutput GetSoundOutput();
SoundOutput ActiveSoundOutput();
void SetSurroundEnabled(bool enabled);
bool SurroundEnabled();
bool SurroundAvailable();

// The output worker fixes the frame width before its first render call.
uint32_t OutputChannels();
void SetOutputChannels(uint32_t channels);

// The platform output pulls interleaved float frames with OutputChannels() samples.
void StartOutput(std::function<void(float* out, uint32_t frames)> render);

}  // namespace audio
