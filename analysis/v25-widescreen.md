# Widescreen / Fullscreen / Ultrawide — is the patch involved in the displaced dust?

READ-ONLY investigation, 16/11/2026 ~18:40. Project: `~/workspace/darkwatch-android/`.
Report: `analysis/v25-widescreen.md`. Nothing modified, nothing built.

User's suspicion (16/11 ~18:35): the widescreen/fullscreen/ultrawide patch may be
involved in the dust displacement ("a poeira que deveria estar no trem, na lateral
do trem, tá tudo na esquerda, a imagem tá torcida"). Well-founded: the game is
640x480 (4:3), the phone is 2340x1080 (19.5:9), something has to widen the image —
and if the widening applies to the world but not to the particle layer, the dust
ends up displaced to the side. This report checks exactly that.

## Verdict (up front)

**The widescreen patch is almost certainly NOT involved in the dust displacement —
as a projection mismatch.** The patch flows through the ONE shared camera struct;
the world projection and the particle projection read the same widened values.
That is proven in code AND in the v24 log (session 3). There is no second 4:3
aspect value in the particle path.

The ONE widescreen-dependent asymmetry in the particle path is the **power-view
hook** (`DarkwatchPowerViewProjection`): it scales the particle projection — and
only the particle projection — by ~1.22x on this phone, but ONLY during
rune-overlay / MoEExplodeBlast node draws (3 specific resources, bracketed per
node). It cannot explain the persistent train/horse dust. It is the single
residual widescreen suspect, and it is testable (see §5).

What remains for the dust: candidate 4, the emitter update (the v25 build, running
in parallel). Plus one unverified item: the volumetric path's frustum
(`sub_001EF4CC` is Ghidra-only — not in the generated code, so its frustum could
not be checked here).

## 1. What the widescreen patch is

### 1.1 The setting

`android/src/common/options.h:52`:
`aspect_ratio = 0` — `app::AspectRatio`: 0 Auto, 1 16:9, 2 4:3, 3 21:9, 4 32:9,
5 16:10. The user's session-3 header has `aspect_ratio = 'auto'`.

`android/src/common/darkwatch_app_settings.cpp`:
- `AspectOf()` (:33-46): with Auto, returns the display's native shape
  (`output` = `Desktop()` = 2340x1080). `RenderAspect()` (:70-76) returns
  `aspect.width / aspect.height` = **2.1667** on the S23.
- `RenderSize()` (:78-100): the render size is the output size clipped to the
  aspect, times `render_percent` (450% → 2880x2160 guest pixels).

`sdk/runtime/app/settings.cpp:207`: `Widescreen() { return RenderAspect() > 4.0f/3.0f; }`
→ true on this phone. That sets the XDK DisplayFlags widescreen bit
(`android/src/d3d/d3d8.cpp:395`: `0x400000 | (Widescreen() ? 0x10000 : 0)`), so
the game itself also sees the widescreen flag.

### 1.2 The operative patch: the host camera code

`android/src/game/graphics_camera.cpp`. This is the patch that matters — it
rewrites the game's camera aspect before the game computes its projection.

**`DarkwatchConfigurePlayerCamera` (:611-660)**, hooked at camera creation
(F9B1D/F9B78):
- Reads the authored aspect (1.3333) and aspect_scale (1.0) from
  `kConfigurations` (:25-44). The fullscreen config `0x491668` has words
  `{0x3F800000=1.0, 0x3FAAAAAB=1.3333, 0, 0, 0x3F800000=1.0, 0x3F800000=1.0, 0}`.
- `ratio = output_aspect / (4.0f/3.0f)` = 2.1667/1.3333 = **1.625**.
- For the fullscreen config: `aspect = output_aspect` (2.1667);
  `aspect_scale *= ratio` (1.625).
- Writes the widened aspect+scale onto the stack (`base + ctx.esp`,
  `base + ctx.esp + 4`) so the game's original setter receives them, and records
  the player camera (`authored_aspect` 1.3333, `aspect_scale` 1.625).
- Logs `Player %u camera %08X: aspect %.4f (authored zoom retained)`.

**`DarkwatchUpdateCameraView` (:676-728)**, hooked at the end of the camera
update (21606D):
- Recomputes `aspect = authored_aspect * ratio` and
  `scale = authored_scale * ratio * fov_percent/100` on EVERY camera update.
- Writes `aspect` into `camera+0x40` and calls `SetScale` (:346-360), which calls
  the game's `sub_00216B7C` to recompute projX/projY. So the widened aspect is
  re-applied every frame.

**`sub_00216B7C`** (the game's FOV setter, generated
`android/generated/game/x86_recomp.66.cpp:23227`): reads camera+0x40 (aspect),
+0x44 (FOV), +0x48 (scale), +0x80/+0x84 (near/far) and computes projX/projY
(`tan(FOV/2)`) into camera+0x70/+0x74. This is the single funnel: host writes
aspect → this function computes the projection → BOTH projections read it.

**The game's own 4:3 write.** The ONLY 4:3 constant in the entire generated
game code is `0x3FAAAAAB` (1.3333f), appearing exactly twice, both in
`x86_recomp.66.cpp`, at game address `002169E3`:
`mov dword ptr [ecx+0x40], 0x3FAAAAAB` (aspect = 4:3), next to
`mov dword ptr [ecx+0x44], 0x42B40000` (FOV = 90.0). The game writes 4:3 into
the camera struct itself — and the host overwrites it with 2.1667 on every
camera update (ConfigurePlayerCamera at creation, UpdateCameraView every frame).

### 1.3 The other widescreen pieces (not the dust)

- HUD: `DarkwatchHudHorizontalScale` (`graphics_hud.cpp:99-104`):
  `scale = (4/3) / RenderAspect()` — the HUD has its own correction. UI only.
- Cinematics: `ConfigureCinematic` (`graphics_camera.cpp:361-387`) writes the
  render aspect into `camera+0x40` for cinematic cameras, scale
  `max(1, aspect/(16/9))`; `graphics_cinematic.cpp:199`:
  `ratio = min(RenderAspect, 16/9)/(4/3)` for cutscene borders.
- Viewport: `src/common/graphics_viewport.h` — the native full view is
  `(0, 0, 1.0, 1.0)` normalized. The game renders into the full 640x480
  backbuffer; the host presents it fullscreen.
- Present pass: `native/vulkan.cpp:2356` (`FullScreenPipeline`) — the backbuffer
  is drawn ONCE as a fullscreen triangle onto the swapchain (uniform stretch,
  no offset, no letterbox). `FillSurfaceConstants` (`vulkan.cpp:997-1000`) writes
  `c.surf = (size.w, size.h, 1/zscale)` — guest-space values.

## 2. Does the patch apply to the world but NOT to the particles? NO.

Both projections read the same camera struct fields:

| Path | Function | Reads |
|---|---|---|
| World | `sub_00128AB0` (RW BeginUpdate, `x86_recomp.35.cpp:17563`) | camera +0x70/+0x74 (projX/projY), +0x78/+0x7c (ox/oy), +0x80/+0x84 (near/far) |
| Particles | `sub_001CD874` (`x86_recomp.56.cpp:17444`) | camera +0x70/+0x74, +0x80/+0x84 (NOT +0x78/+0x7c — the ox/oy finding of v23-dust) |

The widened aspect lives in +0x70/+0x74, computed by `sub_00216B7C` from the
host-written +0x40. Both functions read the same struct — there is no second
copy of the projection.

**Proof in the log (session 3, v24):**
- `Player 1 camera 0229C460: aspect 2.1667 (authored zoom retained)` at 33.126 s
  — the host wrote 2.1667 into the player camera at gameplay entry. This is the
  ONLY such line in the session (LOG_FIRST).
- All 94 `cam:` lines: particle camera projy/projx = 2.167 (2.561/1.182 in
  gameplay, 5.449/2.515 while aiming — the zoom changes both together);
  world == part (same pointer) in 92/94 lines.
- So the 2.167 in the log IS the patched aspect. Natively the game would compute
  1.333 (the authored aspect in `kConfigurations`, and the game's own 4:3 write
  at 002169E3).

**No second 4:3 value in the particle path (checked):**
- `sub_001C6AEE` (billboard builder, `x86_recomp.55.cpp:23488-25531`): ZERO
  occurrences of `0x3FAAAAAB` (1.3333f) or `0x3F400000` (0.75). It reads
  particle/emitter struct fields (small offsets on eax/edx/ebx) and calls
  `sub_0010CE00`/`sub_0010CD60`/`sub_001DDD48` (the RW vertex pipeline, which
  uses the game's current view-projection matrix — the widened one). It does not
  read any camera aspect field itself.
- `sub_001CD874`: reads the shared struct's projX/projY — no second aspect.
- The only 4:3 write in the game (002169E3) is overwritten by the host on every
  camera update. Rendering happens after the update completes, so neither
  projection reads the transient 4:3 value. (If the update hook ever returned
  early on a frame — guards fail — the aspect would stay 4:3 for that frame,
  but for BOTH world and particles equally. Still no displacement.)
- The volumetric path `sub_001EF4CC` and the dispatchers `sub_001BA58D` /
  `sub_001CB998` do NOT appear in the generated code (Ghidra-only addresses,
  confirmed again) — their frustum/aspect could not be checked from the
  generated code. See §4.

## 3. The ONE widescreen-dependent asymmetry in the particle path: the power-view hook

`DarkwatchPowerViewProjection` (`graphics_camera.cpp:957-978`), called from
exactly ONE place in the generated code: `x86_recomp.56.cpp:17711`, inside
`sub_001CD874` — the PARTICLE projection. It is never called from the world
projection.

```cpp
void DarkwatchPowerViewProjection(X86Context& ctx, uint8_t* base) {
    // 1CD874 has copied the active RW camera's reciprocal view windows into its
    // local particle projection. Change only this draw, leaving zoom, the world,
    // first-person weapons and other particle effects on their original paths.
    if (!g_power_view.frame || ctx.esi != g_power_view.raster ||
        !Span(base, ctx.ebp, 0x14) || base[ctx.ebp + 0x10] ||
        !Span(base, ctx.esp, 0x78)) return;
    float x, y;
    std::memcpy(&x, base + ctx.esp + 0x60, 4);
    std::memcpy(&y, base + ctx.esp + 0x74, 4);
    if (!std::isfinite(x) || !std::isfinite(y) || x <= 0 || y <= 0) return;
    x *= g_power_view.scale;
    y *= g_power_view.scale;
    ...
}
```

It multiplies the particle projection's reciprocal view windows by
`g_power_view.scale` — the particle projection ONLY.

`DarkwatchBeginPowerView` (`graphics_camera.cpp:898-930`) sets `g_power_view`:
- Trigger: B851D "binds rune overlays to their player's camera". Only 3
  resources qualify: `FX/MoEExplodeBlast` (CRC `0x6DBE010D`) and two rune
  overlays (`0x9EA613DE`, `0xC541E482`).
- The factor is widescreen-dependent:
  `coverage = max(1.0, aspect_scale / ((16/9)/(4/3)))` = max(1, 1.625/1.3333)
  = **1.21875** on this phone; `factor = user_scale * coverage` (≈1.22) for
  runes, `factor = scale` (≈1.625) for blast. On a 4:3 screen `coverage = 1`
  and `factor = 1` → the hook returns early and does nothing. **So the hook is
  INERT on 4:3 and ACTIVE on widescreen.**
- Bracketing: `DarkwatchBeginPowerView` is called from a node loop
  (`x86_recomp.62.cpp:15590`) immediately before the node's draw
  (`sub_001E056D`), and `DarkwatchEndPowerView` is called right after (:15595),
  in the same loop iteration. The power view is active only around ONE node's
  draw, not for a whole frame.

**Why it cannot explain the persistent dust:** it fires only for 3 specific
effect resources (rune overlays / MoEExplodeBlast), bracketed per node. The
train dust and horse dust are world emitters (different resources, different
passes). The dust is displaced persistently, in every section — the power view
is transient and narrow.

**Residual possibility (low probability, not ruled out):** `DarkwatchEndPowerView`
clears only if `g_power_view.frame == ctx.ebp && g_power_view.node == ctx.esi`.
If the node's draw (`sub_001E056D`) changes ebp/esi, the End guard fails and the
power view LEAKS into the subsequent nodes of the same list — and any particle
projection built while it leaks gets scaled by ~1.22x. This was not verified
statically. The hook has NO log lines, so its activity is invisible in session 3
(the 2 "power" hits in the log are shader-source comments —
`// power clamped to 128 less 1/256` — not power-view activity).

The weapon view (`DarkwatchBeginWeaponView`, :866-884) is the same shape
(bracketed scale change, restored in `DarkwatchEndWeaponView`) but it changes
the camera's scale for the weapon draw — world and particles in that pass share
it. Not a particle-only asymmetry.

## 4. Fullscreen / ultrawide angle — the duplicated / twisted image

- The present pass draws the backbuffer ONCE as a fullscreen triangle
  (v23-white-duplicate confirmed: backbuffer drawn 1x). The 640x480 guest image
  is uniformly stretched to 2340x1080. There is no offset, no second image, no
  shear in the present pass. "Twisted" is not a framebuffer shear (consistent
  with the v23-dust finding: the world geometry is correct in his screenshots).
- The screen-space effects (D955F, bloom) compute their UVs in GUEST space
  (D955F VS: `oT0 = (oPos.xy − v3·c[113].y)/oPos.w + c[59]`, with
  `c[59] = (320, 240, 0, 0)` — the guest viewport center). They are
  aspect-neutral. The widescreen patch does not create a second image.
- The duplication's only remaining mechanism is still the bloom composite (per
  `v23-white-duplicate.md`). Widescreen adds nothing to it.
- Note on the render scale: the game renders at 640x480 guest, the host renders
  at 4.5x (2880x2160) and presents to 2340x1080. The content is authored for the
  widened aspect (2.1667) by the camera patch, so the stretch is correct. If
  `aspect_ratio` were set to 4:3, the camera patch would use ratio = 1 (aspect
  stays 1.3333) while the present pass still stretches fullscreen — the image
  would look horizontally stretched (fat), not displaced.

## 5. Cheap device test (distinguishes widescreen from emitter)

Settings (gear) → aspect ratio: change **Automatic → Original 4:3**. Then play
the train section (or horseback) and watch the dust.

- **Dust moves back to the right place** (at the train's side / where the horse
  walks) with 4:3 → the displacement IS widescreen-dependent. The mechanism is
  then in the widescreen-dependent particle path: first suspect the power-view
  hook (§3 — add a log line to it: does it fire during the train/horse
  sections, and with what factor?), second the volumetric frustum (§4 —
  Ghidra-decompile `sub_001EF4CC` and check whether its frustum planes use the
  authored 4:3 aspect).
- **Dust stays displaced to the left with 4:3** → the widescreen patch is
  EXONERATED. It is the emitter update (candidate 4 — the v25 diagnostic).
- Caveats: with 4:3 the image will look horizontally stretched (the present pass
  always fills the screen), so judge the dust POSITION relative to the
  train/horse, not the overall look. The FOV also narrows (less visible at the
  sides) — the dust may move off-screen; judge by whether it sits at the right
  place relative to visible landmarks.
- There is no user-facing toggle for the patch itself (it is automatic when the
  aspect is Auto). The diagnostic alternative to this test: log the power-view
  hook's firings (it currently has no log lines) and the volumetric frustum —
  but that is a build, not a device test.

## 6. Honest limits

- The volumetric path `sub_001EF4CC` and the emitter dispatchers
  (`sub_001BA58D`, `sub_001CB998`) are NOT in the generated code — their
  frustum/aspect use could not be checked here. If the volumetric frustum is
  built from the authored 4:3 aspect while the render uses 2.1667, large dust
  clouds could be misplaced or wrongly culled at the edges. This is the one
  widescreen angle this report could NOT close from the generated code; it
  needs Ghidra (or the v25 emitter diagnostic, which logs the emitter side).
- The power-view leak possibility (§3) was not verified statically (whether
  `sub_001E056D` preserves ebp/esi across the End guard). It is low-probability
  and would show as a transient, not a persistent displacement — but it is the
  only widescreen-dependent particle-only scaling in the codebase, so it earns
  one log line in a future diagnostic if the device test points at widescreen.
- The 1 Hz `cam:` sampling in session 3 cannot see a sub-second transient
  (e.g. a single frame where the aspect is still 4:3 between the game's write
  at 002169E3 and the host's overwrite). A persistent displacement cannot be
  caused by a sub-second transient, so this does not weaken the verdict.
- The session-3 gameplay was the cemetery (~70 s); the train section was not
  reached. The camera/aspect verdict is level-independent (same camera system,
  same globals, all scenes sampled), so it holds for the train — but the dust
  itself was not observed in that session.

## 7. Fix direction (if the device test says widescreen IS involved)

Do NOT change the camera patch — it is correct and shared. The fix would be
inside the particle-only widescreen-dependent code:
1. First: add a log line to `DarkwatchPowerViewProjection` (fires? factor?) and
   run the train section — if it fires there, fix the bracketing (make the End
   guard unconditional, or scope the scale to the power-view raster only).
2. Second: Ghidra-decompile `sub_001EF4CC` and check its frustum construction
   against the widened aspect; if it uses the authored 4:3 frustum, feed it the
   widened one.
If the device test says NOT involved, no widescreen fix is needed — the v25
emitter diagnostic is the path.
