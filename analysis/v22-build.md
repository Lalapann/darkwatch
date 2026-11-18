# v22 — D955F world effect DISABLED (factor 0)

## 1. What changed and why

The session-16 log (v21 diagnostic) proved the stain is the D955F world
effect working as the game asked: the sampled target is the correct
previous frame (123/133 `effect: draw` lines stale=1, fb=0), the shader is
the game's own (VS vhash A55F7ED6792FDB7C, PS phash CBAC679C6BE40124 —
screen-space UVs from the vertex screen position, PS output RGB = texel ×
diffuse × 2, A = texel alpha × diffuse alpha × 2, SRC_ALPHA/INV_SRC_ALPHA
blend). There is NO host bug in the front-buffer path; the attenuation is a
DESIGN decision by the user, not a bug fix.

The user first approved halving the strength (0.5), then — before the build
finished — changed it to 0: **disable the effect entirely**. This build
implements factor 0. No 0.5 build was produced or delivered.

## 2. Where the 0 is applied (only `android/native/vulkan.cpp`)

Two edits, both in `Draw()`'s neighbourhood:

### a. The PS hash constant — `vulkan.cpp:3009`

```cpp
constexpr uint64_t kEffectPHash = 0xCBAC679C6BE40124ull;
```

Next to the existing `kEffectVHash` (0xA55F7ED6792FDB7C). Both hashes come
from the session-16 log (`effect: vs src begin vhash=…`,
`effect: ps src begin phash=… pkey=4F62FC3940BFF2DF`).

### b. The draw skip — `vulkan.cpp:3776-3793`, in `VulkanBackend::Draw()`

Placed immediately after the v21 `effect: draw` diagnostic block and
immediately before `// the rendering` / `BeginRender(...)`:

```cpp
if (sh.vh == kEffectVHash && sh.ph == kEffectPHash) {
    static bool attenuated_logged = false;
    if (!attenuated_logged) {
        attenuated_logged = true;
        LOGI("effect: attenuated 0");
    }
    return;
}
```

### Why this place, and why it only affects this shader pair

- **Both hashes are known here.** `sh.vh` is set by `EnsureVertexShader`
  (via `Module()`, which hashes the compiled VS SPIR-V) and `sh.ph` by
  `EnsurePixelShader` (same, for the PS) — both run earlier in `Draw()`.
  Gating on the pair (vhash AND phash) means no other draw can match: the
  pair uniquely identifies this VS+PS combination, and the session-10/16
  logs show this pair only on the effect draws.
- **The PS source is untouched.** No string patch, no shader edit — so
  `phash` stays CBAC679C6BE40124 and the v21 diagnostics keep identifying
  the pair by the same hashes. The alternative considered (patching
  `r0.a = aba;` → `r0.a = aba * 0.5;` in the generated PS) was abandoned
  when the factor changed to 0: skipping the draw is cleaner than scaling
  an alpha to zero, and it also skips the pipeline work for the draw.
- **The skip is after `Set()` and before `BeginRender()`.** Returning
  here is safe: no render pass is active yet, nothing has been drawn.
  `Set()` only allocates/writes a descriptor set (cached per frame by
  key, pools grow on demand), and the vertex/index uploads before it just
  stage data in the ring buffer. The `drawn`/`frame` marking of the render
  target happens after the skip point, but the backbuffer is drawn into by
  ~180 other draws per present, so its marking is unaffected.
- **All v21 diagnostics still run.** The `effect: draw` line,
  `DumpEffectShaders` (the one-time VS+PS source dump) and the arming of
  the deferred `effect: target` readback all happen in the block just
  above the skip, so the next log still shows the effect draws being
  identified — and now skipped. The `ghost: draw` diagnostic is untouched
  and runs before the skip as well.

## 3. What the next log must show

- `effect: attenuated 0` — exactly once per session, on the first skipped
  effect draw. This is the proof the shipped build has the disable active.
  If this line is absent, the disable did not take (e.g. the hashes
  changed).
- `effect: draw` lines continue (same format, same vhash/phash) — the
  draws are still identified, now followed by the skip. Their `stale`/`fb`
  values are unchanged in meaning.
- `effect: target` lines continue (the deferred readback still runs) —
  they show what the effect *would* have sampled.
- No other draw is affected: the `ghost: draw` lines must show the same
  textures/shaders as before, minus the effect's own draws (which no
  longer reach the render pass).

## 4. Honest acceptance note

The visual result — the stain gone completely — can only be confirmed by
the user's test on the device. What this build guarantees by construction
is that the effect draw contributes nothing to the frame: the draw returns
before `BeginRender`, so no pixel of the previous-frame composite is ever
written. If the stain is still visible in the next test, it is NOT this
effect (the session-16 mechanism would be wrong, and the log would have
to be re-read). If the game looks flat without the effect in scenes where
it was meant to be visible (a dream/vampire moment), the factor reverts —
the change is one `if` in `Draw()` plus one constant, trivial to remove or
to retune (e.g. back to 0.5 via a PS alpha scale instead of a skip).

## 5. Scope verification (only `vulkan.cpp` changed)

- `native/vulkan.cpp` modified 16/11 16:52 (this build).
- Untouched: `src/d3d/d3d8.cpp` (v16, 11:47 — BackBufferScale ×6,
  `0.53125` ×2 confirmed in source), `src/sound/mixer.cpp` (v18, 13:13 —
  `double step = v.applied_step;` at :746), `native/touch.cpp` /
  `src/game/graphics.cpp` (v17, 12:38 — FPS `height = 28 * scale` at
  graphics.cpp:367), `native/main.cpp` (v6, 01:32), `AndroidManifest.xml`
  (v12). `sdk/runtime/gpu/shaders.cpp` untouched (the PS generator was
  not modified — the disable is a draw skip, not a shader change).

## 6. Build & verification (done by me)

- **APK:** `app-release-signed.apk` — **53,040,765 bytes**, SHA-256
  `d53a299930a96077aee523d1c2242e66a3818ff95b7cc9e019be75b3107eba01`,
  versionName **3.0**, versionCode **1794847984**, package
  `com.cowkillers.darkwatch`
- **Signing:** `apksigner verify` exit 0 on the `-signed` file, cert
  `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8`
  (project key). The no-suffix `app-release.apk` is again signed with a
  DIFFERENT cert — this time `10baae6abf49e521fb11f14528f0298eacb6169d4e921baa51b87321d06f0ec0`
  (v19–v21 it was `9e9f8f10…`; the daemon's key keeps varying) — not
  delivered, only the `-signed` file is valid.
- **Ship gate PASS:** full-path `llvm-nm -D` on extracted `libmain.so`:
  **509** undefined symbols, **zero** project-prefix symbols.
- **Proof strings in `libmain.so` (all present):** `effect: attenuated`
  ×1 (NEW), `effect: draw` ×1, `effect: vs src` ×3 (begin/line/end),
  `effect: ps src` ×3 (begin/line/end), `effect: target` ×1,
  `ghost: draw` ×1, `audio: voice rate=` ×1, `EDIT CONTROLS POSITION` ×1,
  `movie: dev96C=` ×1, `movie: quad submitted` ×1,
  `HRTF spatial table installed` ×1, `input: touch guest_port=` ×1.
  `touch::LookActive()` / `touch::AddLook(float, float)` defined (T,
  demangled with `-C`).
- **Manifest:** LauncherActivity configChanges `0x2274`,
  DarkwatchActivity `0x2ff4`. **Launcher hashes = pre-v11 values** (all
  three match).
- **Prior fixes verified intact in source:** v16 d3d8.cpp, v18 mixer.cpp,
  v17 graphics.cpp/touch.cpp (see §5).

## 7. Build incidents

- First attempt failed on the Gradle journal-cache lock (another Gradle
  instance, PID 21350, held `/home/hatch/.gradle/caches/journal-1`) —
  fixed with `./gradlew --stop` (2 daemons stopped), the known remedy.
- Second attempt failed in 17 s on my own mistake: the versionCode file
  contained `versionCode=1794847984` (with the key) and was passed as
  `-PversionCode=versionCode=1794847984`. Rebuilt with the bare number.
- Rebuild: `BUILD SUCCESSFUL in 50s`. Proxy OK, system Java present, no
  TLS/CA issue, no quota blow.

## 8. Files

- Report: `~/workspace/darkwatch-android/analysis/v22-build.md` (this file)
- Verified APK copy (byte-identical, same SHA-256):
  `~/workspace/darkwatch-android/build/verify/v22/app-release-signed.apk`
- Deliverable in place:
  `~/workspace/darkwatch-android/android/app/build/outputs/apk/release/app-release-signed.apk`

## 9. Test instructions for the user

Install over v21, play into the cemetery until the stain used to be
visible, walk with the camera moving for several seconds, send the new
log. Expected: the stain is gone completely; the log shows
`effect: attenuated 0` once, `effect: draw` lines continuing (draws
identified, then skipped), and no other change in the `ghost: draw`
picture.
