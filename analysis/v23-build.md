# v23 — Aim/fog stain diagnostic (diagnostic ONLY, no rendering change)

Built 16/11/2026 ~17:44. Authorized by the user ("Sim, faz a v23 (diagnóstico da mira/névoa)").

## Why this version exists

Session 23 (v22 test, 44,959 lines, ~19 min) proved two things:

1. **The v22 disable is active** — `effect: attenuated 0` fired once at 38.254 s — **and the stain persists.** The D955F effect is exonerated; the stain is something else. The v22 skip stays as-is; this version does NOT re-enable the effect.
2. **The log went blind early.** The ghost cap (500/session) was reached at 64.662 s and the effect cap (200/session, shared) at ~105 s, leaving the aim periods (163 s+) with no diagnostic coverage in a 19-minute session.

The user's report: the stain is worse when aiming (LT) — his aim screenshot shows the whole scene red-tinted plus a huge pale surface with vein patterns covering ~60% of the screen bottom-left; without aim the cemetery looks normal dark blue-grey. His 22.7 s video shows dark smoke clouds hanging in the sky and flat dark red-brown splats floating in the sky (frame ~16 s — they look like blood decals in the wrong place). He suspects resolution + fog.

Facts already verified before this build: render scale is CONSTANT 4.500 the whole session (1 line, boot only) — aiming changes the FOV (zoom, tan(FOV/2) in `src/common/game_info.cpp:239`), NOT the resolution; the zoom magnifies whatever is already there. `Opt().fog` defaults true (`src/common/options.h:25`) — fog is ON and driven by the game's render state. No "mist"/fog-plane code exists in the host.

## CORRECTION — the aim bit is 0x0080, not 0x4000

The session-23 analysis (and the v23 brief) read the aim presses as the 12x `buttons=4000` (LT) lines. **That was wrong.** The game's Default preset table (`src/game/graphics.cpp:192`, `kPresetActions[0]`) binds **SIGHT MODE to preset index 7**, and the preset index IS the ButtonMask bit index (index 8=A/Interact, 9=B/Reload, 10=X/Melee, 11=Y/Jump — matching the session logs). Bit 7 is RightThumb (XInput `0x0080`), which is exactly what the touch "Aim" button sends (`native/touch.cpp:539`, `kBit + 7`) and what a physical pad's right-stick click sends. **LT (0x4000, analog[6]) is Throw** (preset index 14) — the 12x 4000 lines in session 23 are grenade throws. The real aim presses in session 23 are the **6x `buttons=0080` lines (200.985, 202.774, 271.520, 272.917, 273.825, 278.083 s)**.

The v23 aim detection uses bit `0x0080` (RightThumb / Sight). If the v23 log shows `aim: on` at the moments he aims, this is confirmed on-device; if it never fires while he aims, the bit is wrong and the log will say so (the `input: touch` lines still carry the raw buttons).

## What changed (only 3 files)

### 1. Caps re-armed — `native/vulkan.cpp`

- `SampleGhost`'s throttle table + total moved to file scope (`g_ghost_seen[32]`, `g_ghost_n`, `g_ghost_total`, cap still 500).
- `SampleEffectAddr`'s table moved to file scope (`g_effect_seen[8]`, `g_effect_n`, `g_effect_last[8]`, cap still 200).
- New `SampleAim` (same shape, cap 300).
- New `DiagWindowTick()`, called once per `Draw()`: every 60 s of session time it resets the three budgets AND their per-pair throttle tables, so each 60 s window gets a fresh budget. The 1 s per-(texture, VS hash) throttle is unchanged. Worst-case log volume per window is bounded by the caps (500 + 200 + 300 lines) plus the fog log (≤ 4/s).

### 2. Fog log — `native/vulkan.cpp`

- New `LogFogConstants(const State& s)`, called from `Draw()` right after `FillFogConstants` (line ~3601). It reads the same render state the fill functions read, so the logged values are exactly what the shaders get:
  - `fog: start=… end=… density=… mode=… color=(r,g,b,a) rs_fog=… opt_fog=…`
  - start/end/density = `Bits(s.rs[kRsFogStart/End/Density])`; mode = `s.rs[kRsFogTableMode]`; color = `Color(s.rs[kRsFogColor])` (0–1 RGBA); rs_fog = `s.rs[kRsFogEnable]`; opt_fog = `game::Opt().fog`.
- Cadence: once per second, AND whenever any value changes significantly (color by >0.005, start/end/density by >0.001, mode or either gate flipped), with a 250 ms absolute floor so a per-frame animated fog can't flood the log.

### 3. Aim state log — `native/input.cpp` + `native/host.h`

- `input::AimHeld()` (atomic bool, set in `Poll()` from the FINAL guest-visible pad for port 0, after Apply/MergePc/capture; declared in `host.h`, defined in `input.cpp`). Poll runs on the main thread, Draw on the render thread — hence atomic.
- Transitions log as two literal lines (not `aim: %s`, so the shipped binary carries the exact tags): `aim: on` / `aim: off`. Same session clock as every other LOGI, so the next analysis correlates aim periods with fog values and draws by timestamp.
- **No FOV in the aim line.** There is no cheap accessor for the current camera FOV (it lives in guest memory behind the AimComponent/AimField machinery in `game_info.cpp`); the FOV change itself is already proven to be a zoom, not a resolution change. The timestamp correlation is what the next analysis needs.

### 4. Aim-gated draw log — `native/vulkan.cpp`

- In `Draw()`, after the ghost block and before the effect block, while `input::AimHeld()` and not `presentation_overlay`:
  - (a) pretransformed draws whose viewport-intersected bbox covers ≥ 25% of the screen area (the pale-surface candidate — it fills ~60% of the screen, bottom-left, y > 50%, outside the ghost region x<45%/y<50%);
  - (b) pretransformed draws in the sky band (y < 50%) at least 32 guest px wide across the full width (the flat red splats are ~6–13% of the width);
  - (c) 3D draws by the same candidate rule as ghost (no depth write, or a ≥256×256 texture) — a 3D draw has no screen bbox without running the VS.
  - Same line format as `ghost: draw` (tex, view, texwh, rt, vhash, phash, blend, wmask, zen/zf/zw, vp, scissor, draw, pretrans, bbox/3d=1), tag `aim: draw`. The v20 exclusion of the 4 intro/menu textures (0x82EA3080, 0x82BA3080, 0x82EE3080, 0x82FC4100) applies before throttle/cap accounting. Own budget (300 per 60 s window, same 1 s throttle).

### Preserved (verified in source)

- v22 skip intact (`vulkan.cpp:3924-3933`, gated on BOTH hashes vhash A55F7ED6792FDB7C + phash CBAC679C6BE40124; `effect: attenuated 0` still fires once per session). All v21 diagnostics intact (`effect: draw`, `effect: vs src`, `effect: ps src`, `effect: target`, `ghost: draw`).
- v16 d3d8.cpp (BackBufferScale block, `0.53125` ×2), v18 mixer.cpp (`double step = v.applied_step;` at :746), v17 graphics.cpp (FPS `height = 28 * scale` at :367), v17 touch.cpp, v6 main.cpp, v12 manifest — all untouched (mtimes: d3d8 11:47, mixer 13:13, touch/graphics 12:38, main 15/11).
- Only `native/vulkan.cpp`, `native/input.cpp`, `native/host.h` changed (all 17:40).

## Build

- versionName **3.1**, versionCode **1794850984** (fresh `date +%s`, > 1794847984).
- `BUILD SUCCESSFUL in 30s` (incremental rebuild; the first build with the `aim: %s` format succeeded in 1m 34s, then the aim line was changed to two literals so the binary carries the exact `aim: on`/`aim: off` tags — see below).
- Proxy relaunched at start (was dead); system Java missing, Temurin used; no TLS/CA issue (live CA still `hatch-egress-live-6`); no quota blow; no daemon lock.
- Signing: project keystore only (`apksigner sign --out`); apksigner verify exit 0, cert `f2863c0f…54553fd8`. The no-suffix `app-release.apk` came with yet another different cert (`096ef196…` — v19–v21 `9e9f8f10…`, v22 `10baae6a…`; the daemon's key varies per build) — NOT delivered.

## Verification (by me, absolute paths)

- **APK:** `app-release-signed.apk` — **53,044,861 bytes**, SHA-256 `38e8a3d248b17727d72847d8438d73ba825f611666d560870038b195da5e96e2`, versionName 3.1, versionCode 1794850984, package `com.cowkillers.darkwatch`. Verify copy byte-identical at `build/verify/v23/app-release-signed.apk`.
- **Ship gate PASS:** full-path `llvm-nm -D`: **509** undefined, **zero** project-prefix symbols.
- **Proof strings in `libmain.so`:** `fog: start=` ×1 (NEW), `aim: on` ×1 (NEW), `aim: off` ×1 (NEW), `aim: draw` ×1 (NEW), `effect: attenuated` ×1, `effect: draw` ×1, `effect: vs src` ×3, `effect: ps src` ×3, `effect: target` ×1, `ghost: draw` ×1, `audio: voice rate=` ×1, `EDIT CONTROLS POSITION` ×1, `movie: dev96C=` ×1, `movie: quad submitted` ×1, `HRTF spatial table installed` ×1, `input: touch guest_port=` ×1. `touch::LookActive()` / `touch::AddLook(float, float)` defined (T, demangled).
  - Note: the first build logged the transition as `LOGI("aim: %s", ...)` — the literal `aim: on` never appeared in the binary (proof count 0), so it was changed to two literal `LOGI("aim: on")` / `LOGI("aim: off")` calls and rebuilt (versionCode 1794850984, SHA above). The earlier build (versionCode 1794850858, SHA `3b3a19a9…`) is superseded and was never delivered.
- **Manifest:** LauncherActivity configChanges `0x2274`, DarkwatchActivity `0x2ff4`. Launcher hashes = pre-v11 values (all three match).

## How to read the next log (test instructions)

Install over v22, play into the cemetery, and **hold the aim button (the scope/crosshair button, top-right) with the stain visible for several seconds**, then walk with it on screen, and send the new log.

The next log must show:

1. **`aim: on` / `aim: off` pairs** bracketing the aim holds. If `aim: on` never fires while he aims, the 0x0080 bit is wrong — the `input: touch` lines carry the raw buttons, so the correct bit can be read off them.
2. **`fog:` lines ~1/s** — compare the values inside vs outside aim: does the fog color go red when aiming (the red tint), does the mode/start/end change? A fog change during aim names the red tint's mechanism.
3. **`aim: draw` lines during the holds** — the pale surface must appear as a large-bbox pretransformed draw (tex address, size, blend, depth) or as a 3D candidate; the sky splats must appear as sky-band draws (bbox in y<50%) or 3D candidates. The texture address + shader hashes name the draw.
4. **`ghost: draw` lines past 105 s** — the re-armed caps must keep producing lines in later gameplay (if the log still goes blind, the window tick isn't firing).
5. **`effect: attenuated 0` once** — the v22 skip is still active.

## Honest limit

This version only diagnoses. The fix comes after the next log names the mechanism (the pale surface's draw, the sky splats' draw, and/or the fog change during aim). If the aim log shows nothing during the holds, the stain's draw is either an overlay draw (excluded by `presentation_overlay`) or a 3D draw that fails the candidate rule (depth write ON with a small texture) — both would be named as the next diagnostic step.
