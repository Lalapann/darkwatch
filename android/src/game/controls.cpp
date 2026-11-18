#include <SDL3/SDL.h>
#include "common/darkwatch_sdl_keys.h"  // SDL events as the host's VK_* key codes
#include "common/keys.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <toml++/toml.hpp>
#include "common/controls.h"
#include "core/log.h"

namespace darkwatch {
namespace {
std::mutex g_controls_lock, g_capture_lock, g_walk_lock;
struct WalkState { uint64_t epoch = 0; uint32_t owner = 0; bool held = false, walking = false; };
std::array<WalkState, 4> g_walk;
bool g_capturing = false;
uint32_t g_captured = 0;
constexpr const char* kPlayerKeys[]{"player_1", "player_2", "player_3", "player_4"};
constexpr const char* kBindingKeys[] = {
    "dpad_up", "dpad_down", "dpad_left", "dpad_right", "start", "back", "left_thumb", "right_thumb",
    "a", "b", "x", "y", "black", "white", "left_trigger", "right_trigger",
    "move_forward", "move_backward", "move_left", "move_right", "next_weapon", "previous_weapon", "walk", "swap_shoulder", "cycle_camera"
};
static_assert(std::size(kBindingKeys) == size_t(input::PcAction::Count));

ControlsSettings& Settings() {
    static ControlsSettings settings = ControlsDefaults();
    return settings;
}
} // namespace

ControlsSettings ControlsDefaults() {
    ControlsSettings defaults{input::DefaultPcBindings()};
    defaults.bindings[size_t(input::PcAction::Start)] = {{VK_ESCAPE, VK_RETURN}};
    defaults.bindings[size_t(input::PcAction::B)] = {{'B', 0}};
    return defaults;
}

ControlsSettings ControlsSnapshot() {
    std::lock_guard lock(g_controls_lock);
    return Settings();
}

bool GetCarryAllWeapons() { return ControlsSnapshot().carry_all_weapons; }
bool GetKeepStartingRevolver() { return ControlsSnapshot().keep_starting_revolver; }

bool ControlsApply(const ControlsSettings& settings) {
    auto next = settings;
    for (const auto& buttons : next.weapon_buttons) {
        for (int button : buttons) if (button < -1 || button >= 16 || button == 4 || button == 5) return false;
        if (buttons[0] >= 0 && buttons[0] == buttons[1]) return false;
    }
    for (unsigned port = 0; port < 4; ++port) {
        int button = next.walk_buttons[port];
        if (button < -1 || button >= 16 || button == 4 || button == 5) return false;
        if (button >= 0 && (button == next.weapon_buttons[port][0] || button == next.weapon_buttons[port][1])) return false;
        button = next.shoulder_buttons[port];
        if (button < -1 || button >= 16 || button == 4 || button == 5) return false;
        if (button >= 0 && (button == next.walk_buttons[port] || button == next.weapon_buttons[port][0] ||
                           button == next.weapon_buttons[port][1])) return false;
    }
    for (unsigned port = 0; port < 4; ++port) {
        const int button = next.camera_buttons[port];
        if (button < -1 || button >= 16 || button == 4 || button == 5) return false;
        if (button >= 0 && (button == next.walk_buttons[port] || button == next.shoulder_buttons[port] ||
            button == next.weapon_buttons[port][0] || button == next.weapon_buttons[port][1])) return false;
    }
    next.mouse_millidegrees = std::clamp(next.mouse_millidegrees, 1u, 1000u);
    next.zoom_sensitivity_percent = std::clamp(next.zoom_sensitivity_percent, 10u, 200u);
    std::lock_guard lock(g_controls_lock);
    // Rebinding also invalidates motion/held input before the new settings are visible.
    if (!input::SetPcBindings(next.bindings)) return false;
    // Original SwitchPrimaryWeapon states require a 0.1-second held input.
    input::SetWheelPulseDuration(150000);
    input::SetMouseToStick(false);
    Settings() = next;
    return true;
}

void ControlsLoad(const void* table) {
    const auto& t = *static_cast<const toml::table*>(table);
    auto next = ControlsDefaults();
    auto sensitivity = t["mouse_millidegrees_per_count"].value<int64_t>();
    if (sensitivity) next.mouse_millidegrees = uint32_t(std::clamp(*sensitivity, int64_t(1), int64_t(1000)));
    auto zoom = t["zoom_sensitivity_percent"].value<int64_t>();
    if (zoom) next.zoom_sensitivity_percent = uint32_t(std::clamp(*zoom, int64_t(10), int64_t(200)));
    next.aim_assistance = t["aim_assistance"].value_or(next.aim_assistance);
    next.aim_centering = t["aim_centering"].value_or(next.aim_centering);
    next.carry_all_weapons = t["carry_all_weapons"].value_or(false);
    next.keep_starting_revolver = t["keep_starting_revolver"].value_or(false);
    next.weapon_wheel = t["weapon_wheel"].value_or(true);
    if (const auto* buttons = t["weapon_cycle_buttons"].as_table()) {
        for (unsigned port = 0; port < 4; ++port) {
            const auto* row = (*buttons)[kPlayerKeys[port]].as_array();
            if (!row || row->size() != 2) continue;
            std::array<int, 2> values{-1, -1};
            bool valid = true;
            for (unsigned i = 0; i < 2; ++i) {
                const auto value = (*row)[i].value<int64_t>();
                if (!value || *value < -1 || *value >= 16 || *value == 4 || *value == 5) {valid = false; break;}
                values[i] = int(*value);
            }
            if (valid && (values[0] == -1 || values[0] != values[1])) next.weapon_buttons[port] = values;
        }
    }
    for (unsigned port = 0; port < 4; ++port) {
        if (const auto* modes = t["sight_toggle"].as_array(); modes && (modes->size() == 2 || modes->size() == 4) && port < modes->size())
            next.sight_toggle[port] = (*modes)[port].value_or(next.sight_toggle[port]);
        if (const auto* modes = t["walk_toggle"].as_array(); modes && (modes->size() == 2 || modes->size() == 4) && port < modes->size())
            next.walk_toggle[port] = (*modes)[port].value_or(false);
        if (const auto* buttons = t["walk_buttons"].as_array(); buttons && (buttons->size() == 2 || buttons->size() == 4) && port < buttons->size()) {
            const auto value = (*buttons)[port].value<int64_t>();
            if (value && *value >= 0 && *value < 16 && *value != 4 && *value != 5 &&
                *value != next.weapon_buttons[port][0] && *value != next.weapon_buttons[port][1])
                next.walk_buttons[port] = int(*value);
        }
        if (const auto* buttons = t["shoulder_buttons"].as_array(); buttons && (buttons->size() == 2 || buttons->size() == 4) && port < buttons->size()) {
            if (!(*buttons)[port].is_integer()) continue;
            const auto value = (*buttons)[port].value<int64_t>();
            if (value && *value >= 0 && *value < 16 && *value != 4 && *value != 5 &&
                *value != next.walk_buttons[port] && *value != next.weapon_buttons[port][0] &&
                *value != next.weapon_buttons[port][1]) next.shoulder_buttons[port] = int(*value);
        }
    }
    if (const auto* buttons = t["camera_buttons"].as_array(); buttons && (buttons->size() == 2 || buttons->size() == 4))
        for (unsigned port = 0; port < buttons->size(); ++port) {
            const auto value = (*buttons)[port].is_integer() ? (*buttons)[port].value<int64_t>() : std::nullopt;
            if (value && *value >= 0 && *value < 16 && *value != 4 && *value != 5 &&
                *value != next.walk_buttons[port] && *value != next.shoulder_buttons[port] &&
                *value != next.weapon_buttons[port][0] && *value != next.weapon_buttons[port][1])
                next.camera_buttons[port] = int(*value);
        }
    bool malformed = false;
    if (auto* bindings = t["key_bindings"].as_table()) {
        for (size_t i = 0; i < next.bindings.size(); ++i) {
            auto node = (*bindings)[kBindingKeys[i]];
            if (!node) continue;
            auto* row = node.as_array();
            if (!row || row->size() != 2) { malformed = true; continue; }
            for (size_t slot = 0; slot < 2; ++slot) {
                auto key = (*row)[slot].value<int64_t>();
                if (!key || *key < 0 || *key > input::kMouseWheelDown) { malformed = true; break; }
                next.bindings[i].keys[slot] = uint32_t(*key);
            }
        }
    } else if (t.contains("key_bindings")) malformed = true;
    if (auto* bindings = t["key_bindings"].as_table()) {
        for (size_t action = size_t(input::PcAction::NextWeapon); action < next.bindings.size(); ++action) {
            if ((*bindings)[kBindingKeys[action]]) continue;
            for (auto& key : next.bindings[action].keys)
                for (size_t old = 0; old < action; ++old)
                    for (auto assigned : next.bindings[old].keys)
                        if (input::BindingKeysOverlap(key, assigned)) key = 0;
        }
    }
    if (malformed || !ControlsApply(next)) {
        LOGW("controls: invalid or conflicting bindings; default bindings restored");
        next.bindings = ControlsDefaults().bindings;
        ControlsApply(next);
    }
    const auto* controllers = t["controller_bindings"].as_table();
    for (int port = 0; port < 4; ++port) {
        auto bindings = input::DefaultPadBindings();
        const auto* row = controllers ? (*controllers)[kPlayerKeys[port]].as_array() : nullptr;
        bool valid = row && row->size() == bindings.size();
        if (valid) for (size_t i = 0; i < bindings.size(); ++i) {
            const auto button = (*row)[i].value<int64_t>();
            if (!button || *button < 0 || *button >= int64_t(bindings.size())) { valid = false; break; }
            bindings[i] = uint8_t(*button);
        }
        if (!valid || !input::SetPadBindings(port, bindings)) input::SetPadBindings(port, input::DefaultPadBindings());
    }
}

void ControlsSave(void* table) {
    auto& t = *static_cast<toml::table*>(table);
    auto settings = ControlsSnapshot();
    t.erase("direct_mouse"); // Retire the legacy mouse-to-stick preference.
    t.insert_or_assign("mouse_millidegrees_per_count", int64_t(settings.mouse_millidegrees));
    t.insert_or_assign("zoom_sensitivity_percent", int64_t(settings.zoom_sensitivity_percent));
    t.insert_or_assign("sight_toggle", toml::array{settings.sight_toggle[0], settings.sight_toggle[1], settings.sight_toggle[2], settings.sight_toggle[3]});
    t.insert_or_assign("aim_assistance", settings.aim_assistance);
    t.insert_or_assign("aim_centering", settings.aim_centering);
    t.insert_or_assign("carry_all_weapons", settings.carry_all_weapons);
    t.insert_or_assign("keep_starting_revolver", settings.keep_starting_revolver);
    t.insert_or_assign("weapon_wheel", settings.weapon_wheel);
    t.erase("ground_pound_anytime"); // Retire the testing override; the rune always gates this power.
    t.insert_or_assign("walk_toggle", toml::array{settings.walk_toggle[0], settings.walk_toggle[1], settings.walk_toggle[2], settings.walk_toggle[3]});
    t.insert_or_assign("walk_buttons", toml::array{settings.walk_buttons[0], settings.walk_buttons[1], settings.walk_buttons[2], settings.walk_buttons[3]});
    t.insert_or_assign("shoulder_buttons", toml::array{settings.shoulder_buttons[0], settings.shoulder_buttons[1], settings.shoulder_buttons[2], settings.shoulder_buttons[3]});
    t.insert_or_assign("camera_buttons", toml::array{settings.camera_buttons[0], settings.camera_buttons[1], settings.camera_buttons[2], settings.camera_buttons[3]});
    toml::table weapon_buttons;
    for (unsigned port = 0; port < 4; ++port)
        weapon_buttons.insert(kPlayerKeys[port], toml::array{settings.weapon_buttons[port][0], settings.weapon_buttons[port][1]});
    t.insert_or_assign("weapon_cycle_buttons", std::move(weapon_buttons));
    toml::table bindings;
    for (size_t i = 0; i < settings.bindings.size(); ++i)
        bindings.insert(kBindingKeys[i], toml::array{int64_t(settings.bindings[i].keys[0]), int64_t(settings.bindings[i].keys[1])});
    t.insert_or_assign("key_bindings", std::move(bindings));
    toml::table controllers;
    for (int port = 0; port < 4; ++port) {
        toml::array row;
        for (auto button : input::GetPadBindings(port)) row.push_back(int64_t(button));
        controllers.insert(kPlayerKeys[port], std::move(row));
    }
    t.insert_or_assign("controller_bindings", std::move(controllers));
}

void ControlsWalkInput(int port, input::Pad& pad, bool on_foot, bool right_stick, uint32_t owner) {
    if (port < 0 || port >= 4) return;
    const auto frame = input::GetMouseSnapshot();
    const auto settings = ControlsSnapshot();
    const int button = settings.walk_buttons[port];
    const bool physical = button >= 0 && (pad.physical_buttons & (1u << button));
    const bool held = physical || (port == 0 && input::PcActionDown(input::PcAction::Walk));
    std::lock_guard lock(g_walk_lock);
    auto& state = g_walk[port];
    if (!on_foot || !owner || !frame.active || !frame.published_us) {
        state = {frame.active_epoch, 0, held, false};
        return;
    }
    // A held menu/focus/respawn input must not become a new toggle press.
    if (state.epoch != frame.active_epoch || state.owner != owner)
        state = {frame.active_epoch, owner, held, false};
    else if (settings.walk_toggle[port] && held && !state.held) state.walking = !state.walking;
    state.held = held;
    if (physical) {
        const auto mapping = input::GetPadBindings(port);
        for (unsigned action = 0; action < mapping.size(); ++action) if (mapping[action] == button) {
            const bool pc = port == 0 && input::PcActionDown(input::PcAction(action));
            if (action < 8) { if (!pc) pad.buttons &= uint16_t(~(1u << action)); }
            else pad.analog[action - 8] = pc ? 255 : 0;
        }
    }
    if (!(settings.walk_toggle[port] ? state.walking : held)) return;
    auto& x = right_stick ? pad.rx : pad.lx;
    auto& y = right_stick ? pad.ry : pad.ly;
    const double magnitude = std::hypot(double(x), double(y));
    // Feed the original analog movement path; preserve slower stick positions.
    constexpr double limit = 16384.0;
    if (magnitude > limit) {
        x = int16_t(std::lround(double(x) * limit / magnitude));
        y = int16_t(std::lround(double(y) * limit / magnitude));
    }
}

void ControlsBeginCapture() {
    input::CancelPadCapture();
    std::lock_guard lock(g_capture_lock);
    g_captured = 0; g_capturing = true;
}
void ControlsCancelCapture() {
    input::CancelPadCapture();
    std::lock_guard lock(g_capture_lock);
    g_captured = 0; g_capturing = false;
}
bool ControlsCapturing() {
    std::lock_guard lock(g_capture_lock);
    return g_capturing;
}
uint32_t ControlsTakeCapture() {
    std::lock_guard lock(g_capture_lock);
    uint32_t result = g_captured;
    g_captured = 0;
    return result;
}

bool ControlsSdlEvent(const SDL_Event& e) {
    // The capture feed on Android: the host forwards SDL events here (the Windows build feeds
    // ControlsMessage from its message pump instead). Returns true while a capture is running.
    std::lock_guard lock(g_capture_lock);
    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        input::CancelPadCapture();
        if (!g_capturing) return false;
        g_capturing = false;
        g_captured = kCaptureCancelled;
        return false;
    }
    if (!g_capturing) return false;
    uint32_t key = 0;
    if (e.type == SDL_EVENT_KEY_DOWN) {
        if (e.key.repeat) return true;
        key = uint32_t(SdlScancodeToVk(e.key.scancode));
    } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        key = uint32_t(SdlMouseButtonToVk(e.button.button));
    } else if (e.type == SDL_EVENT_MOUSE_WHEEL) {
        if (e.wheel.y == 0) return true;
        key = e.wheel.y > 0 ? input::kMouseWheelUp : input::kMouseWheelDown;
    } else {
        return false;
    }
    if (key == VK_ESCAPE) { g_captured = kCaptureCancelled; g_capturing = false; }
    else if (key == VK_BACK || key == VK_DELETE) { g_captured = kCaptureClear; g_capturing = false; }
    else if (!key || key > input::kMouseWheelDown || key == VK_F1 || key == VK_F3 || key == VK_LWIN || key == VK_RWIN) {
        g_captured = kCaptureReserved;
    } else { g_captured = key; g_capturing = false; }
    return true;
}

bool ControlsMessage(void*, uint32_t, uintptr_t, intptr_t, intptr_t*) {
    // Android has no Windows message pump: the host feeds SDL events to ControlsSdlEvent instead.
    // Kept only because GameInfo::message still points here (src/common/game_info.cpp).
    return false;
}

std::string ControlsKeyName(uint32_t key) {
    switch (key) {
        case 0: return "Unbound";
        case VK_LBUTTON: return "Mouse 1";
        case VK_RBUTTON: return "Mouse 2";
        case VK_MBUTTON: return "Mouse 3";
        case VK_XBUTTON1: return "Mouse 4";
        case VK_XBUTTON2: return "Mouse 5";
        case input::kMouseWheel: return "Mouse Wheel";
        case input::kMouseWheelUp: return "Mouse Wheel Up";
        case input::kMouseWheelDown: return "Mouse Wheel Down";
        case VK_SHIFT: return "Shift";
        case VK_CONTROL: return "Ctrl";
        case VK_MENU: return "Alt";
    }
    // No MapVirtualKeyW/GetKeyNameTextW on Android: static names for the keys the menus show.
    switch (key) {
        case VK_ESCAPE: return "Esc";
        case VK_RETURN: return "Enter";
        case VK_TAB: return "Tab";
        case VK_SPACE: return "Space";
        case VK_BACK: return "Backspace";
        case VK_CAPITAL: return "Caps Lock";
        case VK_LEFT: return "Left";
        case VK_RIGHT: return "Right";
        case VK_UP: return "Up";
        case VK_DOWN: return "Down";
        case VK_HOME: return "Home";
        case VK_END: return "End";
        case VK_PRIOR: return "Page Up";
        case VK_NEXT: return "Page Down";
        case VK_INSERT: return "Insert";
        case VK_DELETE: return "Delete";
        case VK_NUMLOCK: return "Num Lock";
        case VK_DIVIDE: return "Num /";
        case VK_MULTIPLY: return "Num *";
        case VK_ADD: return "Num +";
        case VK_SUBTRACT: return "Num -";
        case VK_DECIMAL: return "Num .";
        case VK_OEM_1: return ";";
        case VK_OEM_PLUS: return "=";
        case VK_OEM_COMMA: return ",";
        case VK_OEM_MINUS: return "-";
        case VK_OEM_PERIOD: return ".";
        case VK_OEM_2: return "/";
        case VK_OEM_3: return "`";
        case VK_OEM_4: return "[";
        case VK_OEM_5: return "\\";
        case VK_OEM_6: return "]";
        case VK_OEM_7: return "'";
        default: break;
    }
    if (key >= 'A' && key <= 'Z') return std::string(1, char(key));
    if (key >= '0' && key <= '9') return std::string(1, char(key));
    if (key >= VK_F1 && key <= VK_F12) return "F" + std::to_string(key - VK_F1 + 1);
    if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) return "Num " + std::to_string(key - VK_NUMPAD0);
    char utf8[256]{};
    std::snprintf(utf8, sizeof(utf8), "Key %u", key);
    return utf8;
}
} // namespace darkwatch
