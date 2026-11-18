# Darkwatch v27 — test by the user (2026-11-18 ~13:17-13:19 -03)

## Verdict: v27 did NOT fix the white stain
The video shows the white marble-veined surface in most frames (flickering on/off as he moves/aims). The log proves the v27 skip FIRES but does not remove the white.

## Session
- Log: `darkwatch_xbe-session_003_26_vhs8.log`, 5,494 lines, 0.208→108.518 s, S23 (SM-S911B), started 13:17:38.
- Video: 20.04 s, in the MINE (pause menu at 0.00 s, "YOU GOT DYNAMITE" ~6.4 s, skeletons + red reticle ~14.9 s, muzzle flash ~17.0 s, red screen ~19.1 s).
- No crash: FATAL 0, SIGSEGV 0, ERROR 0, CRASH 0. Audio fine (903 `audio: voice` lines). HRTF installed. movie dev96C=1.0 (v16 fix present). Cassidy content fallback fired again at 22.706 s (he plays Jericho despite selecting Cassidy).

## The skip fires — but misses the white
- `aimcam:` ×15, skip= (cumulative) 0 → 756 → 1270 → 1696 → 1834 → 1914 → 2114 → 2401 → 2485 → 2678 → 2821 → 3003 → 3325 → 3647 → **3807**. So 3,807 draws were skipped during aims. The mechanism is active.
- The white's draws have huge/degenerate screen bboxes in `aim: draw` (video window 87–107 s): `82F68D80` bbox=861,-16680,270234,213; `82F7E300` bbox=368,285,26342,1281; `82F24080` bbox=1768,314,10046,634; `83569000` bbox=11737,-30967,19548,-214; `8353A000`, `8352E000` similar. These are still drawn.
- **Key blind spot found:** `aim: draw` logs EVERY draw, including ones the skip removed (the skip runs after diagnostics, before BeginRender). So the log cannot tell which draws were skipped. The v26 candidate texture `82E63080` is 0× in this log, but the same content phash `5CBDAFB7C11F34DF` appears 274× on other textures — inconclusive.
- Conclusion: the near-plane-straddle hypothesis is wrong or incomplete for the white. The white is likely a large surface close to the camera but entirely beyond the near plane (so it never "straddles" it), or it uses a vertex format the skip cannot read.

## Aim holds were taps again
All 28 aim on/off pairs are 0.084–0.683 s (longest 0.683 s at 58.029→58.712). No hold of several seconds, despite the repeated instruction to HOLD aim.

## Shot fix: still unproven (no deciding test)
- `shot: fp` ×11. native ≈ cam in ALL shots (max diff ~0.015). The 25° offset from the original video never appears — he was not moving/turning significantly when shooting.
- At 94.942, new differs from cam by ~2.5° (raycast hit point) — the fix working on a small scale, not the 25° bug.
- The deciding test (shoot while moving/turning) STILL has not happened.

## Dust: still in the mine, not the train
- `emit:` ×102, 79 with ep=(0,0,0) (first particle at the world origin). Same pattern as v26. The train dust test is still pending. The +0x3CC offset question (real displacement vs wrong offset for these emitters) is still open.
- `cam:` ×102, `fog:` ×340 (alternates white (1,1,1,1) rs_fog=0 and blue-gray (0.290,0.341,0.439,1.000) rs_fog=1). `ghost: draw` ×1000, `effect: draw` ×111, `effect: attenuated` ×1 (v22 D955F skip active).

## Next: v28 (approved by the user, "Sim" 13:24)
- Bbox-based skip: during first-person aim, skip 3D, non-pretransformed, rt==0 draws whose screen bbox is degenerate (any edge >2000px beyond the 640×480 viewport). Applied alongside AimNearPlaneSkip (either triggers the skip). Render targets (rt==1) excluded.
- Logging: the skip decision goes into the `aim: draw` line (`skip=NP` / `skip=BB` / `skip=NP+BB` / `skip=-`) plus a cumulative `bboxskip=` counter in `aimcam:`, so the next log proves which draws were skipped.
- versionName 3.6, fresh versionCode. Build started 13:24 (Gradle lock free; Saint Seiya v0.12 approved in the other chat but not yet building).
