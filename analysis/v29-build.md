# Darkwatch v29 — build report (2026-11-19)

## Identity (verified by me before delivery)
- **versionName 3.7**, **versionCode 1795072402** (fresh Unix timestamp, > 1795019232)
- **APK:** `build/verify/v29/app-release-signed.apk` — **53,057,219 B**
- **SHA-256:** `f0e27a9f2504b267faa6418678d100beeda5cd539ef7ce00fae27f79ee444ca7`
- **Signature:** apksigner verify exit 0, cert SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` (project keystore)
- **Badging:** package `com.cowkillers.darkwatch`, versionCode 1795072402, versionName 3.7
- **Build:** BUILD SUCCESSFUL on attempt 1. The first build run (large 280x52 button) was stopped mid-build by the user's 04:12 refinement — the coordinator killed the Gradle process before any APK was produced, changed the button to the pill, and rebuilt. The in-flight versionCode 1795072294 was discarded; the delivered build uses fresh 1795072402. No lock contention. Build log: `build/v29-build.log`; script: `build/v29-build.sh`.
- **Delivered:** 2026-11-19 ~04:17 -03, via chat (fits <100 MB), install over v28

## The change: Donate button (Setsuna pattern, adapted)
- **User order (04:08):** "Adiciona o botão de Donate no launcher como fez no I'm Setsuna". **Refinement (04:12):** "Na mesma cor do launcher e nada gigante algo pequeno e visível" — so the button is a compact pill, NOT a full-width button.
- **The button (both layouts, portrait + landscape):** 4th button `@+id/button_donate`, **150dp x 36dp**, marginTop 12dp, `layout_gravity="center_horizontal"`, background `@drawable/btn_secondary` (same launcher colour; rounded rect, 10dp radius — reads as a pill at 36dp height), text "Donate" (`@string/launcher_donate`), `dw_moonlight_pale`, **14sp**, letterSpacing 0.08. The three existing buttons (Jogar/Importar/Opções) are untouched (still 280x52).
- **The dialog ("Donate via Pix", same as Setsuna v21/v22, adapted to the Darkwatch palette):** `LauncherActivity.java` `showDonateDialog()` (line 325) — AlertDialog with `R.style.DarkwatchDialog`, title `donate_title`, custom `ScrollView` + vertical `LinearLayout` view (scrolls, so it fits in landscape too): QR in a white rounded card (140dp, from assets `donate_pix_qr.png` — dialog still shows the text if the asset is missing), name bold centered, "Chave Pix" label + key, "Copia e cola" label + payload in a navy rounded box, two copy buttons side by side (btn_secondary style), negative button "Fechar". `copyPixToClipboard()` (line 437) — ClipboardManager + Toast. Uses the `dialog` field (one at a time). Darkwatch palette throughout (`dw_moonlight_pale` primary, `dw_moonlight` secondary, `dw_navy` payload box, white QR card).
- **Pix values:** the public repo ships placeholders (name `SEU NOME AQUI`, PIX_KEY `SUA-CHAVE-PIX-AQUI`, PIX_PAYLOAD `SEU-PAYLOAD-PIX-AQUI`); the release APK was built locally with the real values. QR asset (`donate_pix_qr.png`, 5595 B) is not in the repo — the dialog handles a missing asset gracefully.
- **Privacy:** the real Pix key/payload went ONLY into the local Darkwatch source for this APK. Nothing was pushed to GitHub and no commit was made. The constants carry a comment that the public repo uses placeholders (`SUA-CHAVE-PIX-AQUI` / `SEU-PAYLOAD-PIX-AQUI`) — the Darkwatch public repo must get placeholders too when its source is updated.
- **10 strings** added to `strings.xml` (`launcher_donate` + 9 `donate_*`).
- **Files changed (launcher only):** `LauncherActivity.java`, `res/layout/activity_launcher.xml`, `res/layout-land/activity_launcher.xml`, `res/values/strings.xml`, plus `assets/donate_pix_qr.png`. No game/host code touched.

## Verification (all by me, absolute paths)
- apksigner verify exit 0, cert `f2863c0f…54553fd8` ✓
- aapt2 badging: `com.cowkillers.darkwatch`, 3.7, vc 1795072402 ✓
- Size 53,057,219 B + SHA-256 match the builder's report ✓
- Ship gate (llvm-nm -D on extracted libmain.so): **509 undefined, 0 with project prefix**; `touch::LookActive()` and `touch::AddLook(float, float)` defined (T) ✓
- All v28 proof strings present at exact counts: `aimcam:` ×1, `bboxskip=` ×1, `NP+BB` ×1, `shot: fp native=` ×1, `emit:` ×1, `bbox=` ×2, `cam: world=` ×1, `fog: start=` ×1, `aim: on/off/draw` ×1 each, `effect: attenuated/draw` ×1 each, `ghost: draw` ×1, `audio: voice rate=` ×1, `EDIT CONTROLS POSITION` ×1, `movie: dev96C=` ×1, `movie: quad submitted` ×1, `HRTF spatial table installed` ×1, `input: touch guest_port=` ×1 ✓
- **Donate confirmed in the binary:** classes.dex — `Donate` ×3, `donate_pix_qr.png` ×1, `Chave Pix` ×1, `SEU NOME AQUI` ×1, PIX_KEY ×2. String pool (aapt2 dump strings): #17 Chave Pix copiada, #18 Copiar código, #19 Não foi possível copiar., #20 Copiar chave, #21 Chave Pix, #22 Copia e cola, #23 Donate via Pix, #25 Donate ✓
- **QR asset inside the APK:** `assets/donate_pix_qr.png`, 5595 B ✓
- **Pill confirmed in the COMPILED layouts (both orientations):** portrait (res/d8.xml) 4th Button — 150.000000dp x 36.000000dp, marginTop 12.000000dp, textSize 14.000000sp, layout_gravity 0x00000001 (center_horizontal); landscape (res/sP.xml) 4th Button — same values ✓ (Note: the compiled layout resource paths are obfuscated — `res/layout/activity_launcher.xml` does NOT exist in the APK; the compiled files are `res/d8.xml` + `res/sP.xml`.)
- Manifest: LauncherActivity configChanges 0x2274, DarkwatchActivity 0x2ff4 ✓
- Source scope by mtime: only LauncherActivity.java (11-19 04:11), the two layouts (11-19 04:13), strings.xml (11-19 04:10), QR asset (11-19 04:10) changed today; `native/vulkan.cpp` 11-18 13:26 (v28), `graphics_camera.cpp` / `third_person_aim.cpp` 11-18 08:00 (v26) untouched ✓
- Only the `-signed` file delivered (never the no-suffix `app-release.apk`)

## Test instructions given
Install over v28. Tap Donate: the dialog must open with the QR, his name, the Pix key and the copy-and-paste code; "Copiar código" and "Copiar chave" must copy. Also test the v28 white-stain fix (hold aim in the mine and the cemetery) and the v26 shot fix (shoot while moving/turning).
