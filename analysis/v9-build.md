# Darkwatch-Android v9 — touch Look (analógico direito) por posição

**Data:** 16/11/2026 ~05:20 -03
**Versão:** versionName `1.8`, versionCode `1794816470`
**APK:** `~/workspace/darkwatch-android/android/app/build/outputs/apk/release/app-release-signed.apk`
(53.019.766 bytes; SHA-256 `8b539700fdfed971d298b4ab8040ec5ba45a461eb5ae2dd038b78678a77c19bc` —
o `app-release.apk` é byte-idêntico; o Gradle assina direto com a chave do
projeto e o `-signed` é a cópia de entrega, como na v8.)
**Status:** só o touch Look. Nenhuma mudança de vídeo, diagnósticos `movie:`,
flush, Jump/remap da v7, cheats, persistência, HD UI ou GTAO. Mouse físico e
giroscópio seguem fora de escopo.

## 1. Como o Revelations faz (confirmado no código, não no relato)

Host `~/workspace/re-survivor-host-v18/nxnative/dm/android/front_android.c`:

- **Stick flutuante** (`:846-849`): toque na metade direita (`dx0 >= W * 0.5f`)
  fora de qualquer controle (`c < 0`, `ctl_at()` primeiro — botão sob o dedo
  sempre vence), com o overlay visível e o toggle `DM_TOUCH_DRAG_AIM` ligado,
  cria o stick onde o dedo pousou: `g_aim.id = id; g_aim.cx = dx0; g_aim.cy = dy0`
  (raio = o do `stick_r` do layout, ou `H * 0.1f`). Um dedo de mira por vez
  (`g_aim.id < 0`); o dedo é engolido (nunca vira toque do jogo).
- **`shape_mag()`** (`:146-150`): deadzone `g_touch_deadzone = 0.10f`, range
  `1.0f` — 0 na deadzone, rescale linear até cheio, direção preservada.
- **Mapeamento** (`:876-884`): offset do centro / raio → magnitude 0..1; o
  centro segue o dedo além do raio (`:878`, como no iOS); `s = shape_mag(m) *
  g_touch_sens`, clamp 1; `rx = dx/d * s * DM_STICK_MAX`, `ry = -dy/d * s *
  DM_STICK_MAX` (direita → rx positivo; cima → ry positivo; sem inversão).
- **Sensibilidade** (`:299-300`): `DM_TOUCH_AIM_SENS`, default 1.0, clamp
  0,5–3,0. **Toggle** (`:239`, `:295`): `DM_TOUCH_DRAG_AIM`, OFF por padrão
  (lido uma vez, `atoi` do env).
- **Gating:** fora de menus/text-entry (o `touch` do jogo só roda com
  `!g_menu`); o dedo de mira termina com o levantamento (`:872`).

## 2. O que estava quebrado no Darkwatch (confirmado no código)

Tudo verificado antes de editar; nenhum nome presumido:

- O produtor existe inteiro: `android/native/touch.cpp:5-6` documenta o
  desenho ("a drag on the right turns the view as the mouse does");
  `Role::Look` existe (`:510`); `FingerDown` (`:959-968`, hoje ~`:1020`)
  atribui `Look` a toque fora de botão, fora dos menus, com `x >= 42%`
  (`kStickZone`, `:631`); `FingerMove` (`:1039-1042`) acumula deltas em
  `g_touch_dx/dy` com `k = kLookCounts / Width()` (`kLookCounts = 1800`,
  `:632`); `TakeMouse` (`:327-338`) drena os deltas com `touch_sensitivity`.
- **A quebra:** ninguém consome `TakeMouse` no Darkwatch — o único chamador
  no workspace é o hook `MouseLook` do Black
  (`host-ref/black-android/src/game/mouse.cpp:46`), nunca portado
  (`android/src/game/mouse.cpp` não existe) — e `touch::Apply`
  (`:1167-1192`) nunca escrevia `rx/ry`: só botões, `analog[]` e `lx/ly`.
  O `p.rx/p.ry` de `touch.cpp:364-365` é só o caminho do TECLADO
  (`held.stick[4..7]`, look keys 20..23). O arraste acumulava deltas que
  jamais eram lidos.
- O padrão que funciona é o do stick esquerdo: toque → `Role::Stick` →
  `UpdateStick` (`:853-861`) → `g_stick_x/y` → `Apply` escreve `pad.lx/ly`
  (`:1185-1188`).
- Detalhes confirmados e preservados: botões da direita cobrem quase tudo com
  folga de 1,25× o raio (`HitButton`, `:835-843`) — "botão vence, Look só onde
  não há botão" já existe no `FingerDown`; só `fire`/`fire_left` têm
  `look = true` (`:532-533`); `layout.toml` não existe no repo (gerado em
  runtime por `SaveLayout()`/`LoadLayout()`, `:698-736`).
- `touch_sensitivity`: `android/src/common/options.h:37`, default `1.0f`;
  menu (`android/src/common/menu.cpp:550-553`) em décimos, faixa **0,1–5,0**.
- Ordem no `Poll` (`android/native/input.cpp:774-805`, confirmada): `Apply`
  roda **depois** de `ShapeSticks(p)` — o que `Apply` escreve em `rx/ry`
  não passa de novo pela deadzone/sensibilidade do analógico direito do
  jogo, igual ao `lx/ly` do stick esquerdo.

## 3. O que mudou (só `android/native/touch.cpp`)

Modelo por **posição**, não por delta drenado — espelho do Revelations +
do stick esquerdo. `TakeMouse` intocado (segue existindo para mouse/giro).

| Mudança | Linhas |
|---|---|
| Estado: `g_look_x`, `g_look_y` (-1..1, y para cima), ao lado de `g_stick_x/y` | 658 |
| `ShapeLook()`: deadzone 0,10 + rescale linear, cópia do `shape_mag()` do Revelations | 874–879 |
| `UpdateLook()`: acha o dedo Look (ou, sem ele, o primeiro dedo de botão com `look = true`); offset da origem / raio do stick (`Radius(kStick)`, o mesmo conceito do `UpdateStick`), clamp em 1, `s = ShapeLook(len) * clamp(touch_sensitivity, 0.1, 5.0)`, clamp 1; `g_look_x = dx/len * s`, `g_look_y = -dy/len * s` (direita → rx+, cima → ry+). Zero fora dos menus (`InMenus()` no início — um dedo que ficou pressionado quando o menu abriu para de girar e retoma ao fechar, pois o `Recount` do `Apply` recalcula a cada poll) e zero sem dedo Look | 881–915 |
| `Recount()`: chama `UpdateLook()` — o vetor acompanha dedo descendo/subindo | 936 |
| `FingerMove()`: dedo Look ou de botão-look recalcula o vetor ao mover (o acúmulo de deltas em `g_touch_dx/dy` continua como antes, para o `TakeMouse`) | 1099 |
| `Apply()`: escreve `pad.rx/ry` a partir do vetor, espelhando o bloco `lx/ly` — só enquanto o vetor é não-zero, para o analógico direito de um controle físico passar intacto quando não há dedo Look | 1252–1256 |

Não mexido: `kButtons`/`kPlaces`/remap, `TakeMouse`, `kLookCounts`,
`HitButton`, `FingerDown` (gating e prioridade botão > Look intactos),
nenhum indicador visual novo, nenhum toggle novo, `input.cpp`, `vulkan.cpp`,
`main.cpp`.

## 4. Verificação do APK (feita por mim, antes da entrega)

- **Build:** Gradle `BUILD SUCCESSFUL` em 1m 2s (49 tasks: 18 executadas,
  31 up-to-date; `buildCMakeRelWithDebInfo[arm64-v8a]` executada). Ambiente:
  proxy 8888 OK, CA vivo `3E:3B:88:06…` já no truststore como
  `hatch-egress-live-4` (sem reimport), JDK 17 do sistema,
  `ANDROID_HOME=/home/hatch/Android/Sdk`, NDK 28.2.13676358, `clang`/`ld.lld`
  do NDK no PATH.
- **Incidente da 1ª tentativa:** falhou em 1m 4s travada no lock do journal
  do Gradle (`Timeout waiting to lock journal cache (/root/.gradle/caches/
  journal-1)`, dono PID 13859). Verifiquei: o PID 13859 já não existia (lock
  obsoleto do daemon da v8, morto no restart) e o único daemon vivo (PID
  15496) era o meu. Não matei nada — só relancei com o mesmo versionCode e a
  build passou. (Lição: o Gradle roda como root e usa `/root/.gradle`; o
  `~/.gradle/wrapper/dists` vazio não significa Gradle perdido — a
  distribuição 8.7 vive em `/root/.gradle/wrapper/dists`.)
- **Arquivo:** `app-release-signed.apk`, 53.019.766 bytes, mtime 16/11 08:10
  (UTC); `app-release.apk` byte-idêntico (SHA-256
  `8b539700fdfed971d298b4ab8040ec5ba45a461eb5ae2dd038b78678a77c19bc` nos dois).
- **Badging:** package `com.cowkillers.darkwatch`, versionCode `1794816470`,
  versionName `1.8` (também no `output-metadata.json`).
- **Assinatura:** `apksigner verify` (build-tools 36.1.0) exit 0; certificado
  SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8`
  (chave do MvC2 — a certa). Nota: o `apksigner` do build-tools 34.0.0 não
  aceita `verify --print-certs` ("Unsupported command") — usar o 36.x.
- **Prova da v9 no artefato** (`.so` não-stripado do link desta build,
  `intermediates/cxx/RelWithDebInfo/1m2l1xh6/obj/arm64-v8a/libmain.so`,
  linkado 16/11 08:09:46): símbolos `touch::(anonymous namespace)::
  UpdateLook()` (`0xcca2cc`), `g_look_x` / `g_look_y` (`.bss`). O
  `libmain.so` do APK é byte-idêntico ao stripado desse mesmo link (SHA-256
  `a983176f1fb3366feb08e8d244319989a94663e737092e70d8045ddd3d2eb55e` nos dois).
- **Ship gate: PASS** — `llvm-nm -D` no `libmain.so` do APK: 509 indefinidos
  (mesma contagem da v6/v7/v8), **zero com prefixo de projeto**
  (`fps60_`, `settings_`, `larecomp`, `adrenotools`, `hook_`,
  `_ZN5touch`, `_ZN5input`, `_ZN4game`, `Darkwatch`) — o resto é sistema
  (SDL3 67, pthread 12, libc/Vulkan).
- **Preservado** (strings no `libmain.so` do APK): `movie: decoded` (1),
  `movie: guest raw` (1), `movie: draw pipe=` (1), `movie: present draws=`
  (1), `movie: bind` (2), `HRTF spatial table installed` (1),
  `input: touch guest_port=` (1), `%.0f FPS` (1), `jump` (5). Aviso único
  do build: `extractNativeLibs` no manifest (pré-existente, sem relação).
- Verificação em `~/workspace/darkwatch-android/build/verify/v9/`:
  `lib/arm64-v8a/libmain.so` extraído, `undef.txt`, `v9-build.log`,
  `v9-versioncode.txt`.

## 5. O que testar no S23

Instalar por cima da v8 (mesma assinatura — sem desinstalação limpa).

1. **Arraste na direita → câmera vira.** Em gameplay, arrastar o dedo numa
   área livre da metade direita (fora dos botões): a câmera gira no sentido
   do arraste — direita vira para a direita, para cima olha para cima. O
   stick é flutuante: começa onde o dedo pousou; soltar o dedo para a câmera.
2. **Magnitude:** arraste curto (dentro dos ~10% do raio) não vira nada
   (deadzone); arraste até o raio do stick esquerdo vira no máximo; além do
   raio, não acelera mais (clamp).
3. **Sensibilidade:** em Recomp Settings → TOUCH, mudar `touch_sensitivity`
   (default 1.0): valor maior gira mais rápido no mesmo arraste; voltar a
   1.0 e confirmar o comportamento normal.
4. **Menus não atrapalhados:** no título (PRESS START) e nos menus, arrastar
   na direita não gira nada nem move seleção — D-pad + Enter + START
   continuam como na v5. Abrir o menu no meio de um arraste de Look para a
   câmera e confirmar que ela retoma ao voltar ao jogo.
5. **Tiro continua funcionando e o arraste a partir dele gira a câmera:**
   segurar `fire` atira; arrastar o dedo a partir do botão de tiro (sem
   soltar) gira a câmera enquanto continua atirando; o `fire_left` faz o
   mesmo. Soltar o tiro zera a câmera.
6. **Convivência:** com o dedo esquerdo no stick de movimento e o direito
   arrastando na direita, andar + virar ao mesmo tempo; o pulo (Y), melee
   (X), use (A) e reload (B) da v7 continuam iguais.
7. **Vídeo (regressão):** intro + menu como na v8 — o log da sessão deve
   trazer os `movie:` por endereço (`decoded`/`guest raw` do menu
   `82BA3080`, `draw pipe=`, `present draws=`) como antes.
