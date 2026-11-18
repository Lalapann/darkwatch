// the settings file beside the exe
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <fstream>
#include <sstream>

#include <toml++/toml.hpp>

#include "app/app.h"
#include "core/log.h"

namespace app {

namespace {

const char* kModes[] = {"fullscreen", "borderless", "windowed"};
const char* kAspects[] = {"auto", "16:9", "4:3", "21:9", "32:9", "16:10"};
std::mutex g_settings_lock, g_save_lock;
std::mutex g_output_lock;
Mode g_desktop{};

std::filesystem::path File() { return ExeDir() / kGame.settings; }

}  // namespace

Settings& Get() {
    static Settings s;
    return s;
}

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

Settings Snapshot() {
    std::lock_guard lock(g_settings_lock);
    return Get();
}

void Apply(const Settings& settings) {
    Settings next = Normalize(settings);
    std::lock_guard lock(g_settings_lock);
    Get() = std::move(next);
}

void Load() {
    Settings s = Normalize(Snapshot());
    toml::table t;
    try {
        t = toml::parse_file(File().string());
    } catch (...) {
        // Title defaults still need to reach the input adapter on a first run.
    }
    std::string mode = t["display_mode"].value_or(std::string(kModes[uint32_t(s.display_mode)]));
    for (uint32_t i = 0; i < 3; i++)
        if (mode == kModes[i]) s.display_mode = DisplayMode(i);
    std::string aspect = t["aspect_ratio"].value_or(std::string(kAspects[uint32_t(s.aspect_ratio)]));
    for (uint32_t i = 0; i < 6; i++)
        if (aspect == kAspects[i]) s.aspect_ratio = AspectRatio(i);
    s.width = t["width"].value_or(s.width);
    s.height = t["height"].value_or(s.height);
    s.render_percent = t["render_percent"].value_or(s.render_percent);
    s.fps_cap = t["fps_cap"].value_or(s.fps_cap);
    s.vsync = t["vsync"].value_or(s.vsync);
    s.msaa_samples = t["msaa_samples"].value_or(s.msaa_samples);
    s.aniso = t["anisotropic_filtering"].value_or(s.aniso);
    s.ambient_occlusion = t["ambient_occlusion"].is_boolean() && t["ambient_occlusion"].value_or(false);
    if (auto value = t["brightness"].is_integer() ? t["brightness"].value<int64_t>() : std::nullopt)
        s.brightness_percent = uint32_t(std::clamp(*value, int64_t(50), int64_t(150)));
    s.join_ip = t["join_ip"].value_or(s.join_ip);
    Apply(s);
    for (const Option& o : kGame.options) {
        if (o.flag) *o.flag = t[o.key].value_or(*o.flag);
        else *o.value = t[o.key].value_or(*o.value);
    }
    if (kGame.load) kGame.load(&t);
    Apply(Snapshot());
}

namespace {

toml::table Table() {
    const Settings s = Normalize(Snapshot());
    toml::table t{{"display_mode", kModes[uint32_t(s.display_mode)]},
                  {"aspect_ratio", kAspects[uint32_t(s.aspect_ratio)]},
                  {"width", int64_t(s.width)},
                  {"height", int64_t(s.height)},
                  {"render_percent", int64_t(s.render_percent)},
                  {"fps_cap", int64_t(s.fps_cap)},
                  {"vsync", s.vsync},
                  {"msaa_samples", int64_t(s.msaa_samples)},
                  {"anisotropic_filtering", int64_t(s.aniso)},
                  {"ambient_occlusion", s.ambient_occlusion},
                  {"brightness", int64_t(s.brightness_percent)},
                  {"join_ip", s.join_ip}};
    for (const Option& o : kGame.options) {
        if (o.flag) t.insert(o.key, *o.flag);
        else t.insert(o.key, int64_t(*o.value));
    }
    if (kGame.save) kGame.save(&t);
    return t;
}

}  // namespace

bool Save() {
    std::lock_guard lock(g_save_lock);
    auto file = File(), temp = file;
    temp += L".tmp." + std::to_wstring(GetCurrentProcessId());
    bool saved = false;
    try {
        std::ofstream f(temp, std::ios::binary | std::ios::trunc);
        f << Table() << "\n";
        f.flush();
        bool written = bool(f);
        f.close();
        saved = written && bool(f) && MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    } catch (...) {
        saved = false;
    }
    if (!saved) LOGW("settings: could not save; previous file retained");
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
    return saved;
}

void LogSettings() {
    if (!logx::kVerbose && !logx::SessionEnabled()) return;
    std::ostringstream text;
    text << Table();
    std::istringstream lines(text.str());
    LOGR("Settings:");
    for (std::string line; std::getline(lines, line);)
        if (!line.empty()) LOGR("  %s", line.c_str());
}

Mode Desktop() {
    std::lock_guard guard(g_output_lock);
    if (g_desktop.width && g_desktop.height) return g_desktop;
    HMONITOR mon = MonitorFromWindow(static_cast<HWND>(Window()), MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (GetMonitorInfoW(mon, &mi) && EnumDisplaySettingsW(mi.szDevice, ENUM_REGISTRY_SETTINGS, &dm))
        return g_desktop = {dm.dmPelsWidth, dm.dmPelsHeight};
    return g_desktop = {uint32_t(GetSystemMetrics(SM_CXSCREEN)), uint32_t(GetSystemMetrics(SM_CYSCREEN))};
}

void InvalidateOutput() {
    std::lock_guard guard(g_output_lock);
    g_desktop = {};
}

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

Mode Output() { return OutputOf(Snapshot()); }

float RenderAspect(const Settings& settings) {
    const Settings s = Normalize(settings);
    // Fixed ratios do not depend on the monitor, even in borderless mode.
    const Mode output = s.aspect_ratio == AspectRatio::Auto ? OutputOf(s) : Mode{};
    const Mode aspect = AspectOf(s, output);
    return float(aspect.width) / float(aspect.height);
}

float RenderAspect() { return RenderAspect(Snapshot()); }

bool Widescreen() { return RenderAspect() > 4.0f / 3.0f; }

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

float RenderScale(uint32_t guest_height) {
    return guest_height ? std::max(float(RenderSize().height) / guest_height, 0.1f) : 1.0f;
}

}  // namespace app
