# v21 — D955F world effect: investigation + targeted diagnostic

**Status: built, verified, NOT delivered to the user (parent verifies first).**
**Scope honored: only `android/native/vulkan.cpp` changed. No rendering behavior change. No fix applied in v21 — investigate and diagnose; the fix gets its own approval.**

## 1. What v20 proved (recap)

Session 10 (v20 log, S23): 493/500 `ghost: draw` lines are gameplay draws; the 4 intro/menu textures are fully excluded. During gameplay (98.8s→125.3s) the game draws quads sampling TWO 640x480 render targets (`83EC4000`, `83D98000` — the previous-frame front buffer, ping-pong) with the SAME shader (vhash `A55F7ED6792FDB7C`, phash `CBAC679C6BE40124`), alpha blend (770/771), depth test+write ON, late in the present (draw 150–183), 66 `rt=1` lines total, ALL in gameplay. Plus a blur downsample chain (640×480 → 384×248 → 192×128 → 128×72, 2D shader, additive blend). Mechanism: the D955F world effect composites the previous frame over the current frame fullscreen; the camera moves as the player walks, so the previous frame is shifted — a stain covering the whole screen that moves with walking. Open question v21 had to answer: WHY is it a visible stain on Android (stale target? alpha too strong? UVs wrong?).

## 2. Investigation findings (read-only)

### 2.1 The effect shader (vhash A55F7ED6792FDB7C / phash CBAC679C6BE40124)

- `sh.vh` is the hash of the COMPILED shader module (set in `EnsureVertexShader` from `shader_src_[vkey]`), and `sh.vkey` is `VertexKey()` = `Hash(decode, seed)` with `seed = s.vs->hash ^ a.regs` for a programmable VS (`vulkan.cpp:854-887`, `2720`, `2739`). `sh.ph` is the hash of the compiled pixel module from `Hash(&pk, sizeof(pk))` (`:3487`).
- **Honest limit: the guest VS program CANNOT be identified from the hash alone in code** — the hash is of the compiled SPIR-V, not of the guest program bytes. The v21 diagnostic dumps the generated VS+PS HLSL source once per session (`effect: vs src` / `effect: ps src`), so the next log identifies the shader by source, not by hash. What the v20 log does say: the draw is 3D (`pretrans=0`), depth test+write ON, alpha blend, late in the present — a world-pass post-process quad, not a 2D overlay.
- The downsample chain uses a DIFFERENT shader (vhash `6300B8470C9AB3AB` — the generic 2D VS, the same one the movie quad uses), so it is a separate effect (bloom, §2.4), not the A55F effect. The `effect:` diagnostic filters on the A55F hash only; the ghost diagnostic keeps covering the downsample draws.

### 2.2 The front-buffer path (Vulkan backend) — where a stale target could come from

- **Targets are keyed by guest address** (`TargetMapKey(data, depth)`, `vulkan.cpp:1065`) and persist in `targets_`. `ReleaseOldTextures()` sweeps only the `textures_` map (regular textures, idle 600 frames) — **render targets are NOT swept by age**, so a front-buffer target is not dropped for being old.
- **A new target starts cleared (black)** (`EnsureTarget`, `:2554-2564`). A target is recreated when its guest size changes (`:2540-2541` — `ReleaseTarget` + new). The host image size is `guest × render scale` (`:2546-2547`), so **a render-scale change recreates every target, and the recreated front-buffer target is BLACK until the game renders a full frame into it**. Session 55 already showed a mid-session render-scale change (2.273 → 4.500 at 271.610 s). This is a real staleness vector — but it is transient (one frame) unless the scale keeps changing.
- **`BindTargetTexture` (`:2762+`)**: when a draw samples a target, two cases. (a) **Feedback** (`&t == draw_rt_`, the target being rendered to): `Feedback(t)` (`:2633-2645`) copies `t.img` → `t.fb` **on EVERY call** — a fresh snapshot of the target as drawn so far this frame, not a stale copy. (b) **Non-feedback** (a different target, the normal case for the previous-frame effect): the target's own image is sampled after `Transition(t.img, SHADER_READ_ONLY_OPTIMAL)`. Its content is whatever was last rendered into it.
- **The game ping-pongs two front buffers** (83EC4000 / 83D98000, 27 lines each in the v20 log). The effect samples the one presented last frame. Correct behavior = that target was drawn into last present (stale=1).
- **D3D12 comparison** (`sdk/runtime/gpu/d3d12.cpp`): `Feedback()` (`:1872-1889`) also copies per call (from a `read` resource after a resolve — comment at `:2045`: "Feedback itself resolves once before making the immutable copy"), and sampled targets are bound via SRVs (`:1803`, `:1862`). **No smoking-gun divergence was found in the feedback path itself** — both backends snapshot per call. The divergence, if any, is in WHAT the target contains when sampled, which is exactly what the v21 diagnostic measures (frame index + content signature). The D3D12 backend shares the same `PixelHlsl`/`MakePixelKey` shader generation, so the shader source is backend-independent.

### 2.3 The D955F dispatch

- `sub_000D955F` (`android/generated/game/x86_recomp.25.cpp:19051-19122`): calls `[eax+0x38]` (a visibility/active check — returns early if 0), then `sub_001EC5F4` (the orthographic draw), then `sub_0001A721` twice to get two render lists and iterates them calling `sub_00012A02` + `sub_001D9A6D` per entry. It is a RenderWare-style "render the world's render list" function.
- **No direct callers exist in the generated code** — it is invoked through the object table (`graphics_presentation.cpp:120`: `table == 0x427740 && UiRead(base, table + 0x30) == 0xD955F`), i.e. a render callback stored in a vtable-like table, not a direct call. That is why a grep for callers finds nothing.
- **Active during gameplay only** (v20 log: all 66 `rt=1` lines are in gameplay, 98.8–125.3 s, right after the 91.6 s Character fallback; zero in intro/menu/characters). Gated by the `[eax+0x38]` check.

### 2.4 The blur downsample chain (separate effect)

- 640×480 → 384×248 → 192×128 → 128×72, generic 2D VS, additive blend (1/1), no depth, viewport 384×248 on the first downsample. This is the **bloom/glow blur**: `options.h:24` — `bloom` defaults to `true` ("the glow added over bright parts of the frame"), and `GlowComposite()` (`vulkan.cpp:3433`) skips the final composite **only when bloom is OFF** — so with the default ON, the chain runs. Which guest function drives the downsample was not identified by name (the downsample draws use the generic 2D VS, same as the movie quad); it is a separate effect from the A55F composite and the ghost diagnostic keeps logging it.

### 2.5 What the effect is in the original game — NOT proven

- The PC repo docs contain **no mention of "motion blur"** (`xbexbe/docs/` grep: nothing). The only "blur" in `xbexbe/src/` is `scene_blur` (`game_info.cpp:49-50`), which is the **weapon-wheel blur** — a different effect. So the A55F effect's identity (motion blur? frame-blend? another post-process?) is **not established from the PC sources**. What is established: it samples the previous frame and composites it with alpha blend — consistent with a motion-blur / frame-blend style post-process, but that is an inference, not a proven identity. **The `effect: ps src` dump in the next log settles it** (what it samples, how it computes alpha).
- What alpha/strength it should have is likewise unknown from code — the blend is SRC_ALPHA/INV_SRC_ALPHA, so the strength comes from the PS output (or vertex color). The PS source + the content signature will show whether the alpha is reasonable.

## 3. What v21 changes (only `native/vulkan.cpp`)

### 3.1 Target frame tracking

- `Target` gains `uint64_t frame = ~0ull` (`:545`) — the last present the GPU drew into it (`~0` = never drawn / freshly cleared). Set in `Draw()` alongside `drawn = true` (`:3672-3673`).
- `DrawTextures` gains `Target* tgt[4]` (`:604`), set in `BindTargetTexture` (`:2766`) — the bound render target per stage, so the diagnostic uses the exact Target the bind used (no second map lookup).

### 3.2 `effect: draw` (in `Draw()`, after the ghost block)

Fires for draws sampling a render target with the effect VS hash (`stages.rt[0] && stages.tgt[0] && sh.vh == 0xA55F7ED6792FDB7C`), regardless of `presentation_overlay` (the hash alone identifies the effect). Throttled 1 line per target per second, cap 200/session (shared with `effect: target`).

Line: `effect: draw tex=%08X texwh=%ux%u tgtframe=%llu presents=%llu stale=%lld fb=%d draw=%u vp=%d,%d,%d,%d blend=%u/%u/%u/%u zen=%u zf=%u zw=%u <uv>`

- `tgtframe` / `presents` / `stale`: `stale = presents - tgtframe` (`-1` if never drawn). `fb=1` means the sampled target IS the current backbuffer (a feedback draw).
- `uv` comes from `MovieUvText` (same helper as `movie: draw`; reports `uvreg=absent` when the UV register is not present — safe for any draw).

### 3.3 `effect: vs src` / `effect: ps src` (once per session)

`DumpEffectShaders()` follows the v11 `DumpMovieVsSrc` pattern: regenerates the VS HLSL (`VertexHlsl`, with the Points wrap) and the PS HLSL (`PixelHlsl(pk)`) and logs both line by line, with `begin`/`end` lines carrying vhash/vkey/regs/decode/prog/ghash/bytes (VS) and phash/pkey/bytes (PS).

### 3.4 `effect: target` (deferred readback in `Present()`)

At the end of `Present()` (after `Begin()` — a fresh command buffer, no render pass active), if an effect target was recorded and ≥1 s has passed, the target is read back at guest size (`CopySource` + `ReadBack`, the same pattern `Sync()` uses) and its mean R/G/B + black fraction are logged (same every-4th-pixel scan as `movie: decoded`):

Line: `effect: target tex=%08X tgtframe=%llu presents=%llu stale=%lld meanR=%.0f meanG=%.0f meanB=%.0f black=%.2f`

The target still holds the previous present's content here (the game rendered this present into the other backbuffer), so the readback is exactly what the effect sampled. Cost: one 640×480 readback per second (plus a `Submit(true,false)`, which re-begins the command buffer — the same pattern `Sync()` already uses mid-frame). Once per second, within the shared 200-line budget.

## 4. How to read the next log

| `effect: draw` / `effect: target` | Meaning | Next step |
|---|---|---|
| `stale=1`, `fb=0`, mean matches the current scene | Target is correct (true previous frame). The bug is in the shader's alpha/UVs — read `effect: ps src`. | Fix the shader/alpha (needs his decision — it changes the game's look). |
| `stale>=2` | Target is older than one frame — the stain is an old frame. | Target lifetime: find why the ping-pong is not advancing (or why the target was recreated and not refilled). |
| `stale=-1`, `black≈1.00` | Target never drawn / freshly cleared — the effect draws a black quad. | Target recreation (render-scale change) or the game never rendering into that buffer. |
| `stale=0`, `fb=1` | The effect samples the live backbuffer (feedback) — a same-frame smear. | Feedback path: the `fb` copy is fresh per call, so look at the shader's UVs/alpha. |
| `meanR/G/B` matches the MENU (bright, distinct colours) while in gameplay | The target is stale from the menu. | Same as `stale>=2`: target lifetime. |
| `effect: ps src` shows a constant/large alpha | The effect is at full strength by design. | Attenuation is a design decision, not a host bug — needs his call. |

Also confirm in the next log: `effect: vs src` shows what the VS outputs (oT0 UVs, oPos) and `effect: ps src` shows what the PS samples and how it computes alpha — together they name the effect (motion blur vs. something else).

## 5. Proposed fix — NOT implemented (needs its own approval)

No fix is implemented in v21. Candidate fixes per hypothesis (to be chosen once the next log proves the mechanism):

- **Stale target (`stale>=2` / `-1`)**: keep the front-buffer target alive across render-scale changes (or re-upload its content after recreation), so the effect never samples a cleared/old target.
- **Correct target, shader alpha too strong**: attenuating the effect changes the game's intended look — a design decision for him, not a host bug to fix silently.
- **Feedback (`fb=1`)**: depends on what the PS source shows; no fix proposed until the source is read.

## 6. Build & verification (done by me)

- **APK:** `app-release-signed.apk` — **53,040,765 bytes**, SHA-256 `8f7e7e30bca3e762c1d79f41ace749d4e8c7ea5b1abdc4c5a32b1ab27241d6da`, versionName **2.9**, versionCode **1794841576**, package `com.cowkillers.darkwatch`
- **Signing:** `apksigner verify` exit 0 on the `-signed` file, cert `f2863c0f…54553fd8` (project key). The no-suffix `app-release.apk` is again signed with the **wrong** cert `9e9f8f10…` — not delivered, only the `-signed` file is valid.
- **Ship gate PASS:** full-path `llvm-nm -D` on extracted `libmain.so`: **509** undefined symbols, **zero** project-prefix symbols.
- **Proof strings in `libmain.so` (all present):** `effect: draw` ×1, `effect: vs src` ×3 (begin/line/end format strings), `effect: ps src` ×3 (begin/line/end), `effect: target` ×1, `ghost: draw` ×1, `audio: voice rate=` ×1, `EDIT CONTROLS POSITION` ×1, `movie: dev96C=` ×1, `movie: quad submitted` ×1, `HRTF spatial table installed` ×1, `input: touch guest_port=` ×1. `touch::LookActive()` / `touch::AddLook(float, float)` defined (T, demangled with `-C`).
- **Manifest:** LauncherActivity configChanges `0x2274`, DarkwatchActivity `0x2ff4`. **Launcher hashes = pre-v11 values** (all three match).
- **Prior fixes verified intact in source:** v16 d3d8.cpp (BackBufferScale ×6, `0.53125` ×2), v18 mixer.cpp (`double step = v.applied_step;` at :746), v17 graphics.cpp/touch.cpp (FPS `height = 28 * scale` at :367, EDIT CONTROLS POSITION, FINGER_DOWN guard), v12 manifest, v6 log flush (`XBE_SESSION_LOG` ×2 in main.cpp).
- **Scope verified by mtime:** ONLY `native/vulkan.cpp` changed (15:05); d3d8.cpp (v16), mixer.cpp (v18), touch.cpp/graphics.cpp (v17), main.cpp (v6), AndroidManifest.xml (v12) all untouched.

## 7. Build incidents

- None. Proxy OK (8888), system Java present, no TLS/CA issue, no quota blow, no daemon lock. `BUILD SUCCESSFUL in 37s`.

## 8. Files

- Report: `~/workspace/darkwatch-android/analysis/v21-build.md` (this file)
- Verified APK copy (byte-identical, same SHA-256): `~/workspace/darkwatch-android/build/verify/v21/app-release-signed.apk`
- Deliverable in place: `~/workspace/darkwatch-android/android/app/build/outputs/apk/release/app-release-signed.apk`

## 9. Test instructions for the user

Install over v20, play into the cemetery until the stain is visible, keep walking with it on screen for several seconds, send the new log. The `effect: draw` lines (stale/fb/UVs), the `effect: target` lines (mean/black) and the one-time `effect: vs src` / `effect: ps src` dump will say which row of the §4 table applies — and that decides the fix.
