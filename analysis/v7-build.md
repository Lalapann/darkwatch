# Darkwatch-Android v7 — botão de pulo + diagnóstico do vídeo pós-upload

**Data:** 16/11/2026 ~02:21 -03
**Versão:** versionName `1.6`, versionCode `1794795523`
**APK:** `~/workspace/darkwatch-android/android/app/build/outputs/apk/release/app-release-signed.apk`
(53.018.898 bytes; o `app-release.apk` sem sufixo é byte-idêntico, mesmo SHA-256 —
o Gradle assinou direto com a chave do projeto; entregar SEMPRE o `-signed`.)
**Status:** build diagnóstica — o pulo é fix, o vídeo é SÓ diagnóstico (nenhum fix
provado existe; ver §3).

## 1. O que o log da sessão provou sobre o vídeo (log_001, 522 linhas, 150,722 s)

- **Bind OK:** às 11,039 s, `movie: quad submitted 640x480 fullscreen=1`; o bind é
  `stage=0 data=82EA3080 fmt=0x06 1024x512 depth=1 cube=0 target=0 target_gw=0
  target_gh=0 as_target=0` — a textura do filme liga como textura GUEST, NÃO como
  target: **não há colisão com target obsoleto** (a hipótese da v4 morreu).
- **Upload OK:** os `movie: guest upload` têm assinaturas que MUDAM a cada quadro
  (3471BC55… → 118CCCDE… → 40C71EB0… → 1B2907D0…) — quadros novos e frescos ESTÃO
  sendo subidos para a GPU.
- **E a tela fica preta** (relato dele + fundos pretos nos prints). Ou seja: bind OK,
  upload OK, quad submetido — **a imagem some DEPOIS disso, no sample/draw**.
- **Input provado funcionando:** `input: touch guest_port=0 connected=1` em vários
  momentos; gameplay 92–140 s com menu=0 — ele está JOGANDO no nível do trem.
- **HRTF:** a linha `dsound: HRTF spatial table installed: [0x3C62D4]=003AB4A9 count=3`
  disparou às 38,271 e 93,839 — o fix da v2 confirmado no log.
- **Achado novo da investigação v7:** o log da v4 é cego depois de 11,288 s — os caps
  `LOG_FIRST` (bind 16, upload 4, quad 1×) se esgotam no intro. O fundo do menu
  (`mainmenu.sfd`, a partir de ~41,7 s) é **inobservável** neste log. A v7 remove
  essa cegueira.

## 2. Botão de pulo — FIX (provado no código, não no palpite da tarefa)

A tarefa dizia "provavelmente `kAnalogA`". **Errado — e corrigido antes de aplicar.**

- A tabela Default do jogo (`src/game/graphics.cpp:192`, `kPresetActions[0]`,
  indexada pelo slot do pad) mapeia **Y (índice 11) → Jump, A (8) → Interact,
  B (9) → Reload, X (10) → Melee**. A indexação é validada pelo comentário da
  tabela ("Original presets use Up for grenades; Chieftain uses Down and Up
  selects powers" — preset 0 [0]=CycleGrenades, preset 1 [0]=SelectPower).
- Confirmação externa (pesquisa 15/11/2026): manual via Neoseeker ("X Button:
  Interact, O Button: Reload, Triangle Button: Jump" — PS2; equivalentes Xbox
  A=Interact, B=Reload, Y=Jump), SuperCheats FAQ ("Interact - X/A; Jump -
  Triangle/Y; Melee - Square/X"), GameFAQs PS2 ("Triangle - Jump"), GameSpot
  ("You'll jump with the triangle button... X = use, square = melee, circle =
  reload"), ChapterCheats ('Press "Y" (2) to double jump').
- O pulo DEPENDE do preset (Default=Y, Chieftain=A, Lefty=RT, Hopalong=LT,
  Hoss=B) — ele está no Default (perfil novo; `controller_preset` default -1).
- **Consequência:** a linha de botões do touch estava rotulada errado (herdada do
  Black, nunca adaptada): a tabela `kActions` (`native/touch.cpp:89`) dizia
  reload→A(0), melee→B(1), interact→X(2), suppressor→Y(3) — contradizendo o
  manual E a tabela de presets. Não existe ação Suppressor em nenhum botão do
  pad em nenhum preset ("TOGGLE SUPPRESSOR" só existe como string de tradução e
  entrada de tecla PC, tecla T).

**Edições em `android/native/touch.cpp` (verificadas no fonte e no binário):**

1. `{"suppressor", "Suppressor", Icon::Suppressor, kAnalogY, When::Play}` →
   `{"jump", "Jump", Icon::Up, kAnalogY, When::Play}` (linha 551) — o botão
   antigo JÁ enviava Y, então era um botão de pulo disfarçado; renomear mantém
   índice e slot de `Place` nos 3 presets (o layout carrega por id em
   `layout.toml`, então uma posição customizada salva para "suppressor" não
   migra para "jump" — cai no `Place` do preset, mesma posição).
2. Rotação dos 3 irmãos analógicos, mesma evidência: melee `kAnalogB`→`kAnalogX`
   (536), use `kAnalogX`→`kAnalogA` (537), reload `kAnalogA`→`kAnalogB` (539).
   Rótulos inalterados.
3. **NÃO mexido nesta v7 (follow-up):** os botões de D-pad em gameplay
   (mode/health/weapon/map) também são suspeitos vs o preset Default
   (dpad_up=CycleGrenades, dpad_down=Cycle, dpad_left=LeanLeft,
   dpad_right=LeanRight); e a tabela `kActions` teclado→pad carrega o mesmo
   mapeamento deslocado (caminho de teclado, fora de escopo).
4. `ButtonMask` (`native/input.cpp:140`): analógico Y → bit 11 (`0x0800`); o log
   da sessão nunca mostra `buttons=0800` — ele nunca apertou o botão rotulado
   errado.

**Posição:** o botão Jump fica onde ficava o Suppressor — ao alcance do polegar
direito, sem cobrir fogo/mira (mesmo slot de `Place` nos 3 presets).
**Teste:** em gameplay, apertar Jump = pulo (Y); apertar 2× = pulo duplo de
vampiro. Recarregar agora é B, corpo a corpo é X, usar é A — conferir os três.

## 3. Vídeo — investigação completa, SEM fix provado (diagnóstico v7)

Relatório completo da investigação: `~/workspace/darkwatch-android/analysis/v7-video-after-upload.md`
(investigador filho, 16/11/2026 ~00:30 -03; log de 522 linhas lido integralmente
+ código inteiro).

**Provado que funciona:** bind OK, 4 uploads com sigs mudando, quad submetido às
11,039 s, UVs corretas (`u=0,625`, `v=0,9375`, dentro do frame 640×480), layout
`SHADER_READ_ONLY_OPTIMAL` antes do draw, sem falha de pipeline no log.

**Descartadas com prova:**
- Colisão com target (v4): morta — `target=0` em todas as 16 linhas; o check de
  dimensões NÃO deve ser aplicado.
- Conversão YUV errada: morta — `fmt=0x06` é `A8R8G8B8`, não YUY2 (`0x24`);
  `DecodeLevel` só faz `memcpy` por texel aqui. O D3D12 do PC usa o mesmo
  `DecodeLevel`.
- Linear×swizzled (CRI escreve linear, `DecodeLevel` lê Morton): única divergência
  real que sobra no caminho dos pixels — mas a simulação do unswizzle exato NÃO dá
  tela preta: frame branco decodifica com média 159/255 (só 37,5% preto); frame
  escuro realista, média 39,5. Daria imagem embaralhada e visível, não preto
  uniforme. Não é a causa primária.
- `describe failed header=00000000` às 0,822 s: ruído de boot — stages 0–3 ainda
  vazios durante o init; os mesmos stages ligam o filme às 11,039 s.
- UVs fora da área / retângulo dividido: descartado — UVs normalizadas dentro do
  frame; a divisão por `texsize` em `TexUv` só ocorre se `rect` (`d.linear`), que
  quase certamente é `false`.

**O número que decide tudo é a média do frame decodificado** vs a dos bytes crus
do guest. O diagnóstico da v7 (§4) mede os dois, sem mudar comportamento.

## 4. O diagnóstico da v7 (só log, sem mudar comportamento)

Todos em `android/native/vulkan.cpp` (salvo 4.4). Prova no artefato: as strings
estão no `libmain.so` (ver §6).

### 4.1 Bind: `linear/pitch/levels` + des-cega o menu
- `BindTexture`: a linha `movie: bind` ganhou `linear=%d pitch=%u levels=%u`
  (campos de `TextureDesc`: `d.linear`, `d.pitch`, `d.levels`).
- O `LOG_FIRST(16)` virou **primeiro bind por endereço `d.data` distinto**
  (`FirstMovieAddr(addr, 0)`, cap 8 endereços): o intro usa `82EA3080`; o menu
  pode usar outro endereço — hoje ele é invisível. Mata a hipótese `rect` (§3)
  com uma linha: `linear=0` → `rect=false` → sem divisão de UV; `linear=1` → a
  hipótese volta a valer.

### 4.2 Upload: estatísticas do frame decodificado E dos bytes crus
- `UploadTexture`, após o `DecodeLevel`, quando `1024x512 && l==0 && f==0`:
  média de R, G, B + fração de pixels com luma < 8 + primeiros 16 bytes em hex
  do `px` decodificado (amostrado a cada 4º texel):
  `movie: decoded data=%08X meanR=%.0f meanG=%.0f meanB=%.0f black=%.2f head=...`
  (`LOG_FIRST(4)`).
- `BindGuestTexture`, antes do `UploadTexture`, sobre os bytes crus do guest
  (`TotalSize(d)` bytes, amostrado a cada 16º byte): média + head:
  `movie: guest raw data=%08X mean=%.0f head=...` (`LOG_FIRST(4)`).
- O `movie: guest upload` (sig) também virou primeiro-por-endereço
  (`FirstMovieAddr(addr, 1)`).

### 4.3 Draw: estado do draw do quad + ordem no frame
- `Draw()`, após o `EnsurePipeline`, quando o stage 0 ligou a textura 1024×512
  como guest (`stages.movie0`, novo campo de `DrawTextures`, setado em
  `BindTexture`): `movie: draw pipe=%d vhash=%016llX phash=%016llX min=%u mag=%u
  mip=%u addrU=%u addrV=%u vp=%d,%d,%d,%d scissor=%d draw=%u` (`LOG_FIRST(4)`).
  `pipe` = pipeline criado (0/1); `vhash/phash` = `sh.vh/sh.ph`; min/mag/mip/
  addrU/addrV = TSS do stage 0; `vp` = `s.viewport`; `scissor` =
  `s.scissor_count`; `draw=` = índice deste draw no present (contador por
  present, zerado quando `presents_` avança).
- Early-returns logados para o mesmo caso: `movie: draw skipped glow=1 draw=%u`
  e `movie: draw skipped shader=1 draw=%u`.
- `Present()`: quando o present desenhou o quad do filme,
  `movie: present draws=%u` (total de draws do present, `LOG_FIRST(4)`) — fecha
  a hipótese de cobertura por draw posterior.

### 4.4 Quad do menu: logar o segundo quad
- `DarkwatchFitMovie` (`android/src/game/graphics_cinematic.cpp:128`): o
  `static bool logged_movie_quad` (só o primeiro quad da sessão) virou
  `logged_movie_quad[2]` — primeiro quad de cada `fullscreen` (intro `=1`,
  menu `=0`): prova se o quad do fundo do menu é submetido.

### 4.5 Tabela de decisão do próximo log
| O que o log mostra | Conclusão | Próximo passo |
|---|---|---|
| `decoded` mean alto (>40) + `guest raw` alto | Pixels decodificados bons; perda no sample/draw/present | Investigar shader/sampler/descritor do quad (§4.3) ou captura RenderDoc |
| `decoded` mean ~0 + `guest raw` alto | `DecodeLevel` destrói o quadro (mismatch linear×swizzled provado) | Fix direcionado: decodificar esta textura como linear (precedente de quirk por textura existe em `CreateTexture`, `kDwDecodeDxtOnCpuAlways`) |
| `decoded` mean ~0 + `guest raw` ~0 | O CRI escreveu preto (ou escreveu noutro buffer) | Investigar `sub_001FE01C` em runtime: ponteiro travado + pitch do Lock |
| `bind linear=1` | Hipótese `rect` viva: UVs divididas por (1024,512) → canto preto | Fix: tratar a amostragem desta textura como normalizada |
| Nenhum bind/quad do menu mesmo após 4.1/4.4 | O filme do menu nunca liga (falha distinta do intro) | Investigar o player do menu (`sub_001EEB26`, flag `+0x28`) |
| Quad é draw 1 de N com draws fullscreen depois | Cobertura por draw posterior | Identificar o draw que cobre (logar o tipo/prim de cada draw do frame) |

## 5. O que observar no próximo log do S23

1. `movie: bind ... linear=0/1 pitch=... levels=...` — fecha `rect` (§3); e binds
   com outro `data=` além de `82EA3080` (menu).
2. `movie: decoded ... meanR/G/B + black=` e `movie: guest raw ... mean=` — o par
   que decide entre decode e downstream (§4.2).
3. `movie: draw ...` — shader/sampler/viewport/scissor do quad + posição no frame.
4. `movie: quad submitted ... fullscreen=0` — prova que o fundo do menu é submetido.
5. `movie: present draws=` — total de draws do present com o quad.
6. Pulo em gameplay (Y, duplo = vampiro) + Recarregar (B) / Corpo a corpo (X) /
   Usar (A) — os três remapados.
7. Procedimento do teste: jogar 1–2 min passando pelo intro E pelo menu, fechar o
   jogo, exportar o log da sessão (`darkwatch_xbe-session_NNN.log` — o flush da
   v6 continua ativo).

## 6. Verificação do APK (feita por mim, antes da entrega)

- **Build:** Gradle `BUILD SUCCESSFUL`. Tentativa 1 falhou no `packageRelease` —
  `SigningConfig "release" is missing required property "keyPassword"`: o
  `app/build.gradle` lê `DARKWATCH_KEY_PASSWORD` além de
  `DARKWATCH_KEYSTORE_PASSWORD` (as duas são `android` neste keystore); a
  tentativa 2, com a variável exportada, passou em 4 s (o nativo já estava
  compilado na tentativa 1). Ambiente: proxy 8888 OK, truststore 122 entradas,
  Temurin JDK 17, `ANDROID_HOME=/home/hatch/Android/Sdk`, NDK 28.2.13676358.
- **Arquivo:** `app-release-signed.apk`, 53.018.898 bytes, mtime 16/11 02:21.
  `app-release.apk` byte-idêntico (SHA-256
  `bd986dd04bed0a2a3e068115e3b87df020d480a4fc0ab9c993ccdb1c60a5bbee` nos dois).
- **Badging:** package `com.cowkillers.darkwatch`, versionCode `1794795523`,
  versionName `1.6`.
- **Assinatura:** `apksigner verify` exit 0 nos dois arquivos; certificado
  SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8`
  (chave do MvC2 — a certa).
- **Prova no artefato** (`lib/arm64-v8a/libmain.so` extraído do APK, em
  `~/workspace/darkwatch-android/build/verify/v7/`): strings presentes —
  `movie: decoded` (1), `movie: guest raw` (1), `movie: draw pipe=` (1),
  `movie: present draws=` (1), `movie: draw skipped` (2: glow + shader),
  `linear=%d pitch=%u levels=%u` (1), `movie: bind stage=` (2),
  `movie: guest upload` (1), `movie: quad submitted` (1),
  `HRTF spatial table installed` (1), `input: touch guest_port=` (1),
  `%.0f FPS` (1); id do botão `"jump"` presente (1). Restos de "suppressor":
  só `TOGGLE SUPPRESSOR` (string de tradução) e `suppressor` (entrada de tecla
  PC, tecla T) — nenhum é o botão de touch.
- **Ship gate: PASS** — `llvm-nm -D`: 509 indefinidos, **zero com prefixo de
  projeto** (mesma contagem da v6; o 509º é `setenv@LIBC`, sistema). Glue
  symbols DEFINIDOS como `T`: `game::Opt()`, `game::BootLanguage()`,
  `game::HasLanguages()`, `game::LanguageAvailable(...)`, `game::HudShown()`.
- **Preservado:** diagnósticos da v4 (`movie: bind/guest upload/target upload`
  — o `target upload` não aparece neste APK porque `BindTargetTexture` nunca
  roda para a textura do filme, como o log provou), da v5 (`input: touch
  guest_port=`) e da v6 (flush da sessão via `setenv XBE_SESSION_LOG=1`).

## 7. Não feito / follow-ups

- Nenhum fix do vídeo — não há fix pequeno provado; a v7 é diagnóstica (§3).
- D-pad de gameplay (mode/health/weapon/map) vs preset Default — suspeito, não
  mexido; a tabela `kActions` teclado→pad carrega o mesmo deslocamento.
- "Preview unavailable" no CHOOSE CHARACTER, cheats do painel, persistência de
  opções, HD UI, GTAO, painel em inglês — fora de escopo, não tocados.
- Teste no S20+ (Mali) segue pendente, com os toggles
  `kDwDecodeDxtOnCpuAlways`/`kDwMaliForceRenderPasses` OFF primeiro.
