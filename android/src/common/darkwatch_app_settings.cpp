// app:: settings glue for Android: the functions the SDK's runtime/app/settings.cpp and main.cpp
// provide on Windows, which the Android host's native/main.cpp does NOT define (it only defines
// Get/Load/Save/LogSettings/Desktop/Output/Widescreen/RenderScale/ApplyDisplay/ExeDir).
// The hooks (graphics.cpp's menu, shader_preparation.cpp) call Snapshot/Normalize/Apply/
// RenderAspect/RenderSize/InvalidateOutput and PreparingShaders/FinishPreparation/SetMenuPointer;
// without these definitions libmain.so would not link. Behaviour is the SDK's, adapted:
// - no settings mutex: the host's Get() has none either;
// - InvalidateOutput is a no-op: the host's Desktop() reads the live screen mode every call;
// - FinishPreparation ends the process the way the SDK's does (flush, then exit) instead of
//   posting to a Windows message pump;
// - PreparingShaders is a flag the integration side sets (darkwatch::SetPreparingShaders) when
//   the run is the isolated shader-preparation run; false in a normal game run.
#include <algorithm>
#include <atomic>
#include <cstdlib>

#include "app/app.h"
#include "core/input.h"
#include "core/log.h"

namespace app {

// File-static so darkwatch::SetPreparingShaders (same translation unit) can reach it.
static std::atomic<bool> g_preparing{false};

namespace {
Mode OutputOf(const Settings& s) {
    if (s.display_mode != DisplayMode::Borderless && s.width && s.height) return {s.width, s.height};
    return Desktop();
}
Mode AspectOf(const Settings& s, Mode output) {
    switch (s.aspect_ratio) {
    case AspectRatio::Standard4x3: return {4, 3};
    case AspectRatio::Wide16x9: return {16, 9};
    case AspectRatio::Ultra21x9: return {21, 9};
    case AspectRatio::Super32x9: return {32, 9};
    case AspectRatio::Wide16x10: return {16, 10};
    default:
        // Use the display's native shape, including 16:10. Narrow displays keep
        // the original 4:3 fallback; explicitly selected ratios remain fixed.
        if (output.height && uint64_t(output.width) * 3 >= uint64_t(output.height) * 4) return output;
        return {4, 3};
    }
}
}  // namespace

Settings Normalize(Settings s) {
    if (uint32_t(s.display_mode) >= 3) s.display_mode = DisplayMode::Borderless;
    if (uint32_t(s.aspect_ratio) >= 6) s.aspect_ratio = AspectRatio::Auto;
    // Keep a valid pair, or use the desktop; at 200% these explicit sizes fit the GPU's 16384 limit.
    if (s.width < 320 || s.height < 240 || s.width > 8192 || s.height > 8192) s.width = s.height = 0;
    s.render_percent = std::clamp(s.render_percent, 25u, 200u);
    s.brightness_percent = std::clamp(s.brightness_percent, 50u, 150u);
    s.fps_cap = std::min(s.fps_cap, 1000u);
    if (s.msaa_samples != 1 && s.msaa_samples != 2 && s.msaa_samples != 4) s.msaa_samples = 1;
    if (s.aniso != 0 && s.aniso != 1 && s.aniso != 2 && s.aniso != 4 && s.aniso != 8 && s.aniso != 16) s.aniso = 0;
    return s;
}

Settings Snapshot() { return Get(); }

void Apply(const Settings& settings) { Get() = Normalize(settings); }

void InvalidateOutput() {
    // No cached desktop mode on Android: native/main.cpp's Desktop() reads ScreenMode() live.
}

float RenderAspect(const Settings& settings) {
    const Settings s = Normalize(settings);
    // Fixed ratios do not depend on the monitor, even in borderless mode.
    const Mode output = s.aspect_ratio == AspectRatio::Auto ? OutputOf(s) : Mode{};
    const Mode aspect = AspectOf(s, output);
    return float(aspect.width) / float(aspect.height);
}

float RenderAspect() { return RenderAspect(Snapshot()); }

Mode RenderSize(const Settings& settings) {
    Settings s = Normalize(settings);
    Mode size = OutputOf(s);
    const Mode aspect = AspectOf(s, size);
    const uint32_t numerator = aspect.width, denominator = aspect.height;
    if (uint64_t(size.width) * denominator > uint64_t(size.height) * numerator)
        size.width = uint32_t(uint64_t(size.height) * numerator / denominator);
    else
        size.height = uint32_t(uint64_t(size.width) * denominator / numerator);
    uint64_t w = std::max<uint64_t>(1, uint64_t(size.width) * s.render_percent / 100);
    uint64_t h = std::max<uint64_t>(1, uint64_t(size.height) * s.render_percent / 100);
    // Desktop modes are not constrained by the explicit-resolution validator.
    if (std::max(w, h) > 16384) {
        uint64_t largest = std::max(w, h);
        w = std::max<uint64_t>(1, w * 16384 / largest);
        h = std::max<uint64_t>(1, h * 16384 / largest);
    }
    return {uint32_t(w), uint32_t(h)};
}

Mode RenderSize() { return RenderSize(Snapshot()); }

bool PreparingShaders() { return g_preparing.load(); }

[[noreturn]] void FinishPreparation(int code) {
    logx::Flush();
    std::exit(code);
}

void SetMenuPointer(bool enabled) {
    input::SetMenuMode(enabled);
}

}  // namespace app

namespace darkwatch {
// The isolated shader-preparation run sets this before calling darkwatch::PrepareShaders();
// the integration side (launcher/intent) owns when that run happens.
void SetPreparingShaders(bool preparing) { app::g_preparing.store(preparing); }
}  // namespace darkwatch
