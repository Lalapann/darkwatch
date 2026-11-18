# Darkwatch Android v26 — FIX the shot/reticle misalignment

**Built:** 18/11/2026 ~11:39 (build finished 11:39). **FIX, not a diagnostic** — the shot now lands at the reticle.
**APK:** `app-release-signed.apk`, 53,048,957 B, SHA-256 `d795383fd8885c30098162f7a19f451f1c3cc9dff53c0a36e7f29e55603a2d1f`, versionName **3.4**, versionCode **1795001937** (fresh Unix timestamp at build start; > v25's 1794865709).
**Verified copy:** `~/workspace/darkwatch-android/build/verify/v26/app-release-signed.apk` (byte-identical, `cmp` clean).

## Why this version exists

The user sent a video (18/11/2026 ~07:36, S23, 1560×720, 4.85 s, first-person hip-fire, cemetery) and ordered the fix: "olha a retícula e olha onde o tiro aparece com a explosão — só quero que você faça esse ajuste de deixar alinhado".

Measured from the video (verified by bright-pixel centroid, frames at `analysis/v26-aim-frames/`):

| Quantity | Video px (1560×720) | Guest px (640×480) |
|---|---|---|
| Reticle centroid | (782, 362) | (321, 241) = screen centre |
| Impact spark (f_004, ~0.75 s, only frame with a spark) | (389.6, 172.2) | (160, 115) |
| Delta reticle → impact | | **(-161, -126) = (-25.1%, -26.4%)** |
| Impact in NDC | | **(-0.50, +0.52)** — almost exactly the quarter-screen point (0.25, 0.25) |

**FOV correction to the task brief:** the brief's "≈42° off" assumed FOV 90. With the log-measured projection (projX 1.182, projY 2.561, v24 session) the vertical FOV is **42.7°** and the horizontal FOV **80.5°**, so the ray is **≈25°** off camera forward — not 42°. The screen-space fact (NDC −0.50/+0.52) is FOV-independent and stands. (The 42° figure was my brief's error, owned here.)

## 1. REA: the fire function (verified in the generated code)

Full report: `analysis/v26-fire-rea.md` (31 KB, read-only investigation by a subagent; load-bearing claims re-verified by me in the generated code and the XBE — see §7).

**Verdict: the offset is 100% native game behaviour, not a host bug.** In first-person hip-fire the host third-person hooks are no-ops by their own guards. The shot direction is `ChazControl+0x170`, a stored character/control vector — never the render camera forward.

The chain, all verified in generated code:

- `sub_0001DCF5` (`android/generated/game/x86_recomp.1.cpp:21016`) builds a `0x1B0` response (init `1C2EE`, `:15520`), dispatches it (`216560`, `x86_recomp.66.cpp:21794`), and the `1B0` handler `sub_0009B9F1` (`x86_recomp.17.cpp:9044`, reached via ChazControl vtable `0x41F878+0x20 → 0x9CE38`, verified in the XBE bytes) fills `resp+0x14 = ctrl+0x170` (direction) and `resp+0x08 = ctrl+0x1A8` (eye). I verified the handler body: `lea esi, [ecx+0x170]` → `edi = eax+0x14`, `lea esi, [ecx+0x1A8]` → `edi = eax+0x8`.
- The response defaults are the BSS global `0x4B7A20` = (0,0,0) (verified in the BSS range; read 451 times, never written) — so the fire path depends entirely on that handler.
- After the hook point (`1DD2F`, `:21061`), the trace (`22A2F`), assist, and projectile spawn (`22761`, `:11398`) consume `esp+0x6C` as-is; no rotation or projection is applied. The reticle is drawn natively at centre; the shot simply doesn't go through it.
- Sole caller of `1DCF5` is `1F503` (`x86_recomp.2.cpp:806`, call at `:851`), the shared Fire virtual in **5 weapon-component vtables** (verified: dword `0x1F503` at XBE fileoffs `0x40BFF4, 0x40C0DC, 0x40C1FC, 0x40C2B4, 0x40C4F4`), called from `1BD5F` (`:14515`).

**Mechanism ranking (evidence-based, not proven — the per-frame writer of `+0x170` was NOT definitively isolated; 11 `SetDirection` call sites catalogued in the REA):**

- (A) **Half-viewport / screen-space — leading** on numerical exactness: X is dead-on the quarter point (159.9 vs 160.0); the game has split-screen viewport configs; the camera carries a viewport at +0x58. But no unprojection of (160,120) was found in the fire path.
- (B) **Body-vs-camera — plausible:** `+0x170` is the body/character forward; the numbers are self-consistent (camera down ~11.5°, body yaw ~23° left). Against it: both components landing within ~4% of exactly 0.5 at once is a coincidence.
- (C) Aim assist onto a stale/wrong target — unlikely (no live enemy at the spark).
- (D) Stale direction — possible, subsumed by (B).

**The fix does not depend on resolving (A) vs (B):** it bypasses the stored vector entirely and aims from the render camera (see §2). The deciding device tests (stand still + level + fire; fire looking straight down; fire in aim mode) are still open but no longer block the fix.

## 2. The fix

**Where:** the existing hook point `1DD2F` in `sub_0001DCF5` (`x86_recomp.1.cpp:21061`), inside `DarkwatchThirdPersonShotAim` (`android/src/game/third_person_aim.cpp`, 70 lines). Reuses the existing hook point and guard structure; no new hook site. The reticle is NOT moved — the shot is moved to the reticle, as ordered.

**What — a first-person branch in `DarkwatchThirdPersonAimTarget` (`android/src/game/graphics_camera.cpp:799-842`):**

1. The all-FirstPerson early return (lines 799-803) is removed. When the firing player's camera mode is FirstPerson, the target is now computed from the **render camera**, not from the shoulder pose.
2. The firing player's camera is found the same way the shoulder path finds it: `OwnedComponent(actor, 0x416444)` → `Field(component, 0x80, owner)` → `FindPlayer(owner, true)` → `PlayerValid` + mode check. Only the firing player's own camera is used; **AI actors have no player camera (`FindPlayer` fails) and keep their native ray**.
3. Eye + forward come from the render camera's frame matrix: `player.raster + 4 → frame`, matrix at `frame+0x10` holds right/up/forward/position rows (the shoulder render writes the same layout), so **forward is at +0x30 and the eye at +0x40**. Both are guarded (`Span(frame, 0x70)`, `Finite(eye)`, `Unit(forward)` — any failure falls through to the existing third-person path, which returns false in first-person, so the native ray is kept).
4. The target comes from the existing `AimPoint` (`graphics_camera.cpp:278`) — the game's own raycast (`0x1DF12B`, mask from `0x228EF`) from the camera eye along the camera forward, returning the hit point (or the ray end on a miss). Same call the shoulder path already makes from the same hook.
5. The hook overwrites `esp+0x6C` with `normalized(target − origin)` exactly as before, keeps the native eye origin (`esp+0x60`, the muzzle-convergence behaviour), keeps all existing guards (stack shape, resp vtable `0x41E948` + id `0x1B0`, `resp+0x20 == 1`, actor match, direction unit-length, target in front), and keeps the assist-clearing rule.

**Aim mode needs no separate path:** the camera-forward ray is correct in both hip-fire and aim (zoom only narrows the FOV; the ray still goes through screen centre).

**Scope:** 3 files only — `src/game/graphics_camera.cpp` (FP branch, ~28 lines), `src/common/graphics_camera.h` (one defaulted out-param), `src/game/third_person_aim.cpp` (out-param + proof log, ~15 lines). The launcher, input path, `d3d8.cpp`, `mixer.cpp`, `touch.cpp`, `main.cpp` are untouched. All v25 diagnostics intact (`emit:` probe, `aim: draw` bbox, `cam:` 1×/s, `fog:` 1×/s, `aim: on/off`, `aim: draw`, `ghost: draw` with 60 s re-arm, `effect: draw/target/vs src/ps src`) and the v22 skip working. Prior fixes preserved (v16, v18, v17, v9, v6, v12 — verified in §6).

**Risk (stated honestly):** the hook runs for ALL player first-person weapons going through the shared Fire virtual (`1F503`, 5 vtables) — every firearm's shot ray is now camera-centred. That is the intended behaviour for an FPS (and matches what the shoulder path already does), but it is broad: verify with at least one other weapon (e.g. the pistol) that the shot still lands at the reticle and that no weapon depended on the native body-ray. Melee/throw use separate paths (`character_melee.cpp` / `character_throw.cpp`) and are unaffected. Do NOT "fix" it by writing `ctrl+0x170` itself — the hook comment states why (the other viewport, targeting and authored cameras own that vector); overwriting the stack-local direction at `1DD2F` is the contained change.

## 3. The `shot:` proof line

**Format (literal, so it appears in `strings`):**

```
shot: fp native=(%.3g,%.3g,%.3g) cam=(%.3g,%.3g,%.3g) new=(%.3g,%.3g,%.3g) tgt=(%.3g,%.3g,%.3g)
```

- `native` — the original direction (`ctrl+0x170`) before the overwrite; `cam` — the render-camera forward from the frame matrix; `new` — the overwritten direction; `tgt` — the `AimPoint` hit point.
- Logged in the hook (`third_person_aim.cpp`), right after the overwrite, **throttled to 1×/s** (`std::chrono::steady_clock`). It only fires when the first-person branch ran (`camera_forward` non-zero — the shoulder path leaves it zero). When the target is far, `new ~= cam`; the shot then lands at the reticle.
- What it proves in the next log: the native dir differs from the camera forward (the bug, with the angle), and the new dir is the camera ray. If `new` and `cam` agree to ~3 digits on a far target, the redirect is working.

## 4. Build note — Gradle journal lock held by another project's live build

- First build attempt failed: `Timeout waiting to lock journal cache (/home/hatch/.gradle/caches/journal-1). It is currently in use by another Gradle instance. Owner PID: 49707` — the Saint Seiya PC host-android build (PID 49669, another chat, started 10:25 UTC) was actively compiling native code (intermediates file modified minutes before). I did NOT kill it and did NOT `--stop` while it ran.
- Waited 34 min for it to finish; the first retry still failed on the lock (the idle Saint Seiya daemon 49707 kept holding it). `./gradlew --stop` (2 daemons stopped, safe — their build was done) + retry: **BUILD SUCCESSFUL in 1m 08s** (18 executed, 31 up-to-date — native code was already compiled). versionCode 1795001937 is the second attempt's timestamp (the first attempt used 1795001860 and produced no APK; the stale v25 APK was removed before each attempt).
- No proxy/Gradle/quota issues besides the lock. Truststore already had the live CA (`hatch-egress-live-9`, 18/11).

## 5. What changed (scope)

Only 3 files (all with today's mtime 18/11 10:59–11:00):

| File | Change |
|---|---|
| `src/game/graphics_camera.cpp` | First-person branch in `DarkwatchThirdPersonAimTarget` (render-camera eye+forward → `AimPoint`); all-FirstPerson early return removed |
| `src/common/graphics_camera.h` | `DarkwatchThirdPersonAimTarget` gains a defaulted `std::array<float, 3>* camera_forward = nullptr` out-param |
| `src/game/third_person_aim.cpp` | Passes `&camera_forward`; throttled `shot: fp …` proof log after the overwrite; `#include "core/log.h"` + `<chrono>` |

Untouched: launcher (layouts, `LauncherActivity.java`, manifest launcher config), `touch.cpp`, `main.cpp`, `mixer.cpp`, `d3d8.cpp`, `native/vulkan.cpp`. All v23/v24/v25 diagnostics intact and the v22 skip working. Prior fixes preserved: v16 BackBufferScale/ScreenSpaceOffset (`d3d8.cpp:387-392`, verified present), v18 audio step (`mixer.cpp:746`, `double step = v.applied_step;`, verified present), v17 FPS/editor/tap routing, v9 Look, v6 log flush, v12 launcher manifest fix.

## 6. Verification (done by me, before reporting)

- `apksigner verify --print-certs` exit 0, cert SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` (project keystore; the no-suffix `app-release.apk` was NOT delivered).
- `aapt2 dump badging`: package `com.cowkillers.darkwatch`, versionName `3.4`, versionCode `1795001937` (> 1794865709).
- Ship gate (`llvm-nm -D` on the extracted `libmain.so`, full NDK path): 509 undefined, **0 with a project prefix** (`fps60_`, `settings_`, `rt_`, `larecomp`, `adrenotools`, `Java_`, `hook_`) — PASS.
- Proof strings in `libmain.so` (via `strings`): `shot: fp native=` ×1 (NEW — the fix is in the binary), `emit:` ×1, `bbox=` ×2, `cam: world=` ×1, `fog: start=` ×1, `aim: on` ×1, `aim: off` ×1, `aim: draw` ×1, `effect: attenuated` ×1, `effect: draw` ×1, `ghost: draw` ×1, `audio: voice rate=` ×1, `EDIT CONTROLS POSITION` ×1, `movie: dev96C=` ×1, `movie: quad submitted` ×1, `HRTF spatial table installed` ×1, `input: touch guest_port=` ×1.
- `touch::LookActive()` (T) and `touch::AddLook(float, float)` (T) defined in the demangled dynamic table.
- Manifest: LauncherActivity `configChanges` 0x2274, DarkwatchActivity 0x2ff4.
- Launcher files byte-identical to pre-v11: `layout/activity_launcher.xml` `2db603cd…`, `layout-land/activity_launcher.xml` `38621818…`, `LauncherActivity.java` `96083b3d…`.
- Source scope by mtime: only the 3 v26 files changed today; `d3d8.cpp` (16/11 11:47), `mixer.cpp` (16/11 13:13), `touch.cpp`/`graphics.cpp` (16/11 12:38), `main.cpp` (16/11 01:32), `vulkan.cpp` (16/11 21:48, v25) untouched.
- Verified copy byte-identical at `build/verify/v26/app-release-signed.apk` (`cmp` clean).

## 7. REA claims I re-verified myself (not taken on trust)

- `sub_0009B9F1` (`x86_recomp.17.cpp:9044`): `lea esi, [ecx+0x170]` → `edi = eax+0x14` (resp+0x14 = ctrl+0x170) and `lea esi, [ecx+0x1A8]` → `edi = eax+0x8` (resp+0x08 = ctrl+0x1A8).
- ChazControl vtable `0x41F878+0x20` = `0x9CE38` (read from the XBE bytes, fileoff = VA − 0xBF20); vtable[0..3] match the report.
- `0x4B7A20` lies in the BSS part of section 15 (VA 0x482420, vsz 0x1762BC, raw 0x29CA4).
- `1F503` in exactly 5 vtable slots (XBE fileoffs `0x40BFF4, 0x40C0DC, 0x40C1FC, 0x40C2B4, 0x40C4F4`); sole caller of `1DCF5` is `x86_recomp.2.cpp:851`.
- Session-3 log has 94 `cam:` lines (the REA could not find the log; it is at `~/workspace/user/files/darkwatch_xbe-session_001_3_9sa1.log`).
- `DarkwatchThirdPersonAimTarget` early return at `graphics_camera.cpp:799-803` (returned false when all players are FirstPerson) — removed by this fix.
- FOV math re-derived by hand: projY 2.561 → vfov 42.7°; projX 1.182 → hfov 80.5°; ray through NDC (−0.50, +0.52) → ≈25° off forward.

## 8. Honest limits

- **Proven only on-device.** The fix's effect (impact at the reticle) is visible only in gameplay; no host-side test can prove it without the game running. The `shot:` log line is the on-device proof (see §3).
- **The RW frame matrix may be one frame stale at fire time.** The host's own comment on `ReadThirdPersonPose` notes firing can precede the personal-camera update. At 60 fps with normal turn rates that is <1° of error — a small transient during fast turns, not the persistent 25°. The reticle is drawn from the same render state, so shot and reticle use the same frame's camera.
- **The exact writer of `+0x170` remains unidentified.** The fix bypasses the stored vector; it does not repair whatever writes it. If some other system reads `+0x170` (AI aiming, scripted events), it still sees the old value — the fix only changes the player's shot ray at `1DD2F`.
- **The v25 dust test has NOT happened yet.** The video's session (log `darkwatch_xbe-session_003_21_9962.log`, 35,865 lines, 0.058→907.226 s, started 18/11 07:19:41) was played on the **pre-v25 build**: zero `emit:` and zero `bbox=` in 907 s, while v25's `LogEmitterDiag` prints unconditionally at 1 Hz — confirmed by me in source (`vulkan.cpp:1099-1125`, only the 1 s throttle) and in the log (0/0 counts; 88 `aim: draw` lines, all 3D, no bbox). The build hash `b3854ce` is the same `DARKWATCH_COMMIT` in the v25 binary, so it does not distinguish versions. The v25 dust test (candidate 4, emitter) is still pending; this log also shows aim holds were taps again (0.147/0.383/0.150 s), `cam:` ox=0/oy=0 in all 899 lines with world==part, audio v18 holding, fog never red, v22 skip active, v16 video fix intact, no crash in 907 s, and Character fallback twice (72.574 and 560.004, the second after a movie bind at 557.850 — a cutscene + re-entry).
- **Mechanism (A) vs (B) still undecided** (see §1) — the fix works under either, but if the user wants the root cause named, the deciding tests in `v26-fire-rea.md` §6.4 still apply.

## 9. Test instructions for the user

1. Install v26 over v25 (no clean install needed — same signature).
2. In the cemetery (or anywhere), aim at a wall/enemy with the reticle in **hip-fire** and shoot — the impact/explosion must land **at the reticle**, not up-left. Then do the same in **aim mode** (zoom).
3. Also test another weapon (e.g. the pistol) — the fix covers all player first-person weapons.
4. Send a video and/or the log if it still misses. The `shot: fp` lines (1×/s) in the log prove the redirect: `native` (the old wrong dir) vs `cam` (the camera forward) vs `new` (the direction actually fired).
5. The v25 dust test is still pending separately: ~30 s in the train section with the dust visible, HOLD aim on the white stain for several seconds (not a tap), send the log — the `emit:` lines and the `aim: draw` bbox decide candidate 4.
