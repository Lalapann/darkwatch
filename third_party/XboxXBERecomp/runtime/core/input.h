#pragma once
#include <array>
#include <cstdint>

namespace input {

// the console controller's report, analog buttons are 0-255
struct Pad {
    bool connected = false;
    uint16_t buttons = 0;  // dpad up/down/left/right, start, back, left thumb, right thumb
    uint8_t analog[8] = {};  // A B X Y black white left trigger right trigger
    int16_t lx = 0, ly = 0, rx = 0, ry = 0;
    uint16_t physical_buttons = 0; // Filtered physical buttons for title-only gameplay actions; never PC keys.
};

// Stable report order: digital bits, analog bytes, then left-stick directions.
enum class PcAction : uint8_t {
    DpadUp, DpadDown, DpadLeft, DpadRight, Start, Back, LeftThumb, RightThumb,
    A, B, X, Y, Black, White, LeftTrigger, RightTrigger,
    MoveForward, MoveBackward, MoveLeft, MoveRight, NextWeapon, PreviousWeapon, Walk, SwapShoulder, CycleCamera, Count
};
constexpr uint32_t kMouseWheel = 0x100;  // Legacy binding: either vertical wheel direction.
constexpr uint32_t kMouseWheelUp = 0x101, kMouseWheelDown = 0x102;
bool BindingKeysOverlap(uint32_t a, uint32_t b);
bool PcActionDown(PcAction action); // Immutable current gameplay frame; false in menus/unfocused.
bool PcKeyDown(uint32_t key); // The same gameplay snapshot, for optional title-owned gestures.
struct PcBinding { uint32_t keys[2] = {}; };  // Windows virtual keys or kMouseWheel; zero is unbound.
using PcBindings = std::array<PcBinding, static_cast<unsigned>(PcAction::Count)>;
PcBindings DefaultPcBindings();
PcBindings GetPcBindings();
// Reject invalid/reserved keys and keys assigned to different actions, without changes.
// Successful replacement clears held/frame input and invalidates pending mouse motion.
bool SetPcBindings(const PcBindings& bindings);
// Logical console button -> physical controller button, in PcAction order 0..15.
// A complete permutation preserves every action; assigning an occupied button swaps it in the UI.
using PadBindings = std::array<uint8_t, 16>;
PadBindings DefaultPadBindings();
PadBindings GetPadBindings(int port);
bool SetPadBindings(int port, const PadBindings& bindings);
constexpr uint32_t kPadCaptureCancelled = UINT32_MAX;
bool BeginPadCapture(int port);
void CancelPadCapture();
bool PadCapturing();
// 0 pending, physical button index + 1, or kPadCaptureCancelled. Start + Back cancels.
uint32_t TakePadCapture();
// Latch at co-op setup: PC owns guest 0, physical pads use guest 1..3.
// Disable on returning to ordinary play; device activity never changes this mapping.
void SetCoopKeyboard(bool enabled);
// Single-player only: a fresh pad action promotes it to guest 0; disable before co-op.
void SetSinglePlayerController(bool enabled);

enum class ControllerFamily : uint8_t { Xbox, PlayStation, Switch };
struct DeviceSnapshot {
    uint64_t revision = 1;
    bool controller = false;
    // Meaningful for controller input; unknown pads retain Xbox-style prompts.
    ControllerFamily family = ControllerFamily::Xbox;
};
DeviceSnapshot GetLastDevice();
struct ControllerPromptSnapshot {
    DeviceSnapshot device;
    PadBindings bindings;
};
// One coherent device/map revision; menus use identity, gameplay uses the active player's map.
ControllerPromptSnapshot GetControllerPromptSnapshot();
// Explicit guest owner for a validated split-screen HUD; menus remain global.
ControllerPromptSnapshot GetControllerPromptSnapshot(int port);
// Connected-pad layout lookup, without changing the active prompt device.
ControllerFamily GetControllerFamily(int port);
void NotePcActivity(bool pointer_motion = false);  // accepted foreground events, including native host UI
struct PointerSnapshot {
    int32_t x = 0, y = 0;
    uint32_t width = 0, height = 0;
    int32_t left_x = 0, left_y = 0;
    uint32_t left_width = 0, left_height = 0;
    uint64_t epoch = 0, sequence = 0, left_presses = 0, right_presses = 0, back_presses = 0;
    uint64_t key_presses = 0;  // Fresh foreground keyboard edges, excluding modifiers/host shortcuts.
    int64_t wheel = 0;
    bool active = false;
    bool enabled = true;  // Controller navigation yields the pointer only to real mouse movement.
};
PointerSnapshot GetPointerSnapshot();
// Native menus keep keyboard/controller input while consuming mouse clicks and Escape.
void SetMenuMode(bool enabled);
// A native title prompt supplies its own fresh any-key action; keep physical Start original.
void SetTitleScreen(bool enabled);
void PointerPosition(int32_t x, int32_t y, uint32_t width, uint32_t height, bool motion = true);
void PointerButton(uint32_t virtual_key, bool down);
void PointerWheel(int32_t delta);

void Init();  // window thread, before boot
// Native window events; blocked/unfocused input is cleared immediately.
void SetActive(bool active);
// Window focus is independent of PC input captured by a hosted options panel.
void SetForeground(bool foreground);
void Key(uint32_t virtual_key, bool down, bool repeat = false, bool modified = false);
void Mouse(int32_t dx, int32_t dy);
void Wheel(int32_t delta);  // Gameplay only; 120 accumulated counts in either direction per pulse.
void SetWheelPulseDuration(uint32_t microseconds);  // Default: one frame. Title minimum-hold contract, at most one second.
// An immutable raw-count snapshot. Generations identify accepted frame publications;
// an epoch change invalidates motion across focus, mode or long timing gaps.
struct MouseSnapshot {
    uint64_t generation = 0, active_epoch = 0, published_us = 0;
    // Modulo-2^64 signed-count totals within the epoch. Unsigned subtraction
    // preserves every count across multiple publications without signed overflow.
    uint64_t accumulated_x = 0, accumulated_y = 0;
    int32_t dx = 0, dy = 0;
    bool active = false;
};
MouseSnapshot GetMouseSnapshot();
// A title using raw counts must disable only the PC mouse's stick contribution.
void SetMouseToStick(bool enabled);
// Once at the original Swap boundary; all controller queries share this snapshot.
void AdvanceFrame(uint64_t now_us);
// The controller on that port, then GameInfo::pad for guest report reads.
// Connection scans must not run title callbacks or consume queued menu actions.
Pad Poll(int port, bool notify_title = true);
void Rumble(int port, uint16_t left, uint16_t right);

}  // namespace input
