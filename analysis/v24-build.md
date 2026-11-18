# Darkwatch Android v24 — camera/dust diagnostic (build report)

**Version:** 3.2, versionCode **1794857056** — diagnostic ONLY, no rendering change, no fix.
**Scope:** only `android/native/vulkan.cpp` changed. Everything else untouched.

## What changed (only `native/vulkan.cpp`)

### New function `LogCameraDiag()` (:975–1002)

Reads the camera values behind the displaced dust directly from guest memory,
once per second of session time, on the render thread:

```cpp
static void LogCameraDiag() {
    static std::chrono::steady_clock::time_point last{};
    auto now = std::chrono::steady_clock::now();
    if (now - last < std::chrono::seconds(1)) return;
    last = now;
    const uint32_t world = mem::IsCommitted(0x4DF160) ? kernel::R32(0x4DF160) : 0;
    const uint32_t part = mem::IsCommitted(0x4DF1A0) ? kernel::R32(0x4DF1A0) : 0;
    auto field = [](uint32_t cam, uint32_t off) {
        if (!cam) return 0.0f;
        const uint32_t va = cam + off;
        if (!mem::IsCommitted(va)) return 0.0f;
        const float v = *static_cast<const float*>(kernel::HostPtr(va));
        return std::isfinite(v) ? v : 0.0f;
    };
    const float ox = field(part, 0x78), oy = field(part, 0x7c);
    const float projx = field(part, 0x70), projy = field(part, 0x74);
    const float nearp = field(part, 0x80), farp = field(part, 0x84);
    const float wox = field(world, 0x78), woy = field(world, 0x7c);
    LOGI("cam: world=%08X part=%08X ox=%.4g oy=%.4g projx=%.4g projy=%.4g near=%.4g far=%.4g wox=%.4g woy=%.4g",
         unsigned(world), unsigned(part), ox, oy, projx, projy, nearp, farp, wox, woy);
}
```

### Call site (:3728)

In the per-draw constant setup, right after the v23 fog log:

```cpp
LogFogConstants(s);  // v23: `fog:` — the fog the shaders actually get
LogCameraDiag();  // v24: `cam:` — the camera values behind the displaced dust
```

## How the camera values are read (verified in code before writing)

- **Pointer vs struct — verified:** `0x4DF160` holds a POINTER to the world
  camera struct: `sub_00128AB0` (`x86_recomp.35.cpp:17563`) takes the camera
  as an argument (`mov esi, [ebp+0x0C]`) and stores it (`mov [0x004DF160],
  esi`, :17580), then reads fields from it (`[esi+0x70]` etc.). `0x4DF1A0`
  is read/written as an absolute global holding a pointer in several places
  (`x86_recomp.33.cpp:12444, 14698, 19514`). Both globals are 0x40 bytes
  apart. The diagnostic reads the pointer first, then the struct fields
  through it — it never treats the global itself as the struct.
- **Field offsets (from the REA report, cross-checked in the generated
  code):** +0x70 projX, +0x74 projY, +0x78 ox, +0x7c oy, +0x80 near, +0x84
  far. Verified: `sub_00128AB0` reads `[esi+0x78]` and multiplies by
  `[esi+0x70]` (`fld [esi+0x78]; fmul [esi+0x70]`, stored to `0x492D24`);
  `sub_001CD874` (`x86_recomp.56.cpp:17444`) reads `[esi+0x70]/[esi+0x74]`
  and `[esi+0x80]/[esi+0x84]` — its only `+0x78` is `[esp+0x78]`, a stack
  slot, not a camera field. So the particle projection really does not read
  ox/oy from the camera.
- **Guards — why they are needed:** the guest mapping is a 4 GB reservation
  (`mmap` PROT_NONE) with only committed pages readable (`sdk/runtime/kernel/
  memory.cpp`: `g_base` + `kContiguousBase`/`kWriteCombineBase` windows +
  on-demand commits). A null or stale camera pointer dereferenced through
  `HostPtr` could hit a PROT_NONE page and SIGSEGV. So every read is
  guarded: null pointer → 0; `mem::IsCommitted(va)` false → 0 (cheap bitmap
  check, `InPhysical(va) || g_committed[va >> 12]`); non-finite float → 0.
  The globals themselves are guarded the same way. A bad pointer logs zeros,
  never a crash.
- **Throttle:** static `last` timepoint, 1 Hz, same pattern as the v23 fog
  log. `LogCameraDiag()` is called once per draw (from the constant setup),
  but the body returns early 60×/s. One line per second, ~120 bytes — no
  measurable cost.
- **Thread:** render thread (called from the draw constant setup, same place
  as `LogFogConstants`). The game thread writes the camera pointers; a torn
  float read would show as non-finite and be logged as 0.

## Log line format

```
cam: world=%08X part=%08X ox=%.4g oy=%.4g projx=%.4g projy=%.4g near=%.4g far=%.4g wox=%.4g woy=%.4g
```

- `world` = pointer value at guest `0x4DF160` (world camera).
- `part` = pointer value at guest `0x4DF1A0` (particle camera).
- `ox/oy/projx/projy/near/far` = fields at +0x78/+0x7c/+0x70/+0x74/+0x80/+0x84
  of the PARTICLE camera (pointed to by `part`).
- `wox/woy` = ox/oy of the WORLD camera (pointed to by `world`), on the same
  line so one line compares both.

## Decision table for the next log

| What the log shows | Verdict |
|---|---|
| `ox` or `oy` != 0 (particle camera), while `wox`/`woy` match them | **Candidate 1 PROVEN:** the particle projection ignores a nonzero view-window offset the world projection includes — the whole particle layer translates by exactly that offset. The fix is to inject ox/oy into the particle projection (host-side, in the particle shader constants or by patching the projection the particle code builds). |
| `world` != `part` (different pointers), or the two cameras' fields differ | **Candidate 2 PROVEN:** particles and world use different cameras — the particle layer uses a different view/projection. The fix depends on why they diverge (camera transition, vehicle/cinematic camera). |
| `ox`/`oy`/`wox`/`woy` all 0 AND `world` == `part` AND projx/projy/near/far sane | **Candidates 1–3 DEAD:** in normal fullscreen the offsets are zero and the cameras agree. The displacement is then the emitter update (candidate 4 — vehicle matrix from the previous frame) or something outside the camera. Next diagnostic would log the emitter/vehicle matrix per frame. |
| `part` == 0 or `part` == `world` but fields are 0 | The particle camera global is not populated on this path — the read is not reaching the particle camera. Re-check which global the particle code actually uses (attach path `sub_00117570`). |
| `ox`/`oy` nonzero but tiny (e.g. 1e-4) | Noise/rounding, not the displacement. The dust shift is large (whole screen side), so the offset must be large (order 0.01+ in NDC-ish units) to explain it. |

Also compare `projx`/`projy` against the world camera's (not logged — if
needed, a later version adds them): candidate 3 (aspect 4:3 in particles vs
2.1667 in world) would show as `projx/projy` implying a 4:3 aspect while the
world uses the phone aspect. A photo/video of the train with the dust on the
left distinguishes translation (#1/2) from compression (#3) independently.

## Honest limits

- This version only diagnoses. It does not change any projection, does not
  move any particle, does not touch the bloom, the D955F skip, or any render
  state.
- The `cam:` line samples the cameras once per second. A transient
  divergence lasting < 1 s (e.g. a single-frame camera cut) can be missed;
  the train section is continuous gameplay, so a persistent offset — the
  kind that displaces all dust — will be caught.
- The particle draws themselves are still invisible to the ghost/aim logs
  (no texture < 128x72 in any session). If the cameras agree and ox/oy are
  zero, the next step is a draw-level diagnostic of the particle billboards
  (positions/UVs), not another camera read.
- `oy` (+0x7c) is read raw from the struct; neither projection function
  showed a `+0x7c` read in its body, so `oy` may always be 0 even when `ox`
  is not. The decision keys on `ox` first.

## Verification (done by me, absolute paths)

- **APK:** `app-release-signed.apk` — **53,044,861 bytes**, SHA-256
  `0b742b0a7da84b7227204d759fcdb88a8afcf85a9bcd09f3ba42d312db7563ed`,
  versionName **3.2**, versionCode **1794857056**, package
  `com.cowkillers.darkwatch`.
- **Signing:** `apksigner verify` exit 0 on the `-signed` file, cert
  `f2863c0f…54553fd8` (project key). The no-suffix file is again a different
  cert (`096ef196…` — the daemon's key) — not delivered.
- **Ship gate PASS:** full-path `llvm-nm -D`: **509** undefined, **zero**
  project-prefix symbols.
- **Proof strings in `libmain.so` (all present):** `cam: world=` ×1 (NEW),
  `fog: start=` ×1, `aim: on` ×1, `aim: off` ×1, `aim: draw` ×1,
  `effect: attenuated` ×1, `effect: draw` ×1, `effect: vs src` ×3,
  `effect: ps src` ×3, `effect: target` ×1, `ghost: draw` ×1,
  `audio: voice rate=` ×1, `EDIT CONTROLS POSITION` ×1, `movie: dev96C=` ×1,
  `movie: quad submitted` ×1, `HRTF spatial table installed` ×1,
  `input: touch guest_port=` ×1. `touch::LookActive()` /
  `touch::AddLook(float, float)` defined (T, demangled).
- **Manifest:** LauncherActivity `0x2274`, DarkwatchActivity `0x2ff4`.
- **Launcher hashes = pre-v11 values** (all three match).
- **Scope verified by mtime:** ONLY `native/vulkan.cpp` changed today;
  d3d8.cpp (v16), mixer.cpp (v18), touch.cpp/graphics.cpp (v17), main.cpp
  (v6), input.cpp/host.h (v23) all untouched. v16 BackBufferScale block
  present in d3d8.cpp (:387–391); v18 `double step = v.applied_step;` present
  in mixer.cpp (:746); v22 skip intact (`kEffectPHash` :3093, skip
  :3964–3970).
- **Verified copy (byte-identical, same SHA-256):**
  `build/verify/v24/app-release-signed.apk`.

## Build incidents

- First build failed on a Gradle journal lock held by another instance (PID
  19561, `Timeout waiting to lock journal cache`). Fixed per the known
  procedure: `./gradlew --stop` (2 daemons stopped) + deleted the project's
  `.gradle` directory; rebuild `BUILD SUCCESSFUL in 1m 25s`.
- Proxy was alive, system Java missing (Temurin used), no TLS/CA issue, no
  quota blow.
- versionCode 1794857056 (fresh Unix timestamp > 1794850984, v23).

## Test instructions for the user

Install over v23, play into the train section with the dust visible, keep
playing ~30 s (the `cam:` line fires once per second), send the new log.
Expected in the log: one `cam:` line per second with real pointer values and
fields — compare `ox`/`oy` against 0 and `world` against `part` using the
decision table above. `effect: attenuated 0` must still fire once, and the
`fog:`/`aim:`/`ghost:` lines continue as in v23.
