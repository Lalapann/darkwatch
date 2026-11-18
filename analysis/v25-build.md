# Darkwatch Android v25 — emitter diagnostic + aim bbox

**Delivered:** 16/11/2026 ~22:04 (build finished 22:04). Diagnostic logging ONLY — no rendering change, no fix.
**APK:** `app-release-signed.apk`, 53,048,957 B, SHA-256 `cb6da2d00eb76fd64b138a9c9b67f44e37635683cd47fa4ef0a6202f03f5d509`, versionName **3.3**, versionCode **1794865709** (fresh Unix timestamp at build start; > v24's 1794857056).
**Verified copy:** `~/workspace/darkwatch-android/build/verify/v25/app-release-signed.apk` (byte-identical, `cmp` clean).

## Why this version exists

The v24 log (session 3, 4,192 lines, 0.073→99.728 s, S23) killed candidates 1, 2 and 3 for the displaced dust:

- 94 `cam:` lines: ox=0, oy=0 in ALL lines (both cameras, every scene).
- world == part (same pointer) in 92/94 — the 2 exceptions have world=00000000 (null) with part=00F93570 (the gameplay camera): the world global momentarily unpopulated, NOT a different camera.
- projy/projx = 2.167 (screen aspect) in normal gameplay (2.561/1.182) and in aim (5.449/2.515).

The particle camera IS the world camera (same struct). The dust displacement is NOT a camera/projection mismatch. Remaining suspect: **candidate 4 — the emitter update**: particle emitters are positioned from a stale/wrong matrix (e.g. the vehicle/train matrix from the previous frame, or the emitter not updated with the moving vehicle).

The same session left the white stain unidentified: the aim holds were TAPS (0.11 s each), and the 44 `aim: draw` lines name 25 textures but carry NO bbox for 3D draws.

## 1. REA: the emitter update path (verified in the generated code)

All addresses below are **generated-code addresses** (Ghidra VA + 0x10000, verified during this build's REA). Files live in `android/generated/game/`.

### The billboard builder — `sub_001C6AEE` (`x86_recomp.55.cpp:23488–25531`)

Every dust/smoke draw goes through this function. It builds camera-facing billboards: 5 vertices/particle (center + 4 corners, 4-triangle fan), up to 0x200 particles per call.

- **Prologue:** `ebx = [ebp+0x08]` (param_1 = emitter), `esi = [0x004DF1A0]` (particle camera), camera matrix pointer = `[esi+0x04] + 0x10` stored to `[esp+0x58]`.
- **Emitter fields read:** +0x238, +0x244, +0x3C8, +0x23C, +0x258, +0x16C, +0x160, +0x3D4, +0x3D8, **+0x3CC**, +0x3E0.
- **param_2** = `[ebp+0x0C]` (reads `[eax+0x130]`); **param_3** = `[ebp+0x10]` (matrix pointer, tested vs 0, pushed to the transform helpers at 0x1C704D and 0x1C7475).
- **Position array VERIFIED:** `[emitter+0x3CC]` is a float3-array pointer — at 0x1C72EF, 3× `movsd` copies 3 dwords from `[esp+0x44]` (the stored +0x3CC pointer) to `[esp+0x154]`; `[esp+0x44]` advances per particle; `[ebx+0x204]` (float3) is added when flag bit 1 (`[esp+0x40] & 1`).
- **Single caller in the generated code:** `x86_recomp.56.cpp:8794` (inside `sub_001CA58D`): pushes `[ebp+0x0C]` (param_3), then esi (param_2), then ebx (param_1).

### The emitter dispatcher — `sub_001CA58D` (`x86_recomp.56.cpp:8578`, 269 lines; Ghidra `001BA58D`)

- Reads the emitter count at `[eax+0x20]`, calls `sub_001C6AEE` (billboard builder) or `sub_001CA076` (other particle path, when flag bit 2 is set), advances the emitter pointer by **0x400** per emitter.
- Callers: `sub_001CB579` (×3, `56.cpp:11656/11667/11694` — world render callback) and `sub_001E056D` (`59.cpp:8706`).
- Its prologue calls `[0x004DF1C4]` (indirect, RW plugin table) with args 0x0A, 0x0B, 0x14, 0x07, 0x06, 0x08.
- Other dispatchers (for completeness, NOT probed here): `sub_001DB998` (Ghidra `001CB998`, world list, 2 passes) and `sub_001FF4CC` (Ghidra `001EF4CC`, volumetric path — 3D grid of points with per-point frustum test, a natural candidate for a large dust/smoke cloud).

### Matrix layout — VERIFIED via `sub_0010CD60` (`x86_recomp.32.cpp`)

A 4×4 matrix × vector transform: loads rows at `[eax+0x00/+0x10/+0x20/+0x30]`, computes out = in.x·row0 + in.y·row1 + in.z·row2 + row3 — **D3D row-major, translation = row 3 = offsets +0x30/+0x34/+0x38**. So param_3's translation is at +0x30.

### When, relative to the vehicle move and the particle draw

The dispatch chain is: world render callback (`sub_001CB579`) → emitter dispatcher (`sub_001CA58D`) → billboard builder (`sub_001C6AEE`) → draw. The emitter position array (`[emitter+0x3CC]`) is read **inside the draw path itself**, i.e. at the moment the particle is built — so whatever the array contains at that instant is what gets drawn. If the emitter's position was computed from a vehicle matrix that was updated **after** the emitter (or not updated this frame at all), the array holds last frame's position and the dust draws one frame behind the vehicle — which, at 30 fps on a moving train/horse, is exactly a visible leftward displacement. The `emit:` line is designed to catch that: it samples the array's contents at build time and the camera position at the same second, so a lag shows up as the emitter trajectory trailing the camera trajectory.

The emitter update itself (which function writes `[emitter+0x3CC]`) was NOT decompiled — the update happens somewhere in the world/actor tick, not in the draw path, and finding it would need a write-breakpoint-style search the static REA can't do. That is the honest limit: v25 proves or kills "the drawn position lags" from the data; it does not name the writer.

## 2. The probe — `DarkwatchParticleEmitProbe`

**Hook point:** entry of `sub_001C6AEE` (`x86_recomp.55.cpp`, right after `mov ebp, esp`, so `ctx.ebp` is the function's frame), using the exact `X86_SAVE_FLAGS()` pattern of the existing `DarkwatchPowerViewProjection` hook (`x86_recomp.56.cpp:17710-17711`).

**Declaration:** `generated/game/x86_recomp_shared.h` (alphabetical, between `DarkwatchObserveYaw` and `DarkwatchPauseLiveStatus`) and `src/common/graphics_camera.h`.
**Definition:** `src/game/graphics_camera.cpp` (after `DarkwatchPowerViewProjection`).

**What it records** (into plain host globals; game thread writes, render thread reads):

| Field | Source | Meaning |
|---|---|---|
| `emitter` | param_1 = `[ebp+0x08]` | emitter struct pointer (identifies which emitter built) |
| `pos[3]` | float3 at `[emitter+0x3CC]` (first entry of the position array) | first particle's world position |
| `mtx` | param_3 = `[ebp+0x10]` | transform matrix pointer (0 = camera-only, no matrix) |
| `mt[3]` | 3 floats at `mtx+0x30` (when mtx != 0) | matrix translation (D3D row-major, row 3) |
| `calls` | atomic counter, +1 per build | how many billboard builds since the last log |

**Guards (a bad pointer logs zeros, never a crash):** `Span(base, ctx.ebp, 0x14)` must hold (stack frame committed); `Field(base, emitter, 0x3CC, ...)` checks the field is committed; `Span(base, pos_array, 12)` and `Span(base, mtx+0x30, 12)` check the reads; non-finite floats are sanitized to 0. The probe never writes guest memory. The `calls` counter is `std::atomic<uint32_t>` and is reset by the log (`exchange(0)`); the other fields are 4-byte aligned (single-copy on ARM64) and the log sanitizes on read.

## 3. The `emit:` line

**Function:** `LogEmitterDiag(const State& s)` in `native/vulkan.cpp`, called once per render pass next to `LogCameraDiag()` (after the kTs* constexpr block — see build note below).

**Format (literal, so it appears in `strings`):**

```
emit: em=%08X ep=(%.4g,%.4g,%.4g) mtx=%08X mt=(%.4g,%.4g,%.4g) cam=(%.4g,%.4g,%.4g) n=%u
```

- `em` — emitter pointer; `ep` — first particle world position; `mtx` — matrix pointer (0 = none); `mt` — matrix translation; `cam` — camera world position from the render state's view matrix (`State.transforms[kTsView]`, kTsView=2; D3D row-major, camera pos = −(t·Rᵀ)); `n` — billboard builds since the last line.
- **Throttle:** 1×/s of session time (`std::chrono::steady_clock`, same pattern as `cam:`/`fog:`).
- **Sanity anchor:** when the dust is at the player's feet / beside the train, `ep` should be near `cam` (a few units). If `cam` comes out mirrored or absurd, the view-matrix sign convention is wrong — say so in the analysis, don't silently trust it.

## 4. The `aim: draw` bbox — `Ghost3dBbox`

**Function:** `Ghost3dBbox(const State& s, const Assembled& a, int& x0, int& y0, int& x1, int& y1)` in `native/vulkan.cpp` (after `GhostPretransBbox`, whose vertex-reading paths it mirrors). The `Assembled` struct lives in `sdk/runtime/gpu/vertex.h:35`.

- Projects up to 256 vertices through world×view×projection (the same matrices `FillTransformConstants` uses: `wv = world·view`, `wvp = wv·proj`, row-major `MatMul`), then maps NDC to guest pixels with the viewport: `sx = (ndc.x+1)/2·vp.w + vp.x`, `sy = (1−ndc.y)/2·vp.h + vp.y` (D3D NDC, y up → guest pixels, y down).
- Reads register 0 (position) from `a.vertices` (converted path: `vertex_count·regs·4` floats) or the raw guest buffer (`vb.src + v·stride + e.offset`), accepting `R32G32B32_FLOAT`/`R32G32B32A32_FLOAT` only.
- Vertices behind the camera (w ≤ 0) are skipped; non-finite values are skipped; if nothing projects, returns false and the line keeps `3d=1` with no bbox.
- **Wiring:** computed only after `SampleAim` passes (inside the `if (ahit && SampleAim(...))` block), so the cost is paid only for logged lines; appended as `3d=1 bbox=x0,y0,x1,y1` (guest 640×480 coords). Pretransformed draws already carried `bbox=` from the ghost rule and are untouched.
- **Caveats:** correct for fixed-transform draws (the standard 3D shader); a custom VS that transforms vertices itself would give a wrong bbox — the line still carries tex/vhash so the analysis can tell. For indexed draws the bbox covers every vertex in the buffer (a superset, same as the ghost rule).

## 5. Decision table for the next log

| Observation in the log | Verdict |
|---|---|
| `ep` trails `cam` along the direction of travel with a consistent lag (ep trajectory = cam trajectory delayed ~1 frame), while `mt` ≈ `ep` | **Candidate 4 PROVEN** — the emitter is fed a stale matrix/position. Next step: find the writer of `[emitter+0x3CC]` / the emitter update tick. |
| `mt` differs from `ep` by a large offset while `cam` is near `ep` | param_3 is the wrong/stale matrix — the builder's transform input is the culprit, not the position array. |
| `ep` ≈ `cam` + small constant offset, `mt` ≈ `ep`, no lag | **Candidate 4 DEAD** — the emitter position is fine at build time. Next suspects: the billboard construction itself (center/corner math in `sub_001C6AEE`) or the volumetric path `sub_001FF4CC` (not probed here). |
| `mtx` == 0 always | param_3 is never used for these emitters — the transform is camera-only; the displacement must come from the position array or the billboard math. |
| `n` == 0 the whole session (no `emit:` builds) while dust is visible | The visible dust does NOT go through the billboard builder — it is the volumetric path `sub_001FF4CC` (or another path); v26 needs a probe there. |
| `aim: draw` with `bbox=` covering a large area, bottom-left (y1 near 480, x0 near 0) | **White stain identified by position** — cross the bbox with the texture (tex/vhash) to name the object. |

## 6. Honest limits

- The probe records the **last** emitter build before each 1 Hz tick; if several emitters build per frame, only the last is logged. The emitter pointer identifies which one, but a fast switch can mix frames — read the trajectory over seconds, not a single line.
- `cam` is the render-thread view matrix at tick time, not necessarily the same frame as the probe — a 1-frame skew is possible. Same remedy: trajectory, not single lines.
- The first particle's position is representative of the emitter's origin, not the whole cloud (up to 0x200 particles per call).
- The emitter update (writer of `[emitter+0x3CC]`) was not decompiled — see §1.
- The volumetric path `sub_001FF4CC` is NOT probed.
- `Ghost3dBbox` is wrong for custom-VS draws (see §4).
- The session that produced the v24 verdict was ~70 s of cemetery gameplay — the camera verdict is level-independent, but the dust itself was not captured there; the train/horseback dust still needs a session with it visible.

## 7. What changed (scope)

Only 5 files (all with today's mtime 21:45–21:46):

| File | Change |
|---|---|
| `native/vulkan.cpp` | `Ghost3dBbox`, `LogEmitterDiag` + call site, aim-block bbox, `#include "graphics_camera.h"` |
| `src/game/graphics_camera.cpp` | `DarkwatchParticleEmitProbe` + `DarkwatchParticleEmitSample` + `g_emit_probe` |
| `src/common/graphics_camera.h` | probe + `EmitProbeSample` declarations |
| `generated/game/x86_recomp.55.cpp` | hook call at the entry of `sub_001C6AEE` |
| `generated/game/x86_recomp_shared.h` | probe declaration |

Untouched: launcher (layouts, `LauncherActivity.java`, manifest launcher config), `touch.cpp`, `main.cpp`, `mixer.cpp`, `d3d8.cpp`. All v23/v24 diagnostics intact (`cam:` 1×/s, `fog:` 1×/s, `aim: on/off`, `aim: draw`, `ghost: draw` with 60 s re-arm, `effect: draw/target/vs src/ps src`) and the v22 skip working. Prior fixes preserved: v16 BackBufferScale/ScreenSpaceOffset (`d3d8.cpp:387-392`, verified present), v18 audio step (`mixer.cpp:746`, `double step = v.applied_step;`, verified present), v17 FPS/editor/tap routing, v9 Look, v6 log flush, v12 launcher manifest fix.

**Build note:** the first build failed — `LogEmitterDiag` was placed next to `LogCameraDiag`, but `kTsView`/`kTsWorld`/`kTsProjection` are defined later in the file (`vulkan.cpp:1117-1120`, with `FillTransformConstants`). Moved `LogEmitterDiag` to right after that constexpr block; rebuild succeeded in 15m 53s. No other build incident (proxy OK, Temurin 17 JDK, no Gradle lock, no quota issue).

## 8. Verification (done by me, before reporting)

- `apksigner verify --print-certs` exit 0, cert SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` (project keystore; the no-suffix `app-release.apk` was NOT delivered).
- `aapt2 dump badging`: package `com.cowkillers.darkwatch`, versionName `3.3`, versionCode `1794865709` (> 1794857056).
- Ship gate (`llvm-nm -D` on the extracted `libmain.so`, full NDK path): 509 undefined, **0 with a project prefix** (`fps60_`, `settings_`, `rt_`, `larecomp`, `adrenotools`, `Java_`, `hook_`) — PASS.
- Proof strings in `libmain.so` (via `strings`): `emit:` ×1 (NEW), `bbox=` ×2 (pretrans path + new 3D path), `cam: world=` ×1, `fog: start=` ×1, `aim: on` ×1, `aim: off` ×1, `aim: draw` ×1, `effect: attenuated` ×1, `effect: draw` ×1, `ghost: draw` ×1, `audio: voice rate=` ×1, `EDIT CONTROLS POSITION` ×1, `movie: dev96C=` ×1, `movie: quad submitted` ×1, `HRTF spatial table installed` ×1, `input: touch guest_port=` ×1.
- `touch::LookActive()` (T) and `touch::AddLook(float, float)` (T) defined in the demangled dynamic table.
- Manifest: LauncherActivity `configChanges` 0x2274, DarkwatchActivity 0x2ff4.
- Launcher files byte-identical to pre-v11: `layout/activity_launcher.xml` `2db603cd…`, `layout-land/activity_launcher.xml` `38621818…`, `LauncherActivity.java` `96083b3d…`.
- Verified copy byte-identical at `build/verify/v25/app-release-signed.apk`.

## 9. Test instructions for the user

1. Install v25 over v24 (no clean install needed — same signature).
2. Play into the **train section with the dust visible** (or the horseback section), keep playing **~30 s** with the dust in view.
3. **HOLD aim on the white stain for several seconds** (not just a tap — the v24 holds were 0.11 s taps).
4. Send the new log. The `emit:` lines (1×/s) and the `aim: draw` lines with `bbox=` decide candidate 4 and name the stain — see the decision table in §5.
