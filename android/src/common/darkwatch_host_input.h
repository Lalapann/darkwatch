// SDL intake for input::, fed by the main thread's event loop (main.cpp Dispatch).
// Declared here (not in core/input.h, which is the SDK's header) so the Android host can wire it without
// touching the SDK checkout. The build agent calls it once per SDL event in Dispatch, after the existing
// switch and before touch::OnEvent; see analysis/hooks-port.md for the exact wiring.
#pragma once

union SDL_Event;

namespace input {

// Keyboard, mouse, wheel and focus events, as the SDK's Windows host feeds them from its window proc
// (runtime/app/main.cpp WndProc/SyncInput). Gamepad add/remove delegate to input::OnPadEvent; everything
// else is ignored.
void OnSdlEvent(const SDL_Event& e);

}  // namespace input
