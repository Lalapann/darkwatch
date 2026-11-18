# v20 — ghost diagnostic, fixed (diagnostic only)

**Build:** 16/11/2026 ~11:47 -03. versionName **2.8**, versionCode **1794840185**.
**APK (verified, `-signed` only):** `app-release-signed.apk`, **53,036,669 bytes**,
SHA-256 `b872d0c193c7093ac8d5b3050cc1e26ecf4db27d05ae035d2311f3bf28de645b`,
package `com.cowkillers.darkwatch`.
`apksigner verify` exit 0, cert `f2863c0f…54553fd8` (project key).
Verify copy (byte-identical): `~/workspace/darkwatch-android/build/verify/v20/app-release-signed.apk`.
My extraction: `~/workspace/darkwatch-android/android/app/build/verify/v20/`.

**Scope: ONLY `android/native/vulkan.cpp` changed.** No rendering behavior change.
All prior fixes verified intact in source (see below).

## What changed (vulkan.cpp only)

1. **Exclusion of the known intro/menu textures** — in `Draw()`, right before the
   `ghost: draw` log point (~:3650-3658):
   ```cpp
   if (hit) {
       uint32_t t0 = stages.tex_addr[0];
       if (t0 == 0x82EA3080u || t0 == 0x82BA3080u || t0 == 0x82EE3080u || t0 == 0x82FC4100u)
           hit = false;
   }
   ```
   The skip happens **before** `SampleGhost()` is called, so these textures never
   consume throttle or cap budget. Excluded:
   - `0x82EA3080` — intro movie texture (1024x512)
   - `0x82BA3080` — menu movie texture (1024x512)
   - `0x82EE3080` — second movie texture (1024x512)
   - `0x82FC4100` — the 256x256 texture drawn right after the movie quad
2. **Cap raised 200 → 500 lines/session** — `SampleGhost()` (~:2939) and its
   comment (~:2877).
3. Everything else identical: region (guest x<288, y<240 of 640x480),
   pretransformed-bbox rule, 3D rule (background/sky candidate `zw=0` OR texture
   >=256x256; known limitation: a 3D draw with depth write ON and a small texture
   does NOT log), overlay skip via `s.presentation_overlay`, throttle 1 line per
   (texture+VS) per second, line format unchanged.

## The v19 failure this fixes

The v19 log (session 5, 12,047 lines, S23) showed the diagnostic never reached
gameplay: all 200 `ghost: draw` lines were consumed by intro/menu (11 s → 116 s)
— 102 lines the movie quad (82BA3080/82EA3080) + 94 lines the 256x256 overlay
(82FC4100, same 2D shader vhash 6300B8470C9AB3AB, no depth test, draw=1 right
after the movie quad). `rt=1` was 0 (the previous-frame effect does not draw in
that region during intro/menu). ZERO `ghost:`/`movie:` lines after 200 s — no
draw data for the gameplay where the stain actually appears (cemetery, whole
screen, moves when he walks). v20 spends the budget on gameplay draws.

## How to read the next log

- `ghost: draw` lines will now be **gameplay** draws in the left-sky region.
- `rt=1` + large texture → the draw samples a render target: the previous-frame
  effect (world-effect dispatch D955F) is the culprit.
- Sky texture (large, `zw=0`) → the sky itself is drawing wrong content.
- Small particle texture with `3d=1` → a particle stuck in camera/screen space.
- A **new** overlay texture will show under its own address (82FC4100 is excluded,
  so it cannot be the answer in this log — see the caveat below).
- **Caveat (honest):** the 82FC4100 exclusion is a hypothesis, not a certainty.
  It was only ever observed in intro/menu, always right after the movie quad.
  If the v20 log shows NO new draw in the region during gameplay, the next step
  is to re-enable 82FC4100 logging and check whether it is drawn during gameplay
  too (a persistent fullscreen overlay would be).

## Fullscreen-overlay investigation (read-only; no code changed)

Candidates for a whole-screen stain that moves when the player walks, from
`android/src/game/graphics_presentation.cpp` and the SDK shader code:

- **A — D955F world-effect dispatch (leading candidate).** The game's fullscreen
  world effects (RenderWare table 0x427740, function 0xD955F) are explicitly left
  OUTSIDE the presentation scope (`graphics_presentation.cpp:120,129`: "Leave the
  later D955F world-effect dispatch outside the scope"). The `Present()` helper
  notes "Effects sample the previous guest front buffer; keep native UI out of
  it." A world effect drawn with wrong UVs/texture during gameplay would be a
  whole-screen stain, and it moves with the camera because it samples the
  previous frame. **The v20 log WILL catch it** (rt=1, or a large texture, 3d=1).
- **B — Fullscreen fade/dimmer sprites.** `sub_001ED841` (`graphics_presentation.cpp`):
  "Native warnings and loading transitions dim the full display. Their untextured
  black sprites extend beyond the centered frame/profileIcon" and "Title backdrops
  and pause scrims cover the display". If one of these fires during gameplay with
  wrong alpha, the whole screen darkens. **The v20 log WILL catch it** (a
  pretransformed quad whose bbox covers the region).
- **C — Fog (the "log shows nothing" candidate).** Fog is NOT a draw: it is baked
  into every 3D draw's shader (`sdk/runtime/gpu/shaders.cpp:95-98,244,839,858,897` —
  `fogfactor()` from `fogp` (start/end/density/mode) and `fogcolor`, applied as
  `outc = lerp(fogin.rgb, r0.rgb, fogin.a)`). The fog option exists
  (`common/options.h:25: bool fog = true`), and the host passes FogColor through
  (`src/d3d/d3d8.cpp:767`). If the fog constants are wrong (density too high, fog
  color too dark), the whole screen hazes — and it "moves when he walks" because
  fog is distance-based (view-dependent). **The v20 log will NOT catch this** (no
  separate draw; every draw looks normal). If the v20 log is clean, fog constants
  are the next suspect — they need a separate diagnostic dumping `fogp`/`fogcolor`
  per draw.
- **D — Cutscene borders / ScreenMaskEffect.** The border effect
  (`graphics_cinematic.cpp:187-210`, `DarkwatchCinematicBorderProjection` /
  `DarkwatchHideCinematicBorder`) draws via `ScreenMaskEffect::Draw` but only
  during cinematics (phases 1/2/3) — not during gameplay. Unlikely to be the
  stain. The 82FC4100 texture (drawn right after the movie, no depth test) may be
  a mask/border texture, which is why it is excluded in v20 — see the caveat above.
- **No damage vignette exists in the host code** (grep for vignette/damage
  overlay/blood screen: zero hits) — there is no dedicated vignette overlay to
  suspect.

## Prior fixes verified intact in source

- v16 `src/d3d/d3d8.cpp`: BackBufferScale block (:387-391), `0.53125` (:728-731).
- v18 `src/sound/mixer.cpp`: `double step = v.applied_step;` (:746).
- v17 `src/game/graphics.cpp`: FPS `height = 28 * scale` (:367), EDIT CONTROLS
  POSITION button (:807); `native/touch.cpp`: FINGER_DOWN host-page guard (:1214).
- v12 manifest: LauncherActivity line 41 configChanges without
  `orientation|screenLayout|screenSize|smallestScreenSize`; DarkwatchActivity
  line 55 full set.
- v6 `native/main.cpp`: `setenv("XBE_SESSION_LOG", "1", 1)` (:382).
- v9 Look: `touch::LookActive()` / `touch::AddLook(float, float)` defined (T) in
  libmain.so.
- mtimes: only `native/vulkan.cpp` is 2026-11-16 14:40 UTC (just edited);
  d3d8.cpp 11:47, mixer.cpp 13:13, graphics.cpp/touch.cpp 12:38, main.cpp 01:32,
  manifest 09:16 — all their historical values.

## Verification (all with absolute paths)

- `apksigner verify --print-certs` on the `-signed` file: exit 0, cert
  `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8`.
- **Ship gate PASS:** full-path `llvm-nm -D` on extracted libmain.so: **509**
  undefined ` U ` symbols, **zero** project-prefix symbols
  (fps60_/settings_/rt_/larecomp/adrenotools/Java_/hook_).
- **Proof strings in libmain.so (all ×1):** `ghost: draw`, `audio: voice rate=`,
  `EDIT CONTROLS POSITION`, `movie: dev96C=`, `movie: quad submitted`,
  `HRTF spatial table installed`, `input: touch guest_port=`.
- **Manifest (aapt2 dump xmltree, APK first):** package
  `com.cowkillers.darkwatch`, versionCode **1794840185**, versionName **2.8**,
  LauncherActivity configChanges **0x2274**, DarkwatchActivity **0x2ff4**.
- **Launcher hashes = pre-v11 values:** activity_launcher.xml
  `2db603cdac4c638abf1186d5445f37718d2e6c6a317d7077853615be4f0a089d`,
  layout-land
  `38621818ff170c11eb74f5a5d64e58435f8079bcf0a71d16ca581dd58914e959`,
  LauncherActivity.java
  `96083b3d0df46a7278351d38b73d5162708fadca8100a42cee6e2dc0acd6a75a`.
- **The no-suffix `app-release.apk` is again signed with the WRONG key**
  (cert `9e9f8f10…`, same as v19) — it was NOT delivered; only the `-signed`
  file (project key) is valid.

## Build incidents

- First build attempt failed on a Gradle journal lock held by a live daemon
  (PID 17571, up 13 min, 1:07 CPU — idle, from an earlier build). Fixed with
  `./gradlew --stop` (2 daemons stopped) and a rebuild: `BUILD SUCCESSFUL in
  1m 11s`.
- Proxy OK (127.0.0.1:8888 alive), system Java present, no TLS/CA issue, no
  quota blow.
- Build command: `./gradlew assembleRelease -PversionCode=1794840185
  -PversionName=2.8` (GRADLE_USER_HOME=/home/hatch/.gradle,
  GRADLE_OPTS="-Djava.net.preferIPv4Stack=true").

## Test instructions for the user

Install over v19 (S23 or Poco), play into the cemetery until the stain is
visible, keep walking with it on screen for several seconds, send the new log.
The `ghost: draw` lines will now be gameplay draws — see "How to read the next
log" above.
