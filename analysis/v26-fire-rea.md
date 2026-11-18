# Darkwatch v26 — REA: why the crossbow shot lands up-left of the reticle

**Date:** 2026-11-18 · **Scope:** READ-ONLY investigation, no source modified, no build.
**Project:** `~/workspace/darkwatch-android/` · **Video:** S23, hip-fire, first-person, cemetery
(`~/workspace/user/media_library/video/82/82f9755662211285af4a8f045395a2c3b94790b6e807c0bc169f75a3e2b24fc9.mp4`)

## 0. Verdict (up front)

1. **The offset is 100% native game behaviour, not a host bug.** In first-person
   hip-fire the host third-person hooks (`DarkwatchThirdPersonShotAim`,
   `DarkwatchScaleReticle`) are no-ops by their own guards. Nothing host-side
   touches the shot ray in this mode.
2. **The shot direction is `ChazControl+0x170`, a stored character/control
   vector — NOT the render camera forward.** The fire function `sub_0001DCF5`
   gets its direction from the `0x1B0` event response, filled by
   `sub_0009B9F1` from `ctrl+0x170` (direction) and `ctrl+0x1A8` (eye/origin).
   Nothing in the fire path reads the render camera (`0x4DF160`/`0x4DF1A0`),
   the view matrix, the projection, or any screen point. The reticle is drawn
   natively at screen centre; the shot simply does not go through it.
3. **The measured impact is the quarter-screen point.** Guest coords
   reticle `(321, 241)`, impact `(160, 115)`; delta `(-161, -126)` =
   `(-25.1%, -26.4%)`; NDC `(-0.50, +0.52)`. X is dead-on the quarter point
   `(160, 120)`; Y is 5 px high of it (within spark-centroid noise — see §6).
4. **FOV correction to the task brief:** the brief's "≈42° off" assumed FOV 90.
   With the log-measured projection (`projX=1.182`, `projY=2.561`, v24 session
   via `analysis/v25-build.md` / `v25-widescreen.md`) the ray is **≈25°** off
   camera forward, and the vertical FOV is **≈42.7°** (not 55° — see §6.1).
5. **The minimal fix does not depend on resolving the exact writer of `+0x170`.**
   Extend the existing `1DCF5` hook (`DarkwatchThirdPersonShotAim`, already
   hooked at `1DD2F`) to first-person mode: overwrite `esp+0x6C` with the
   render-camera ray through screen centre, reusing `AimPoint`
   (`graphics_camera.cpp:278`) exactly as the shoulder path already does.
   Details + risks in §8.
6. **Honest limit:** the per-frame writer of `+0x170` in first-person hip-fire
   was NOT definitively isolated (11 `SetDirection` call sites, §4.3). The
   mechanism ranking in §7 is therefore evidence-based but not proven; §7.4
   gives the two device tests that decide it.

---

## 1. The evidence (measured)

| Quantity | Video px (1560×720) | Guest px (640×480) | Note |
|---|---|---|---|
| Reticle centroid | (782, 362) | (321, 241) | = screen centre (780, 360) / (320, 240) |
| Impact spark (f_004, ~0.75 s) | (389.6, 172.2), 13 px, bbox x 388–392, y 170–175 | **(159.9, 114.8)** | only frame with a spark |
| Quarter-screen point | (390, 180) | **(160, 120)** | centre of top-left 320×240 quarter |
| Delta reticle → impact | | **(-161, -126)** | (-25.1%, -26.4%) of screen |
| Impact in NDC | | **(-0.50, +0.52)** | vs quarter point (-0.50, +0.50) |

- No spark in f_001–f_003 or f_008/f_011/f_012. At ~2.75 s (f_012) a large
  smoke cloud blooms top-left and the screen goes red, health near-empty.
- The spark sits on **empty bare ground** up-left — no enemy there. The only
  body in frame is dead, at the far left edge (guest ≈ (0–103, 200–267)), not
  at the spark. The camera looks **down** significantly (mostly ground, no
  horizon). Crossbow fully visible bottom-right. No aim zoom.
- Ammo counter reads 12 in all frames — inconclusive whether a shot was fired
  in this clip; the spark/cloud is treated as the shot's impact/explosion, as
  the user describes it.

---

## 2. The fire function `sub_0001DCF5`

`android/generated/game/x86_recomp.1.cpp:21016` (`sub_0001DCF5`, game VA `0x1DCF5`).

### 2.1 Prologue / stack layout (matches the hook comment in `third_person_aim.cpp`)

- `push ebp; mov ebp,esp; and esp,~15; sub esp,0x354; push ebx,esi,edi` →
  `esp = (ebp & ~15) − 0x360`.
- `ebx = ecx` = weapon component (this); `esi = [ebp+0x0C]` = param_3, a
  64-byte struct copied 16 dwords to `[esp+0xF0]` (the muzzle/matrix struct
  built by `sub_0001DC36`, §3.3).
- `ecx = esp+0x58`; call `sub_0001C2EE` (response constructor, §2.2); then
  `ecx = [ebx+0x58]` (actor), `eax = esp+0x58`, push eax,
  `[esp+0x38] = actor`; call `sub_000216560` (event dispatcher, §2.3).
- **Hook point:** `DarkwatchThirdPersonShotAim(ctx, base)` is called at
  `x86_recomp.1.cpp:21061`, immediately after the `216560` call returns
  (game address `1DD2F`).

### 2.2 Response init — `sub_0001C2EE` (`x86_recomp.1.cpp:15520`)

Called with `ecx = esp+0x58` (response base). Sets:

- `[resp+0x00] = 0x41E948` (vtable/type), `[resp+0x04] = 0x1B0` (432, event id)
- `[resp+0x08..0x13]` (origin) = float3 from global **`0x4B7A20`**
- `[resp+0x14..0x1F]` (direction) = **same** float3 from `0x4B7A20`
- `[resp+0x20] = 0`, `[resp+0x24..0x2F] = 0x4B7A20` again,
  `[resp+0x30]/[resp+0x34] = 0`

`0x4B7A20` is a **BSS global (starts (0,0,0))** — verified from the XBE
section table (section 15: VA `0x482420`, vsz `0x1762BC`, raw size only
`0x29CA4`; `0x4B7A20` lies past the raw data, so its load value is zero).
It is read by **451 sites** in the generated code and **never written by any
of them** (no store to that address anywhere in `x86_recomp.*.cpp`). It is
effectively a null-vector constant: the `1B0` response starts with origin =
direction = (0,0,0) and **depends entirely on the event handlers** to fill in
real values. If no handler ran, the direction would be zero-length and the
hook's unit-length guard would reject it — so in the video's shot, the
handler below did run.

### 2.3 Event dispatch — `sub_000216560` (`x86_recomp.66.cpp:21794`)

- If `[ecx+0x5E]` (actor flag byte) != 0, returns immediately.
- Else iterates the actor's component list (`[ecx+0x60]` = count,
  `[ecx+0x64]` = list ptr, 8-byte entries `{key, component}`); the table at
  `[0x4B784C]+4`, indexed by `[resp+0x04]` = `0x1B0` × 8; for each entry, if
  the byte at (key + table_offset) != 0, calls component vtable `+0x20`
  with the response pushed. So the `0x1B0` handlers fill the response.

### 2.4 The direction source — `sub_0009B9F1` (`x86_recomp.17.cpp:9044`)

Resolved via the XBE vtable: ChazControl vtable **`0x41F878` +0x20 → `0x9CE38`**
(event dispatcher switch on `[event+0x04]`; case 432 (`0x1B0`) → `9B9F1`).
ChazControl vtable read from the XBE (fileoff = VA − 0xBF20):
`+0x00→0x09c5d4, +0x04→0x09bd9b, +0x08→0x09bba8, +0x0C→0x09c5f6,
+0x10→0x09cb8e, +0x14→0x09b4f3, +0x18→0x017e12, +0x1C→0x09d08e,
+0x20→0x09ce38, +0x24→0x1c5cb3`. (Only 10 entries — no per-frame "Update"
virtual in this vtable; the control is driven by events and direct calls.)

`sub_0009B9F1` body:

- `resp+0x20 = 1` — this is the hook's `[esp+0x78]==1` guard value.
- **`resp+0x14 = ctrl+0x170`** (float3) — **the shot direction**.
- **`resp+0x08 = ctrl+0x1A8`** (float3) — **the eye/origin**.
- If `ctrl+0x138 == 0` or `ctrl+0x190 == 0` then `resp+0x30 = 0`, else
  `resp+0x30 = 1`, `resp+0x24 = ctrl+0x150` (float3, assist point),
  `resp+0x34 = ctrl+0x190` (assist target actor).

Weapon-component vtables `+0x20` (event handler): `0x418390→0x211D6` (the
zoom dispatch from v23-rea), `0x417E90→0x1B2B2`, `0x417F78/0x418098/
0x418150→0x1B32C`, `0x418208→0x1BB3E`. (The `0xD3` handler `sub_0009B54B`,
`x86_recomp.17.cpp:7958`, also uses `+0x170`, but it is not the fire path.)

**So: origin = `ctrl+0x1A8`, direction = `ctrl+0x170`. No camera, no matrix,
no viewport, no screen point anywhere in this chain.**

### 2.5 What `1DCF5` does with origin/direction (after the hook)

- Call `sub_00022492` (`x86_recomp.2.cpp:10725`, ecx=esp+0x90): initialises a
  trace struct with the `0x4B7A20` float3 twice, zeroes `+0x18/+0x1C`.
  `1DCF5` then overwrites `[esp+0x90..0x9B]` with the origin (esp+0x60) and
  `[esp+0x9C..0xA7]` with direction × range.
- Range scalar = `[0x41831C]` = **1000000.0** if `[ebx+0xF5]` (unlimited
  flag) != 0, else via `sub_00016B97` from `[ebx+0x194]` (weapon range) with
  factor 1.0. (Constants from XBE `.rdata`, fileoff = VA − 0xBF20:
  `0x47A16C` = FLT_MAX, `0x41831C` = 1000000.0, `0x47A130` = −1.0,
  `0x47A098` = 0.0, `0x47A090` = 1.5.)
- Call `sub_00022A2F` (`x86_recomp.2.cpp:12048`) — raycast/trace, args:
  (actor, `E0+0x160` ptr, &origin, &dir×range). Call `sub_00022945`
  (`:11829`) — result handling (FLT_MAX fields at `[esp+0xA4]/[esp+0xD4]`).
  (Roles established from call shape; neither was fully decompiled.)
- Assist branch: if `[esp+0x88]` (resp+0x30) != 0 and `[esp+0x8C]`
  (resp+0x34, target actor) != 0 → calls `216743`, `F70C3`, `1CA04`.
  Then velocity = −direction × 1.0 → `[esp+0xB0..0xB8]`; if target actor
  != 0 and != `[esp+0xE0]` and not unlimited → assist-redirect path builds
  a point from `[esp+0x7C..0x84]` (resp+0x24) + (0, 1.5, 0); else other
  branches via `219667` normalize + `12D8D` + `12D43`.
- Final: call `sub_00022761` (projectile spawn, §3.2) with args including
  `[ebp+0x08]+0x50` (shot struct +0x50 = direction/velocity out), direction
  ptrs `[esp+0x6C]`/`[esp+0x74]`, `[esp+0xB0]` (negated direction),
  `[esp+0x100]`. Returns 1 on success (`mov al,0x01` at `1E234`, `ret 0x0C`).

**The direction is used as-is (unit vector) for the trace and the spawn.
No rotation, no projection, no viewport mapping is applied to it after
`1DD2F`. The error is already present in `esp+0x6C` (= `ctrl+0x170`) before
the trace/spawn.**

---

## 3. Callers and the projectile spawn

### 3.1 `1DCF5` has exactly ONE caller: `sub_0001F503`

`x86_recomp.2.cpp:806` (`sub_0001F503`), call site at `:851`.

`sub_0001F503` (fire wrapper): ecx = weapon component; calls
`sub_0001DC36` (fills the 64-byte struct at `[esp+0x30]`, §3.3); if
`[esi+0x58]` (actor) != 0, calls `1DCF5` (ecx=weapon, args: `[ebp+0x08]` =
shot-struct ptr, `lea [esp+0x34]` = 1DC36 struct, `[ebp+0x0C]`); if `1DCF5`
returns nonzero → done. If `1DCF5` returns 0 (or actor == 0) → FALLBACK:
copies the 1DC36 struct to the `[ebx+0x50]` area, computes a direction from
`[eax+0x194]` (range) via `12D8D`/`12D43`, stores to `[ebx+0x50]`, sets
`[ebx+0x5C]=0`.

`sub_0001BD5F` (`x86_recomp.1.cpp:14515`) is the sole caller of `1F503`
(call at `:14554`): calls `20BDD` first, then `1F503`, then `1BC01`
(ecx=esi+0x350, arg `lea [esp+0x10]` — the shot struct), then `1CA04` if
`[esp+0x54]` != 0. `1BD5F` itself has NO direct callers in generated code —
it is a virtual: value `0x1BD5F` found once in the XBE at fileoff `0x40C350`
→ VA `0x418370` (vtable `0x418350+0x20` region). `1F503` appears in **5
vtable slots** (fileoffs `0x40BFF4, 0x40C0DC, 0x40C1FC, 0x40C2B4, 0x40C4F4`
→ VAs `0x417F14, 0x417FFC, 0x41811C, 0x4181D4, 0x418414`) — i.e. `1F503` is
the **shared Fire virtual of the weapon components** (all weapons, not just
the crossbow). The Shoot button (RT / touch FIRE) reaches it through the
weapon's fire dispatch; the exact button→virtual hop was not traced (it is a
vtable call, not a direct call in generated code).

### 3.2 Projectile spawn — `sub_00022761` (`x86_recomp.2.cpp:11398`)

Called from `1DCF5` at `x86_recomp.1.cpp:21722` with 7 stack args:
shot struct, `[esp+0x4C]`, `lea [esp+0x100]`, `lea [esp+0x6C]` (direction),
`lea [esp+0x74]` (direction+8), `ecx` (dest +0x50), `lea [esp+0xB0]`
(negated direction). It is a dispatcher: if `2274F([ebp+0x0C])` returns true
it forwards all 5 args to `22681` (direct spawn); else it copies the 64-byte
shot struct, calls `22604` (a query), then `12D8D` (normalize) on a computed
vector. **The bolt flies along ±(`esp+0x6C`)** — the `−1.0` at `0x47A130`
is a sign convention inside the spawn call, not a rotation. A sign flip
cannot turn a centre ray into a quarter-screen ray. The spawn introduces no
angular error.

### 3.3 Muzzle struct — `sub_0001DC36` (`x86_recomp.1.cpp:20850`)

Called from `1F503` at `x86_recomp.2.cpp:833`. Builds the 64-byte struct
passed to `1DCF5` as param_3: if weapon `+0x2CC` != 0, copies weapon
`+0x2D0` (16 dwords = a matrix) into it; otherwise (if `1D90C` fails) builds
a `1B0` response, dispatches it, and uses `21AC0C` with constants
`0x49CD48`/`0x49CD54`. The struct is copied to `esp+0xF0` in `1DCF5` and
feeds the **spawn position/orientation** (`[ebp+0x08]+0x50` area) — not the
ray direction. Not fully traced; it does not affect the direction analysis.

---

## 4. What writes `ChazControl+0x170` — the setter and its call sites

### 4.1 The setter — `sub_0009B751` (`x86_recomp.17.cpp:8466`)

`ctrl+0x170 = input vector` (3× movsd); yaw `ctrl+0x148 = atan2-ish ×
57.29578` (`[0x41D010]` = 57.295776 = 180/π, via fpatan of x,z); pitch
`ctrl+0x144 = −(asin-ish) × 57.29578` (`[0x4184A4]` = −57.295776). So
**+0x148 = yaw (deg), +0x144 = pitch (deg), derived FROM +0x170** — the
direction is the primary value, the angles are derived from it.

### 4.2 Related getters (same family)

- `sub_000545C3`: `mov eax,[ecx]; add eax,0x170; ret` — GetDirectionPtr.
- `sub_000545CB`: `mov ecx,[ecx]; jmp 0x0009B751` — SetDirection thunk.
- `sub_0009B721` / `sub_0009B72C` (`x86_recomp.17.cpp:8411/8423`):
  dereference `[ctrl+0xF4]`, call `83762`/`837B6` (a getter returning a
  float3 pointer). Thunks `0x545B5`/`0x545BC` forward to them.
- These thunks (`0x545AE–0x545CB`) are called from many small functions in
  `x86_recomp.8.cpp` (`0x52F12, 0x531E7, 0x53396, 0x53995, 0x53C3E,
  0x53F5A, 0x540BC, 0x541A2`, …) — discrete "aim at X" helpers (AI/script),
  not a per-frame loop. No vtable in the XBE references the thunk addresses
  (searched whole file for the dwords `0x545AE/0x545B5/0x545BC/0x545C3/
  0x545CB` — zero hits), so they are called directly, not virtually.

### 4.3 All 11 `SetDirection` (`9B751`) call sites

| Site | Enclosing function | Shape |
|---|---|---|
| `x86_recomp.13.cpp:822` | `0x77E98` | copies local `[esp+0x24]` to `[ebx+0x14C]`, sets `[ebx+0x158]` byte, `9B751` with `[esp+0x24]` |
| `x86_recomp.17.cpp:8572` | `sub_0009B7BC` (event handler) | `9B751` with `[esp+0x0C]` vector, then `21626E` (ecx=`[ctrl+0x0C]`=actor, args `0x49CD48` + vector), copies vector to `[ctrl+0x200]` and `[ctrl+0x20C]` |
| `x86_recomp.17.cpp:15865` | `sub_0009DB6C` (matrix path) | calls `FD5AB`, computes vector from a matrix (`[esi+0x10/0x14/0x18]` scaled by `[0x47A114]`) + translation (`[esi+0x40/0x44/0x48]`), `9B751`. **No callers in generated code** — virtual or dead. |
| `x86_recomp.18.cpp:1296` | `0xA0998` | copies float3 from `[X+0x0C]+0x30` to local, `9B751` |
| `x86_recomp.5.cpp:18056` | `0x3BDC2` | difference vector into `[ebp−0x0C]`, normalize via `21961D`, `9B751` (aim-at-point) |
| `x86_recomp.6.cpp:24445` | `0x4665E` | same shape (aim-at-point) |
| `x86_recomp.6.cpp:25561` | `sub_00046855` (state machine, state 4) | copies actor+0x40 → control+0x1A8 (the EYE), then `9B751` with `[ebx+0x94]` — updates BOTH eye and direction from a stored vector |
| `x86_recomp.7.cpp:633` | `0x4714E` | same shape (aim-at-point) |
| `x86_recomp.7.cpp:4907` | `sub_000486D0` (event handler) | event `0x17B` (379) = "aim at target": direction = normalize((target_pos + const offset `[0x485B48/4C/50]`) − (actor_pos + `[0x47A0FC]` on Y)), normalize via `21961D`, then `9B751` |
| `x86_recomp.7.cpp:9284` | `sub_000499F9` | sets `+0x170` = NEGATION of vector from `sub_00025C2E` (via `9B72C`, `219695` normalize, `9B721`, then `9B751`) |
| `x86_recomp.8.cpp:16459` | `sub_000545CB` (thunk) | tail-call to `9B751` |

`9B7BC` itself has 2 callers: `0x4645D` (inside `sub_000463E7` — computes a
vector via `12D68`/`21961D` then calls `9B7BC`) and `0x54ABB` (inside a
function at `0x54A99` that calls `1BF36` with `0x4B7A20` pushed). `9DB6C`
has no callers in generated code.

**The single per-frame hip-fire writer of `+0x170` was NOT definitively
isolated.** Candidates are the aim-at-point paths, the camera-sync path
(`6.cpp:25561`, state machine `46855`), and the trig/angle path
(`7.cpp:9284`). `+0x170` is written ONLY by explicit `SetDirection` calls
from event handlers and specific functions — there is no per-frame tick in
the ChazControl vtable that copies the camera. The touch Look writes rx/ry
as right-stick pad input (`android/native/touch.cpp:1263-1264`); the host
camera-input code (`android/src/game/camera_input.cpp`, 75 lines) only
handles the shoulder-swap and camera-cycle buttons — the Look itself is
pure game pad input, so the game's own look code turns the camera, and
whether/how it refreshes `+0x170` is exactly the open question in §7.

---

## 5. First-person vs shoulder — verdict

**The host third-person hooks are no-ops in first-person hip-fire. The
offset is native game behaviour.**

- `DarkwatchThirdPersonAimTarget` (`android/src/game/graphics_camera.cpp:799-803`)
  returns `false` immediately if ALL four players'
  `camera_mode == FirstPerson`.
- `DarkwatchThirdPersonReticle` (`:855-861`) likewise returns `false` in
  FirstPerson mode.
- Default `camera_mode = CameraMode::FirstPerson`
  (`android/src/common/graphics_view.h:22`, both entries).
- `DarkwatchThirdPersonShotAim` is hooked at exactly ONE place (`1DD2F` in
  `1DCF5`, `x86_recomp.1.cpp:21061`). `DarkwatchScaleReticle` hooked at
  exactly one place (`x86_recomp.25.cpp:10731`).
- The host code itself acknowledges the separation: in the co-op branch just
  above `AimTarget` (`graphics_camera.cpp:790-797`): *"A teammate sees the
  body, but its first-person owner's native shot ray stays unchanged."*
- The video is first-person hip-fire (no shoulder, no aim zoom), so no
  shoulder code runs and no host hook alters the ray. The native shot ray
  (`ctrl+0x170`) does not go through screen centre; the reticle is drawn
  natively at centre. That is the whole bug, structurally.

The widescreen patch is also not involved: it only writes the aspect into
the camera projection (`DarkwatchConfigurePlayerCamera` /
`DarkwatchUpdateCameraView`, `graphics_camera.cpp`) and scales the weapon /
power views. The fire path never reads the projection — a projection error
cannot move the centre ray anyway (see §6.2).

---

## 6. Mechanism, with numbers

### 6.1 The angle — FOV correction (42° → ~25°)

Log-measured projection, v24 session (via `analysis/v25-build.md` /
`v25-widescreen.md`; no v24/v25 session log with `cam:` lines was found in
the workspace to re-verify — `logs/log_23/darkwatch_xbe.log` has none):

- Normal gameplay: `projX (+0x70) = 1.182`, `projY (+0x74) = 2.561`.
- D3D projection: `projY = 1/tan(vfov/2)` → `tan(vfov/2) = 1/2.561 = 0.3905`
  → **vfov ≈ 42.7°**. `projX = 1/(aspect·tan(vfov/2))` →
  `aspect = 2.561/1.182 = 2.167` ✓ (the widescreen aspect);
  `tan(hfov/2) = 1/1.182 = 0.846` → **hfov ≈ 80.5°**.
- Aim values `5.449/2.515` → `tan(hfov/2) = 0.398`, `tan(vfov/2) = 0.184`
  → vfov ≈ 20.8°, i.e. zoom narrows FOV to roughly half — consistent.
- **Correction:** an earlier note derived "vfov ≈ 55°" by dividing
  `tanX = 0.846` by the widescreen scale 1.625. That is the **4:3 authoring
  FOV**, not the actual vertical FOV on the widescreen (which is set by
  `projY`). The ray components below use the correct tans.
- Ray through NDC (−0.50, +0.52):
  `dir = f − 0.5·tan(hfov/2)·r + 0.52·tan(vfov/2)·u`
  `= f − 0.423r + 0.203u`, `|v| = √(1 + 0.179 + 0.041) = 1.105`,
  `cos θ = 1/1.105 = 0.905` → **θ ≈ 25°** off camera forward — NOT the
  brief's 42° (which assumed FOV 90). The screen-space fact
  (NDC −0.50/+0.52) is FOV-independent and stands; only the angle changes.

### 6.2 What the numbers rule out

- A pure projection error **cannot** move the centre ray: the centre ray is
  always the camera forward. For the ray to land at NDC (−0.50, +0.52) the
  function must be unprojecting a **non-centre point** — here, the guest
  point (160, 120) (quarter-screen) — or using a direction that is not the
  camera forward at all. The fire path does neither projection nor
  unprojection: it copies a stored vector.
- The spawn, the trace and the assist cannot produce the offset (§2.5, §3.2):
  they consume `esp+0x6C` as-is; the assist redirect only fires when
  `resp+0x30 != 0` (ctrl+0x138 != 0 AND ctrl+0x190 != 0) and aims at
  `ctrl+0x150 + (0,1.5,0)` — and there is no live enemy at the spark point.

### 6.3 Hypothesis ranking

**(A) Half-viewport / screen-space — LEADING (explains both axes with one
mechanism).** The ray is computed through the centre of a 320×240
(half-size) viewport — e.g. the 4-player split-screen viewport for player 1
(`{0, 0, 0.5, 0.5}` normalised), or a HUD/reticle position expressed in a
320×240 space unprojected against the 640×480 viewport. Predicts the impact
is ALWAYS at NDC (−0.5, +0.5) regardless of where the player looks.
Supporting evidence: x is dead-on (159.9 vs 160.0); the game HAS split-screen
viewport configs (`graphics_camera.cpp:23-47`, `kConfigurations` at
`0x491668…0x49180C`, selected by `FA277` by player count — e.g. 4-player
quadrants `{0,0,0.494,0.494}`, `{0.502,0,0.494,0.494}`, …); the camera
struct carries a viewport at `+0x58` (4 floats, full = `{0,0,1,1}`,
`graphics_camera.cpp:365`). **Not proven:** no unprojection of (160,120)
or any half-size viewport was found in the fire path, and the single-player
camera viewport is the full `{0,0,1,1}`. The writer of `+0x170` (§4.3) was
not isolated, so the half-viewport step itself was not located in code.

**(B) Body-vs-camera — PLAUSIBLE, structurally supported.** `+0x170` is the
BODY/character forward (horizontal, pitch 0; yaw lagging the camera). The
numbers are self-consistent: camera pitched down
`atan(0.52 × 0.3905) = atan(0.203) ≈ 11.5°` from body-horizontal, body yaw
`atan(0.50 × 0.846) = atan(0.423) ≈ 22.9°` left of camera yaw. The camera in
f_004 visibly looks down ~10–15° at the ground, and a ~23° yaw lag after a
turn is ordinary gameplay. Against it: BOTH components landing within ~4%
of exactly 0.5 at the same time is a coincidence (a few percent likely for
two independent gameplay quantities). The direction IS a control/body vector
rather than the camera forward, which is the structural fact (B) rests on.

**(C) Aim assist onto a stale/wrong target — UNLIKELY.** Requires
`resp+0x30 != 0` and aims at `ctrl+0x150 + (0,1.5,0)`. Frame f_004 shows no
live enemy at the spark point; the only body is dead and elsewhere. A stale
assist pointer is not ruled out, but there is no supporting evidence.

**(D) Stale direction — POSSIBLE, subsumed by (B).** `+0x170` is updated
only on certain events, not every frame, so the shot goes where the camera
pointed at the last `SetDirection` call. Possible, but the quarter-screen
exactness argues against a random stale pose — unless the last update was at
a canonical moment (e.g. spawn / weapon switch).

**Residual on (A):** Y is 5.2 guest px high of the quarter point (114.8 vs
120.0). The spark is a 13-pixel blob; its centroid can be biased a few px by
the bloom shape, and the bolt is a projectile (muzzle below-right of the eye,
gravity drop) whose ground-impact point is not exactly the ray's vanishing
point. Neither effect was quantified; the residual is within measurement
noise but is recorded here rather than smoothed over.

### 6.4 Deciding tests (for the coordinator / the user's next session)

1. **Stand still, level, do not turn, then fire.** Body and camera aligned,
   pitch 0. (A) predicts the spark STAYS at the quarter point; (B)/(D)
   predict it lands at/near centre.
2. **Fire while looking straight down, then level.** (B) predicts the
   vertical offset tracks camera pitch; (A) predicts it stays fixed at the
   quarter point.
3. **Fire in AIM mode (zoom).** (A) predicts the impact stays at NDC
   (−0.5, +0.5) — a much smaller angular error (~12.6°) but the same screen
   offset. (B) predicts the same ~25° angular error, i.e. the screen offset
   roughly doubles (NDC ≈ −1.0, off the left edge).
4. A `cam:` log line from the same session as the video (or camera+0x44)
   would settle the projection numbers (§6.1) instead of relying on the v24
   session values.

---

## 7. The fix direction (for the coordinator — NOT implemented here)

### 7.1 Where

The existing hook point **`1DD2F` in `sub_0001DCF5`**
(`x86_recomp.1.cpp:21061`), i.e. inside `DarkwatchThirdPersonShotAim`
(`android/src/game/third_person_aim.cpp`, full file, 70 lines). Reuse the
existing hook point and guard structure; do not add a new hook site.

### 7.2 What

1. **Add a first-person branch** in `DarkwatchThirdPersonShotAim` (or relax
   the all-FirstPerson early-return in `DarkwatchThirdPersonAimTarget`,
   `graphics_camera.cpp:799-803`): when the firing player's camera mode is
   FirstPerson, compute the target from the **render camera**, not from the
   shoulder pose.
2. **The computation already exists — `AimPoint`** (`graphics_camera.cpp:278`):
   it takes an `(origin, forward)` pair, builds `end = origin + forward ×
   range` (range from weapon `+0x194`, or 1,000,000 if `+0xF5` unlimited),
   raycasts with the game's own trace (`0x1DF12B`, mask from `0x228EF`),
   and returns the hit point (or the ray end on a miss). Feed it the camera
   eye as origin and the **camera forward** (from the player camera's view
   matrix — the same pose data `ReadThirdPersonPose`, `:397`, already reads
   for the shoulder path) as forward.
3. **Write the result exactly as the hook already does:** overwrite
   `esp+0x6C` with `normalized(target − origin)`; keep the native eye
   origin (`esp+0x60`); keep the existing assist-clearing rule (clear
   `esp+0x88/0x8C` when the target actor differs from `esp+0x8C`); keep all
   existing guards (stack shape, resp vtable `0x41E948` + id `0x1B0`,
   `resp+0x20 == 1`, actor match, direction unit-length). The only guard
   that changes is the camera-mode gate.
4. **Aim mode needs no separate path:** the camera-forward ray is correct in
   both hip-fire and aim (zoom only narrows the FOV; the ray still goes
   through screen centre). Verify against the aim-mode projection
   (`5.449/2.515`) in testing, per test 3 in §6.4.

### 7.3 Risk

- **It touches ALL weapons going through `1DCF5`** — `1F503` is the shared
  Fire virtual in 5 weapon-component vtables (`0x417F14, 0x417FFC, 0x41811C,
  0x4181D4, 0x418414`), not just the crossbow. Every firearm's shot ray
  would now be camera-centred. That is the intended behaviour for an FPS
  (and matches what the shoulder path already does), but it is a broad
  change: verify with at least one other weapon (e.g. the pistol) that the
  shot still lands at the reticle and that no weapon depended on the native
  body-ray (e.g. a weapon whose design assumes a hip-fire spread).
- **It interacts with the native aim-assist fields** (`resp+0x30/+0x34`,
  `ctrl+0x150/+0x190`): the existing hook already clears assist when the
  target differs, and the same rule must apply in first-person — otherwise a
  stale assist target could redirect the camera-centred ray. The assist
  branch in `1DCF5` runs AFTER the hook, so the ordering is safe as long as
  the clearing is kept.
- **Melee/throw use separate paths** (`character_melee.cpp` /
  `character_throw.cpp`) and are unaffected — they do not go through
  `1DCF5`.
- **Scope guard:** if the coordinator finds the change needs more than the
  one hook + the mode gate (e.g. the camera-forward read proves unreliable
  in some mode), stop and report options instead of widening the change.
  In particular, do NOT "fix" it by writing `ctrl+0x170` itself — the hook
  comment states why: *"Do not change a global control vector: the other
  viewport, targeting and authored cameras own it."* Overwriting the
  stack-local direction at `1DD2F` is the contained change.

---

## 8. Honest limits

- The per-frame writer of `ChazControl+0x170` in first-person hip-fire was
  **not definitively isolated** (11 `SetDirection` call sites, §4.3; the
  `9DB6C` matrix path has no callers in generated code). The (A)/(B)
  ranking in §6.3 is therefore the best-supported inference, not a proof.
- `sub_00022A2F` (trace), `sub_00022945` (result), `sub_00022761` (spawn),
  `sub_0001DC36` (muzzle struct) and `sub_0001BD5F` were read for call shape
  and argument flow, not fully decompiled. Their roles as stated (trace /
  result / spawn dispatcher / muzzle matrix / Fire-virtual caller) are
  established; internal details (e.g. the exact `22681` vs `22604` spawn
  branches) were not traced.
- The projection numbers (`projX=1.182`, `projY=2.561`) come from the v24
  session as recorded in `analysis/v25-build.md` / `v25-widescreen.md`; no
  session log with `cam:` lines was found in the workspace to re-verify
  them, and no `cam:` line exists from the video's own session. The 25°
  figure depends on those values; the screen-space fact (NDC −0.50/+0.52)
  does not.
- The bolt is a projectile (spawned by `22761` with a velocity derived from
  the direction); its flight (gravity drop, muzzle offset) was not traced,
  so the 5 px Y residual in §6.3 is not fully accounted for.
- The button→`1BD5F` hop (Shoot button to the Fire virtual) was not traced;
  it is a vtable call, not a direct call in generated code.
- The ammo counter reading 12 in all frames leaves open whether a shot was
  actually fired in the clip; the analysis treats the spark/cloud as the
  shot's impact as the user describes it.

## 9. Reference — key addresses

| Item | Location |
|---|---|
| Fire function `1DCF5` | `android/generated/game/x86_recomp.1.cpp:21016` |
| Hook call (1DD2F) | `x86_recomp.1.cpp:21061` |
| Response init `1C2EE` | `x86_recomp.1.cpp:15520` |
| Dispatch `216560` | `x86_recomp.66.cpp:21794` |
| `1B0` handler `9B9F1` | `x86_recomp.17.cpp:9044` |
| `SetDirection` `9B751` | `x86_recomp.17.cpp:8466` |
| Fire wrapper `1F503` (sole caller of 1DCF5, `:851`) | `x86_recomp.2.cpp:806` |
| Fire virtual caller `1BD5F` (calls 1F503, `:14554`) | `x86_recomp.1.cpp:14515` |
| Muzzle struct `1DC36` | `x86_recomp.1.cpp:20850` |
| Trace init `22492` / spawn `22761` / result `22945` / trace `22A2F` | `x86_recomp.2.cpp:10725 / 11398 / 11829 / 12048` |
| ChazControl vtable | XBE `0x41F878` (`+0x20 → 0x9CE38`) |
| Default vector global (BSS, (0,0,0)) | `0x4B7A20` |
| Hook `DarkwatchThirdPersonShotAim` | `android/src/game/third_person_aim.cpp` (70 lines) |
| `DarkwatchThirdPersonAimTarget` (FP early-return) | `android/src/game/graphics_camera.cpp:799-803` |
| `AimPoint` (reference raycast) | `android/src/game/graphics_camera.cpp:278` |
| `DarkwatchThirdPersonReticle` | `android/src/game/graphics_camera.cpp:855-861` |
| Camera viewport field `+0x58`; full = `{0,0,1,1}` | `graphics_camera.cpp:365`, `PlayerValid` `:96` |
| Split-screen configs (selected by `FA277`) | `graphics_camera.cpp:23-47` |
| XBE | `iso/default.xbe` (SHA-256 `72fc8033…`, title `0x43430016`, XDK 5849); `.rdata` fileoff = VA − `0xBF20`; code fileoff = VA − `0x10000` |
