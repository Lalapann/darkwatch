# Darkwatch hooks — placeholder

The BLACK game hooks were removed from `src/game/`. The Darkwatch hooks live
in the Darkwatch repo at `xbexbe/src/common/` (camera, aim, reload, coop,
characters, audio, graphics, ...). Port them here following
`analysis/darkwatch-host-mapping.md`:

- portable as-is: copy, keeping the `X86_FUNC` hook names from
  `config/game.toml` (`[symbols]` / `[[hook]]`);
- needs adaptation: Win32 / XAudio2 / D3D12 / ImGui-Win32 parts must be
  rewritten against this host (Vulkan via `native/vulkan.cpp`, audio via
  `src/sound/`, input via `native/input.cpp`, UI via ImGui-Vulkan);
- discard: Windows-only files (`desktop_quit.cpp`, ...).

`CMakeLists.txt` globs `src/*/*.cpp`, so new files here are picked up
automatically. Do not copy any BLACK hook back in.
