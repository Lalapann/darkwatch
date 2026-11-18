# Darkwatch v27 — build report (2026-11-18)

## Identity (verified by me before delivery)
- **versionName 3.5**, **versionCode 1795016894** (fresh Unix timestamp, > 1795001937)
- **APK:** `build/verify/v27/app-release-signed.apk` — **53,053,053 B**
- **SHA-256:** `68054f7f5c4fe56edd33ad2e571220d885f0c0242155aa8f4d000bdad3c4d66c`
- **Signature:** apksigner verify exit 0, cert SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` (project keystore)
- **Badging:** package `com.cowkillers.darkwatch`, versionCode 1795016894, versionName 3.5
- **Delivered:** 2026-11-18 ~12:50 -03, via chat (fits <100 MB), install over v26

## The fix (white stain when aiming)
- **Mechanism:** the aim camera's near plane enters a nearby 3D object while aiming in first person, so the object fills the screen as a huge white marble-veined surface. The v26 test proved the stain is a 3D draw (bbox blind spot for very-close objects; `82E63080` was the leading candidate, never proven).
- **Fix (only `android/native/vulkan.cpp` changed):** `AimNearPlaneSkip` (line 3170) — while aiming in first person, SKIPS large 3D draws that cross the near plane. A size test preserves small draws. Applied at line 4223 (`if (!a.pretransformed && AimNearPlaneSkip(s, a))`). Proof line at 4219: `aimcam: eye=(…) fwd=(…) near=… skip=%u` (1×/s while aiming only). The reticle was NOT moved; the v26 shot fix is untouched.
- **Compile fix (important):** the v27 fix as first delivered by the coordinator did NOT compile — range-for over `float eye[3]` / `float fwd[3]` parameters, which decay to pointers (`error: cannot build range expression with array function parameter 'fwd'`, vulkan.cpp:3149). The build coordinator replaced them with index loops (lines 3148–3149, semantically identical), and the build passed on the 1st attempt after that (1m 19s). **The v27 fix had never compiled before this build.**

## Build incident (driver died)
- The first driver (PID 2813) was killed by me at ~09:29 to protect the Saint Seiya v11 Gradle build (it would have run `./gradlew --stop` at ~09:30 while Saint Seiya was building).
- The corrected driver (`v27-driver2.sh`, PID 3198) waited for the Saint Seiya lock and then **died silently**: last log line `still waiting 110 min... 11:19:22`, no timeout line, no error, process gone. It never built anything. Saint Seiya v0.11 finished and was delivered at ~11:59, freeing the lock.
- Recovery: at 12:42 I spawned a build coordinator that built v27 directly (`v27-build-now.sh`), no waiting. Build + sign + copy done ~12:49. The old driver left nothing to recover.

## Verification (all by me, absolute paths)
- apksigner verify exit 0, cert `f2863c0f…54553fd8` ✓
- aapt2 badging: `com.cowkillers.darkwatch`, 3.5, vc 1795016894 ✓
- Size 53,053,053 B + SHA-256 match the builder's report ✓
- Ship gate (llvm-nm -D on extracted libmain.so): **509 undefined, 0 with project prefix**; `touch::LookActive()` and `touch::AddLook(float, float)` defined (T) ✓
- Proof strings in libmain.so: `aimcam:` ×1 (NEW) + `shot: fp native=` ×1, `emit:` ×1, `bbox=` ×2, `cam: world=` ×1, `fog: start=` ×1, `aim: on/off/draw` ×1 each, `effect: attenuated/draw` ×1 each, `ghost: draw` ×1, `audio: voice rate=` ×1, `EDIT CONTROLS POSITION` ×1, `movie: dev96C=` ×1, `movie: quad submitted` ×1, `HRTF spatial table installed` ×1, `input: touch guest_port=` ×1 ✓
- Manifest: LauncherActivity configChanges 0x2274, DarkwatchActivity 0x2ff4 ✓
- Launcher byte-identical to pre-v11 (layout `2db603cd…`, layout-land `38621818…`, LauncherActivity.java `96083b3d…`) ✓
- Source scope by mtime: only `vulkan.cpp` changed today (11-18 12:48, v27 fix + compile fix); `graphics_camera.cpp` / `third_person_aim.cpp` 11-18 08:00 (v26, untouched); `d3d8.cpp` 11-16, `mixer.cpp` 11-16, `touch.cpp` 11-16, `main.cpp` 11-15 (untouched) ✓
- v16 BackBufferScale block (d3d8.cpp:387-392), v18 `double step = v.applied_step;` (mixer.cpp:746), v26 FP branch + `shot: fp` LOGI (third_person_aim.cpp:78) all present ✓
- Only the `-signed` file delivered (never the no-suffix `app-release.apk`)

## Honest limits
- The white stain's exact draw is still not proven — the fix targets the near-plane mechanism, not a named texture. The `aimcam:` lines (with `skip=` counts) in the next log prove whether the skip is firing.
- The v26 shot fix still needs its deciding test (shoot while moving/turning); the v26 session was standing still, where native == cam.
- The train dust test, the 4:3 widescreen device test, and the Poco FPS-counter check are still pending.

## Test instructions given
Install over v26. HOLD aim (not taps) in the mine and in the cemetery — the white must NOT appear. Also shoot while moving/turning (v26 shot test). Send video + log.
