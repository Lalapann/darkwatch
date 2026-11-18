#pragma once
#include <cstdint>
#include <array>
#include <filesystem>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace input {
struct Pad;
}

// the host side: window, settings
namespace app {

enum class DisplayMode : uint32_t { Fullscreen, Borderless, Windowed };
enum class AspectRatio : uint32_t { Auto, Wide16x9, Standard4x3, Ultra21x9, Super32x9, Wide16x10 };

struct Settings {
    DisplayMode display_mode = DisplayMode::Borderless;
    AspectRatio aspect_ratio = AspectRatio::Auto;
    uint32_t width = 0, height = 0;  // 0 is the desktop mode
    uint32_t render_percent = 100;   // of the aspect-fitted output dimensions
    uint32_t fps_cap = 60;           // 0 unlimited
    bool vsync = true;
    uint32_t msaa_samples = 1;      // 1 off, 2 or 4 samples; backend checks hardware support
    uint32_t aniso = 0;              // 0 as the game asks
    bool ambient_occlusion = false;
    uint32_t brightness_percent = 100;
    std::string join_ip;                   // co-op: a host past the LAN the system link search also asks
};

Settings& Get();  // startup customization only; live callers use Snapshot/Apply
Settings Snapshot();
Settings Normalize(Settings settings);
void Apply(const Settings& settings);
void Load();
bool Save();  // atomically replaces the file; failure preserves the previous file
void LogSettings();  // every setting, as the settings file has them
void LogSystem();    // the machine and the settings, at a run's start
void ApplyDisplay();  // any thread
struct Mode {
    uint32_t width, height;
};
Mode Desktop();
Mode Output();
void InvalidateOutput();  // window/display changes invalidate the cached desktop mode
float RenderAspect(const Settings& settings);
float RenderAspect();  // effective full-frame ratio, independent of render percentage
Mode RenderSize(const Settings& settings);  // normalized draft or current settings; aspect fit, then render percent
Mode RenderSize();
float RenderScale(uint32_t guest_height);
// The Xbox flag remains binary; projection and presentation use RenderAspect.
bool Widescreen();

std::filesystem::path ExeDir();
// the game in assets (game_files.cpp): its folder and this executable's xbe, from the extracted files or a disc
// image (.iso), which it mounts as D:; false after telling the player what is missing
struct GameFiles {
    std::filesystem::path dir;
    std::vector<uint8_t> xbe;
};
bool FindGame(GameFiles& game);
int Instance();  // --instance N on the command line, 0 without: a second copy on this PC for system link tests
void* Window();  // HWND
bool PreparingShaders();  // isolated setup process; never enables display or input
[[noreturn]] void FinishPreparation(int code);
void SetMenuPointer(bool enabled);  // title UI: free pointer without blocking original keyboard/controller input
// boot splash: GameInfo::splash .bmp or .png beside the exe, up before the game window
bool OpenSplash();        // window thread, at launch; false without one, and the game window opens at once
void SplashFirstFrame();  // the game's first Swap: waits out the splash's minimum, then opens the game window
void CloseSplash();       // window thread
void OpenGameWindow(bool apply = true);  // any thread but the window thread's; returns once the window is up
// relaunched: the previous instance keeps its window up until this one has shown its first frames (handover.cpp)
bool StartHandover();   // window thread, at launch; true: the game window starts hidden
bool HandingOver();
void FinishHandover();  // any thread but the window thread's: opens the game window, lets the old instance go

// held around ImGui: the window thread's messages and the renderer's frame
std::recursive_mutex& UiLock();

// what the game repo defines once
struct Option {  // a setting in the settings file, flag or value
    const char* key;
    bool* flag;
    uint32_t* value;
};
struct GameInfo {
    const wchar_t* title;        // window and splash
    const wchar_t* short_title;  // message boxes
    const wchar_t* name;         // window classes, crash dumps, handover event
    const char* log;             // log prefix
    const char* settings;        // settings file beside the exe
    const wchar_t* splash;       // .bmp or .png beside the exe
    const wchar_t* missing;      // message when neither the game files nor a disc image are found
    std::vector<std::pair<const char*, const char*>> images;  // xbe file name, executable name
    std::vector<Option> options;
    // the settings file's toml::table, for what options cannot hold
    void (*load)(const void* table);
    void (*save)(void* table);
    void (*init)();                // after the settings load, before the window and boot
    void (*loaded)();              // image in memory, before its entry runs
    void (*window)(void* hwnd);    // the game window is up, before boot
    // window thread, each message after ImGui's; true returns result instead of the host's handling
    bool (*message)(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result);
    void (*ui)(double fps);        // each frame inside the ImGui frame, UiLock held
    void (*pad)(int port, input::Pad& pad);  // a polled pad before the game gets it
    void (*rumble)(int port, uint16_t& left, uint16_t& right);
    // --prepare-shaders only: 0 ready, 1 needs isolated boot, -1 failed. Emits setup progress to stdout.
    int (*prepare)() = nullptr;
    bool (*scene_blur)() = nullptr; // Optional presentation-only overlay background effect.
    std::array<float,4> (*scene_blur_bounds)() = nullptr;
};
extern const GameInfo kGame;

// sleeps out the rest of the frame for the fps cap
void Pace();

}  // namespace app
