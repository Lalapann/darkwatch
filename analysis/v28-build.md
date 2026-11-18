# Darkwatch v28 — build report (2026-11-18)

## Identity (verified by me before delivery)
- **versionName 3.6**, **versionCode 1795019232** (fresh Unix timestamp, > 1795016894)
- **APK:** `build/verify/v28/app-release-signed.apk` — **53,053,053 B** (same byte count as v27, but SHA differs; libmain.so is 352 B larger — 46,028,800 vs 46,028,448 — so the new code is in the binary)
- **SHA-256:** `2961b7cabc931627d70430fc73b5fd033e8979d3e2f58db066bfc3ea5e6c26ed`
- **Signature:** apksigner verify exit 0, cert SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` (project keystore)
- **Badging:** package `com.cowkillers.darkwatch`, versionCode 1795019232, versionName 3.6
- **Build:** BUILD SUCCESSFUL on attempt 1 (1m 11s). No lock contention (lock free; no Saint Seiya process/Gradle running). Build log: `build/v28-build.log`.
- **Delivered:** 2026-11-18 ~13:30 -03, via chat (fits <100 MB), install over v27

## The fix (white stain — v27 did not work)
- **v27 verdict (see analysis/v27-test-log.md):** the near-plane skip FIRES (aimcam: skip= 0→3807) but the white stain persists in the user's video. The white's draws have huge/degenerate screen bboxes (e.g. 82F68D80 bbox=861,-16680,270234,213). The near-plane-straddle hypothesis is wrong or incomplete for the white. Also found: `aim: draw` logs EVERY draw including skipped ones, so the v27 log could not tell which draws were skipped.
- **v28 fix (only `android/native/vulkan.cpp` changed):**
  - `g_aimcam_bboxskip` (line 3163) — new cumulative counter for draws skipped by the bbox rule.
  - Skip-decision precomputation (lines 4107–4120) — computed once per draw during first-person aim, before the `aim: draw` block, so the log line and the skip site use the same decision. `aim_skip_np = AimNearPlaneSkip(s, a)` (v27 rule, **unchanged**); `aim_skip_bb` = the new bbox rule.
  - Bbox rule (lines 4112–4118) — 3D, non-pretransformed, `rt==0` only (never a render target — those are the bloom/composite chain); uses `Ghost3dBbox` (no re-projection). **Exact threshold: skip if `bx0 < -2000 || by0 < -2000 || bx1 > 2640 || by1 > 2480`** (any bbox edge >2000px beyond the 640×480 guest viewport).
  - `aim: draw` skip label (lines 4176–4181) — appends `skip=NP`, `skip=BB`, `skip=NP+BB`, or `skip=-` to the log line.
  - `aimcam:` line (line 4253) — now `... skip=%u bboxskip=%u` (cumulative bbox-skip counter alongside the near-plane counter).
  - Skip site (lines 4257–4261) — skip if `(aim_skip_np || aim_skip_bb)`; increments the matching counter(s).
  - `AimNearPlaneSkip` itself (line 3171) is byte-identical to v27.
- **Compile note:** unlike v27 (which needed a compile fix for the range-for), the v28 fix compiled cleanly on the first attempt.

## Verification (all by me, absolute paths)
- apksigner verify exit 0, cert `f2863c0f…54553fd8` ✓
- aapt2 badging: `com.cowkillers.darkwatch`, 3.6, vc 1795019232 ✓
- Size 53,053,053 B + SHA-256 match the builder's report ✓
- Ship gate (llvm-nm -D on extracted libmain.so): **509 undefined, 0 with project prefix**; `touch::LookActive()` and `touch::AddLook(float, float)` defined (T) ✓
- Proof strings in libmain.so: `aimcam:` ×1, `bboxskip=` ×1 (NEW), `NP+BB` ×1 (NEW), ` skip=` ×2 (label fragments; `skip=BB`/`skip=NP` are assembled at runtime, so no contiguous `skip=XX` literal), `shot: fp native=` ×1, `emit:` ×1, `bbox=` ×2, `cam: world=` ×1, `fog: start=` ×1, `aim: on/off/draw` ×1 each, `effect: attenuated/draw` ×1 each, `ghost: draw` ×1, `audio: voice rate=` ×1, `EDIT CONTROLS POSITION` ×1, `movie: dev96C=` ×1, `movie: quad submitted` ×1, `HRTF spatial table installed` ×1, `input: touch guest_port=` ×1 ✓
- Manifest: LauncherActivity configChanges 0x2274, DarkwatchActivity 0x2ff4 ✓
- Launcher byte-identical to pre-v11 (layout `2db603cd…`, layout-land `38621818…`, LauncherActivity.java `96083b3d…`) ✓
- Source scope by mtime: only `vulkan.cpp` changed today (11-18 13:26, v28); `graphics_camera.cpp` / `third_person_aim.cpp` 11-18 08:00 (v26, untouched); `d3d8.cpp` 11-16, `mixer.cpp` 11-16, `touch.cpp` 11-16, `main.cpp` 11-15 (untouched) ✓
- v16 BackBufferScale block (d3d8.cpp:387-392), v18 `double step = v.applied_step;` (mixer.cpp:746), v26 FP branch + `shot: fp` LOGI (third_person_aim.cpp:78) all present ✓
- Only the `-signed` file delivered (never the no-suffix `app-release.apk`)

## Honest limits
- The white stain's exact draw is still not proven — the v28 targets the observed symptom (degenerate bboxes) rather than a named draw. The `skip=BB` labels and `bboxskip=` counter in the next log prove whether the bbox rule fires on the white's draws.
- The v26 shot fix still needs its deciding test (shoot while moving/turning).
- The train dust test, the 4:3 widescreen device test, and the Poco FPS-counter check are still pending.

## Test instructions given
Install over v27. HOLD aim (not taps) in the mine and in the cemetery — the white must NOT appear. Also shoot while moving/turning (v26 shot test). Send video + log.
