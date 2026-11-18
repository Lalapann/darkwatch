# Black-Android — HEAD diff vs estudo 09/11/2026 (base do Darkwatch-Android)

- Estudo-base: `~/workspace/xbox-ports-ref/black-android/BLACK-ANDROID-MALI-STUDY.md`
  (main @ `8e9c6fc`, "fix: GENERAL options crashed the app", 09/11/2026).
- Clone fresco: `~/workspace/darkwatch-android/host-ref/black-android`
  (o clone de referência `~/workspace/black-android-ref/` NÃO foi modificado).
- Data desta verificação: 15/11/2026.

## 1. HEAD atual — resultado principal: NADA MUDOU

| Item | Valor |
|---|---|
| HEAD (main) | `8e9c6fc7d570503ea68d039cff16c09339ee6d30` |
| Data do HEAD | 2026-11-01 13:10:40 +0800 |
| Mensagem | `fix: GENERAL options crashed the app` |
| Tag | `v1.8.1` aponta para o MESMO commit (`git rev-list -n1 v1.8.1` = `8e9c6fc…`) |
| Commits em `8e9c6fc..HEAD` | **0** |
| `git log --all --oneline` (topo) | `8e9c6fc fix: GENERAL options crashed the app` |

O `main` do Black-Android está parado desde 01/11/2026 — 14 dias sem nenhum
commit até 15/11. O diff pedido (`HEAD atual vs 8e9c6fc`) é **vazio por
definição**: o HEAD atual É o `8e9c6fc` do estudo.

Prova adicional: `diff -rq ~/workspace/black-android-ref
~/workspace/darkwatch-android/host-ref/black-android -x .git` → saída vazia,
exit 0. A árvore fresca é byte-idêntica ao clone de referência. Tamanhos
conferidos: `native/vulkan.cpp` 3417 linhas, `native/vk_shader.cpp` 185,
`native/main.cpp` 387, `native/dynamic_resolution.cpp` 110,
`src/d3d/d3d8.cpp` 1293, `src/d3d/render_thread.cpp` 527, `CMakeLists.txt` 113,
`README.md` 106 — todos idênticos aos do estudo.

### 1.1 Ramos paralelos (não fazem parte do main)

`git ls-remote --heads origin` lista 5 ramos `feat/*`, todos parados em
outubro e ATRÁS do main (já mergeados), exceto um commit solto:

| Ramo | À frente / atrás do main | Tip |
|---|---|---|
| `feat/cheats` | 0 / 56 | `df59d8f` 2026-10-18 |
| `feat/cheats-filters-touch` | 0 / 26 | `cb426aa` 2026-10-21 |
| `feat/happy-meitner-8nhbk2` | **1** / 30 | `efc7121` 2026-10-20 |
| `feat/indonesian-language` | 0 / 57 | `4051c37` 2026-10-18 |
| `feat/stick-deadzone-sensitivity` | **1** / 28 | `42d6a41` 2026-10-20 |

O único commit não-mergeado é o mesmo nas duas branches:
`efc7121 "feat: radial dead zone and sensitivity per controller stick"`
(6 arquivos, +68/−1: `native/input.cpp` +28, `src/common/menu.cpp` +23,
`src/common/game_info.cpp` +6, `src/common/options.h` +6,
`src/common/translations.cpp` +5, `README.md` +1). É **só input**
(deadzone/sensibilidade por stick), não toca em Vulkan, Mali, SDK ou build.
Não está no HEAD e não é pré-requisito; pode ser cherry-pickado depois, se o
Darkwatch quiser a feature — o `native/input.cpp` é host genérico.

Tags: `v1.5.0` `f3754d6` (2026-10-21), `v1.6.0` `a139789` (2026-10-23),
`v1.7.0` `c1b7fb0` (2026-10-24), `v1.8.0` `0a412ce` (2026-11-01),
`v1.8.1` `8e9c6fc` (2026-11-01). Nenhuma release nova desde o estudo.

### 1.2 Consequência para as perguntas 2 e 3 da tarefa

Não há nenhuma mudança relevante desde `8e9c6fc` para classificar: nenhum
arquivo em `native/vulkan.cpp`, `native/vk_shader.cpp`, `native/main.cpp`,
`native/dynamic_resolution.cpp`, `src/d3d/`, `CMakeLists.txt` ou `README.md`
mudou, e nenhum arquivo novo surgiu em `native/` ou `src/`. As seções 2 e 3
abaixo, portanto, registram o estado **confirmado no HEAD atual** (o que o
estudo dizia continua valendo, com as correções de linha da §4) e um único
alerta de integração que o estudo não cobria: o pin do SDK (§5).

## 2. Estado confirmado no HEAD (requisitos e dependências)

Tudo abaixo foi lido no clone fresco, não herdado do estudo:

- **Requisitos** (`README.md:85-96`, `CLAUDE.md`): Android 10+ (minSdk 29,
  `app/build.gradle:26`), arm64-v8a apenas (`app/build.gradle:32`), GPU com
  driver Vulkan 1.1 (Adreno 6xx+, Mali-G7x+, Xclipse), 4 GB RAM, 2 GB storage.
  Build roda no Windows: VS2022 C++ tools, Android SDK Platform 34,
  NDK `28.2.13676358`, CMake `3.31.6`, Java 17–21 (Gradle 8.7), Python só para
  extrair o `default.xbe` da ISO (`tools/xdvdfs.py`).
- **Dependências pinadas** (`CMakeLists.txt:79-82`): glslang `16.0.0`,
  tomlplusplus `v3.4.0`, imgui `v1.91.0`; SDL `release-3.4.16` via task
  `fetchSDL` do Gradle (shallow-clone para `third_party/SDL`).
- **SDK XboxXBERecomp** (`CMakeLists.txt:16-27`): ordem de busca `sdk/` no
  repo → `../XboxXBE-Recomp` ao lado → FetchContent pinado no commit
  `99078b119b5d5e0d1d6afb1390e29437c0c984c0` (o commit com que a v1.5.0 foi
  construída; o comentário no código diz que o `main` do SDK "moved to game
  code built into a DLL at first start (Windows), which this port's
  recompiler step and libmain.so do not take"). Ver §5 — o Darkwatch pina um
  commit DIFERENTE.
- **Filtro do runtime do SDK** (`CMakeLists.txt:87-90`): o `libmain.so` usa o
  runtime portátil do SDK MENOS `runtime/app/`, `core/input.cpp`,
  `gpu/d3d12.cpp`, `gpu/render_thread.cpp`, `audio/xaudio2.cpp`,
  `xdk/dsound.cpp` e `xdk/d3d8.cpp` — exatamente as partes que o host Android
  substitui (`src/sound/`, `src/d3d/`, `native/vulkan.cpp`). É esse filtro
  que faz o host ser reutilizável: o Darkwatch herda o mesmo corte.
- **Build**: primeira build compila o jogo inteiro para arm64 e leva 30–90
  min (`CLAUDE.md`); o Darkwatch tem 128 partições contra 64 do BLACK
  (`config/game.toml:9`: `partitions = 64`), então esperar o dobro de
  tempo/artefatos na primeira recompilação.

## 3. Mudanças relevantes desde 8e9c6fc

**Nenhuma.** Zero commits no `main`, zero arquivos novos, zero breaking
changes, zero mudança de requisito, pin ou API. O host que o estudo descreveu
é, byte a byte, o host que existe hoje.

## 4. Verificação M1–M12 no HEAD atual (arquivo:linha)

Todos os 12 mecanismos foram reconferidos no clone fresco. Onde a linha
divergiu do estudo, a correção está marcada com ⚠️ (desvios de 1–3 linhas,
provavelmente contagem do estudo, já que o arquivo tem o mesmo tamanho).

### M1. Timeline semaphores: nunca KHR em driver 1.1 — ✅ PRESENTE
- `native/vulkan.cpp:1352-1353` — comentário Mali-G76 + `timeline_ok_ = api >=
  VK_API_VERSION_1_2;` (exato como no estudo).
- `native/vulkan.cpp:1375-1378` — se `timeline_ok_` mas o feature bit não
  veio, volta para fences com log.
- ⚠️ `native/vulkan.cpp:1791` `Completed()`, `:1803` `PollFences()`,
  `:1815` `SubmitFence()`, `:1828` `WaitValue()`, `:1862` `Submit()` — o
  estudo citava 1792–1868 / 1863–1926 (desvio de 1 linha no início de cada
  função; o corpo é idêntico: `PollFences()` recicla fences para
  `spare_fences_`, `Submit()` sinaliza só o present semaphore + fence
  reciclado no modo fence, `WaitValue()` segura `fence_lock_` com
  `vkWaitForFences(..., UINT64_MAX)`).
- Sem checagem de vendor/GPU em seleção de device — continua
  capability-gated (API + extensão).

### M2. Dynamic rendering opcional, fallback a render pass — ✅ PRESENTE
- `native/vulkan.cpp:1303` `PickDevice()` (estudo: 1300–1360; início real
  1303), `:1347-1350` opt-in de `KHR_dynamic_rendering`,
  `KHR_depth_stencil_resolve`, `KHR_create_renderpass_2` só quando
  `api < 1.3`; `:1351` `dynamic_ = dynamic;`, `:1354` log "no dynamic
  rendering, using render passes".
- `native/vulkan.cpp:1364` `CreateDevice()` (estudo: 1365; desvio de 1),
  `:1405-1412` ponteiros core-vs-KHR (`vkCmdBeginRendering` vs `...KHR`,
  `vkWaitSemaphores` vs `...KHR`, `vkGetSemaphoreCounterValue` vs `...KHR`),
  `:1413` falha se `(dynamic_ && !begin/end)` ou `(timeline_ok_ &&
  !wait/counter)`.
- `native/vulkan.cpp:1927` `BeginRender()` (exato), `:1943-1951` caminho
  render pass (`bi.renderPass = Pass(cf, df)` → `vkCmdBeginRenderPass`), `:1981`
  caminho dinâmico.
- ⚠️ `native/vulkan.cpp:1991` `Pass()` (estudo: 1994–2023; início real 1991,
  cache por `(color, depth, clear)`, fim ~2025) e `:2027` `Framebuffer()`
  (cache por formatos + w/h). Conteúdo idêntico ao descrito.

### M3. Feature set mínimo (3 features) — ✅ PRESENTE
- `native/vulkan.cpp:1364` `CreateDevice()`, `:1384-1387`:
  `feats_.samplerAnisotropy`, `feats_.fillModeNonSolid`,
  `feats_.textureCompressionBC` (`bc_ = ...`); comentário `:1368` "the chain
  holds only what is used: a 1.1 driver may not know the rest".
- Depth D24S8 preferido / D32S8 fallback com check `usable()` — presente
  logo abaixo (`:1416+`, `depth_linear_`/`r32f_linear_`).

### M4. DXT decodificado na CPU sem BC (BC1/2/3) — ✅ PRESENTE
- `native/vulkan.cpp:316` `Rgb565`, `:323` `ColourBlock`, `:344`
  `DecodeDxt` (BC1/BC2/BC3 → BGRA, sem BC4/5/6/7).
- `native/vulkan.cpp:2648` `tx.decode = bc && !bc_;`, `:2659-2663` dimensões
  arredondadas para múltiplo de 4 e `levels = 1` quando BC; `:2687`
  `DecodeDxt(...)` no upload, staging buffer com alinhamento 16, linhas de
  bloco para DXT vs linhas de texel.

### M5. Swapchain: nunca recriar em SUBOPTIMAL — ✅ PRESENTE
- `native/vulkan.cpp:1435` `CreateSwapchain()`, `:1479-1480` `minImageCount =
  max(caps.minImageCount, 3)` clampado a `maxImageCount`.
- ⚠️ `native/vulkan.cpp:3122` `AcquireImage()` (estudo: 3120–3160),
  `:3142-3144` comentário Mali + `if (r == VK_SUCCESS || r ==
  VK_SUBOPTIMAL_KHR) return true;` — o estudo citava a linha 3143, mas 3143
  é a 2ª linha do comentário; o `if` é a **3144**. Só
  `VK_ERROR_OUT_OF_DATE_KHR` (`:3150`) recria a chain. Timeout de acquire
  500 ms, 2 tentativas (`:3140-3141`).
- Pipeline cache em disco: `shadercache/pipelines.bin` (`:1568` leitura,
  `:3344` escrita via tmp+rename); shader cache em
  `shadercache/` (`native/vulkan.cpp:1247`).

### M6. Workaround SPIR-V Mali (params opacos) — ✅ PRESENTE
- `native/vk_shader.cpp:22` `kCacheVersion = 2`, `:49-52` comentário Mali
  (VUID 06924, "Mali's [samples garbage]"), `:53` `Specialize()` (cópia por
  call-site para helpers com params Texture/Sampler), `:95-98` `Adapt()`
  (`1.#INF` → `asfloat(0x7F800000u)`, `ATTRn` → `[[vk::location(n)]]`),
  `:106` arquivos `<hash>_<version>.spv`. glslang HLSL, Vulkan 1.1,
  SPIR-V 1.3, `disableOptimizer = true`, `validate = false` — inalterado.

### M7. Dynamic resolution — ✅ PRESENTE
- `native/dynamic_resolution.cpp` (110 linhas, issue #66), `main.cpp:152`
  `kFirstRunRenderPercent = 67`, `:155` `fps_cap = 0`, `:164` primeiro boot
  67%, `:244` `RenderScale()`, `src/common/options.h:27-29`
  `dynamic_resolution = false` por padrão. Janela de 1 s, queda por
  `sqrt(fps/target)`, subida de 5%, teto de 30 s, hitches >250 ms ignorados —
  todo o comportamento descrito no estudo está no arquivo (sem diff).

### M8. Frame pacing por CPU — ✅ PRESENTE
- `native/main.cpp:39` `g_surface_epoch`, `:72` `SetForeground()`,
  `:279` `Pace()` (`sleep(1ms)` + `yield` spin até o próximo boundary),
  `:316-321` `SDL_EVENT_LOW_MEMORY` só loga.

### M9. Sub-alocador — ✅ PRESENTE
- `native/vulkan.cpp:378` "device memory: 64 MB blocks per memory type,
  first fit inside them; big allocations get their own", `:400` allocs
  `> kBlock/4` (16 MB) ganham memória dedicada, `:456` `kBlock = 64ull <<
  20`.

### M10. Render thread (record/replay) — ✅ PRESENTE
- `src/d3d/render_thread.cpp:1-2` (comentário do desenho), `:248`
  `FencePending(fence) = fence > done_`, `:249` `WaitFence`,
  `:407-445` `done_`/`done_cv_` (wait/notify). 527 linhas, idêntico.

### M11. Texturas swizzled — ✅ PRESENTE
- `src/d3d/d3d8.cpp:788-790` `D3DDevice_SwitchTexture` (comentário "a
  swizzled texture of the bound one's shape replaces it… bound through a
  header…"), 1293 linhas, idêntico.

### M12. Build 16 KB pages / C++20 / arm64 — ✅ PRESENTE
- `CMakeLists.txt:101` `-fno-strict-aliasing -fsigned-char`, `:105` mesmo
  para o código gerado, `:113` `-Wl,-z,max-page-size=16384`;
  `app/build.gradle:26` minSdk 29, `:32` `abiFilters "arm64-v8a"`;
  `native/compat/crt.h` force-incluído (`CMakeLists.txt:103-104`,
  `-include` em todos os host sources).

### Correções ao estudo (só numeração de linha)
| Mecanismo | Estudo dizia | HEAD real |
|---|---|---|
| M1 `Completed()` | 1792 | **1791** |
| M1 `Submit()` | 1863–1926 | **1862**–~1925 |
| M2 `PickDevice()` | 1300–1360 | **1303**–~1361 |
| M2 `CreateDevice()` | 1365–1420 | **1364**–~1419 |
| M2 `Pass()` | 1994–2023 | **1991**–~2025 |
| M5 `SUBOPTIMAL` | 3143 | **3144** (3142–3143 = comentário) |
| M5 `AcquireImage()` | 3120–3160 | **3122**–~3156 |

Nenhuma correção de conteúdo: todos os mecanismos existem com o mesmo
comportamento. As 3 menções a Mali no código continuam as mesmas
(`vk_shader.cpp:49`, `vulkan.cpp:1352`, `vulkan.cpp:3142-3143`) e continua
não havendo nenhum branch por vendor/GPU.

## 5. ⚠️ Único alerta novo: pin do SDK diverge do Darkwatch

O estudo não comparava os pins. Comparando agora:

| Projeto | Pin XboxXBE-Recomp | Onde |
|---|---|---|
| Black-Android (host) | `99078b119b5d5e0d1d6afb1390e29437c0c984c0` | `CMakeLists.txt:24-26` |
| Darkwatch: Darker Edition | `40e9c35451305f09ca9d86f677e4b9c2c37ff26b` | `config/xbexbe-toolchain.json`, `dependencies.lock.json` |

O Black pina o commit da v1.5.0 **de propósito**: o `main` do SDK mudou para
"game code built into a DLL at first start", que o fluxo do Black
(recompilar no PC → `libmain.so`) não aceita. O Darkwatch pina `40e9c35`,
que é posterior — e o próprio Darkwatch aplica `patches/xbexbe.patch`
(10.213 linhas) sobre ele.

**Implicação para o Darkwatch-Android:** o host Black e o jogo Darkwatch
foram escritos contra DOIS commits diferentes do SDK. Antes de fundir, é
preciso verificar se a API do runtime que o host usa
(`runtime/{app,core,kernel,xdk,gpu,audio}`, headers `app/app.h`,
`kernel/kernel.h`, `xdk/hle.h`, `core/input.h` — citados em `CLAUDE.md`)
é compatível entre `99078b1` e `40e9c35`, ou escolher UM pin para o port
e revalidar o lado que mudar de pin. Opções, em ordem de risco crescente:
(a) manter o pin do Black (`99078b1`) e testar se o `game.toml`/hooks do
Darkwatch recompilam e rodam sobre ele — o Darkwatch pode precisar adaptar
o `xbexbe.patch` (que foi feito sobre `40e9c35`); (b) subir o host para
`40e9c35` e revalidar os M1–M12 (o backend Vulkan é do host, não do SDK,
mas o `gpu/` do SDK e o `render_thread` do host conversam por API interna);
(c) manter cada lado no seu pin — inviável, é um único `libmain.so`.
Isto é trabalho de integração, não um impeditivo: o grosso do host (Vulkan,
SDL3, render thread) não depende de detalhes do pin.

Segundo alerta menor, já conhecido do estudo: o Darkwatch usa filmes
(`Movies1-4.pck`, Bink com símbolos `= 0` no `game.toml`) e áudio
CRI/`sound_pool` — o `src/sound/` do Black reimplementa DirectSound de forma
genérica, mas a parte CRI é hook do próprio Darkwatch (`xbexbe/src/common/`)
e terá de ser portada junto com os hooks, não vem de graça com o host.

## 6. Host reutilizável vs específico do BLACK

### 6.1 COPIAR como base (host genérico — 100% reaproveitável)

| Arquivo/pasta | Papel |
|---|---|
| `native/vulkan.cpp` (3417 l.) | Backend Vulkan 1.1+ com M1–M5, M9 |
| `native/vk_shader.cpp` + `native/vk_shader.h` | glslang HLSL→SPIR-V com M6 |
| `native/main.cpp` | Loop SDL, lifecycle, `Pace()` (M8), `RenderScale()` (M7) |
| `native/dynamic_resolution.cpp` | M7 |
| `native/audio.cpp` | Áudio via SDL3 (saída do `src/sound/`) |
| `native/input.cpp` | Controles SDL (o commit de deadzone `efc7121` pode ser cherry-pickado depois) |
| `native/touch.cpp` | Touch controls + editor de layout + teclado/mouse |
| `native/gyro.cpp` | Giroscópio |
| `native/ui.cpp` | UI ImGui |
| `native/game_host.cpp`, `native/host.h` | Interfaces compartilhadas do host |
| `native/game_files.cpp` | Localização dos arquivos/ISO + check SHA1 do XBE (trocar o SHA esperado — ver §6.3) |
| `native/update.cpp` | Update check (trocar endpoint — ver §6.3) |
| `native/compat/crt.h`, `native/compat/x86intrin.h` | Compat bionic/x86 (memfd_create p/ API < 30) |
| `src/d3d/d3d8.cpp`, `src/d3d/render_thread.cpp`, `src/d3d/gpu_frame.h` | D3D8 XDK 5849 + M10/M11 — **genérico para qualquer jogo XDK 5849, e o Darkwatch é XDK 5849** |
| `src/sound/` (`buffers.cpp`, `device.cpp`, `mixer.cpp`, `streams.cpp`, `sound.h`, `reverb.h`) | DirectSound reimplementado — genérico |
| `src/audio/output.h` | Interface de saída de áudio — genérica |
| `src/common/aspect.h`, `src/common/keys.h`, `src/common/mouse_keyboard.h` | Utilitários genéricos |
| `CMakeLists.txt` (raiz) | Build do `libmain.so`, filtro do SDK, pins de deps — **adaptar nomes/paths (§6.3), manter a estrutura** |
| `tools/CMakeLists.txt`, `tools/xdvdfs.py` | Build do recompiler + extração de XBE da ISO — genérico |
| `tools/make_skin.py` | Skin dos botões touch — genérico |
| `build.bat`, `build.gradle`, `settings.gradle`, `gradle/` | Pipeline de build (adaptar nomes) |
| `app/build.gradle`, `app/src/main/AndroidManifest.xml` | Módulo Gradle — **trocar pacote/nome (§6.3)** |
| `README.md`, `CLAUDE.md` | Documentação do host — reescrever para Darkwatch |
| `LICENSE` | MIT do projeto host |

### 6.2 SUBSTITUIR (específico do BLACK — vem do Darkwatch)

| Arquivo/pasta | Por quê é do BLACK | Substituto Darkwatch |
|---|---|---|
| `config/game.toml` | Title, entry, `partitions = 64`, `[symbols]`, `[[hook]]` do BLACK | `xbexbe/config/game.toml` do Darkwatch (`partitions = 128`, title `0x43430016`, entry `0x159E95`, XDK 5849) |
| `src/game/` (tudo: `hooks.cpp`, `weapons.cpp`, `cheats.cpp`, `esp.cpp`, `hud.cpp`, `difficulty.cpp`, `exit_menu.cpp`, `fps_counter.cpp`, `language.cpp`, `mouse.cpp`, `name_entry.cpp`, `options_menu.cpp`, `profile_messages.cpp`, `prompts.cpp`, `save_name.cpp`, `sound_clock.cpp`, `strings_ind.inc`) | Hooks/patches do jogo BLACK | Hooks do Darkwatch em `xbexbe/src/common/` (câmera, mira, reload, coop, personagens, áudio, etc.) — portar os portáveis, descartar os Win32 (`desktop_quit.cpp`, partes de `graphics.cpp`) |
| `src/common/game_info.cpp` | `app::kGame`: title "Black", `settings = "black.toml"` (`:82-87`) | `game_info` do Darkwatch (title/settings/saves próprios) |
| `src/common/options.h` | `game::Options` do BLACK (inclui `dynamic_resolution`, FOV, etc.) | Opções do Darkwatch (manter o campo `dynamic_resolution` — é o M7) |
| `src/common/menu.cpp`, `menu.h` | Menu de opções in-game do BLACK | Menu do Darkwatch (estrutura reaproveitável, bindings novos) |
| `src/common/translations.cpp/.h` | Strings do BLACK | Strings do Darkwatch (+ PT-BR só-texto, que já existe no repo Darkwatch) |
| `src/common/europe.patch` | Converte XBE europeu do BLACK para o americano | Descartar (o Darkwatch só aceita a revisão pinada `72fc8033…`; não há patch equivalente) |
| `src/common/language.cpp` | Seleção de idioma do BLACK | Adaptar (o Darkwatch já tem PT-BR/ES/FR/DE/IT via PS2) |
| `app/src/main/java/com/racas/black/` (`BlackActivity.java`, `GameImporter.java`, `UpdateChecker.java`) | Pacote `com.racas.black`, paths `/storage/emulated/0/Black`, update via GitHub releases do Black | Novo pacote + launcher personalizado Darkwatch (regra geral do usuário); `GameImporter` é reaproveitável como lógica |
| `app/src/main/res/` (ícones, strings) | Arte/marca BLACK | Arte oficial do Darkwatch |
| `ci/` (`default.xbe.enc`, `release-notes.md`) | XBE do BLACK criptografado + release do BLACK | Recriar para o Darkwatch (ou não usar CI com XBE) |
| `config/` restante | Config do BLACK | Config do Darkwatch |
| `generated/game/`, `assets/`, `iso/` | Gerados / do usuário (gitignored) | Gerados a partir da ISO do usuário |

### 6.3 Ajustes cirúrgicos em arquivos "genéricos"

- `CMakeLists.txt`: `project(black_android…)` → darkwatch; `BLACK_COMMIT`
  (`build_info.h`) → nome do jogo; `EUROPE_PATCH` (`game_files.cpp`, via
  `CMakeLists.txt`) → remover; `GAME_PARTITIONS` passa a ler 128 do
  `game.toml` do Darkwatch (o loop `foreach(i RANGE ${last})` já é genérico).
- `native/game_files.cpp:19,325-327`: `kImageSha1` é gerado pelo CMake a
  partir de `assets/default.xbe` — passa a ser o SHA1 do XBE do Darkwatch
  automaticamente; só conferir que o check não rejeita a revisão certa.
- `app/`: pacote, `versionName`/`versionCode`, `UpdateChecker` (endpoint
  GitHub do Black → remover ou apontar para o repo do Darkwatch).
- `native/main.cpp:152,164`: `kFirstRunRenderPercent = 67` — manter como
  ponto de partida; o S23 (Adreno 740, Vulkan 1.3) vai usar timeline +
  dynamic rendering, o S20+ (Mali-G77, Vulkan 1.1.213) vai cair nos
  fallbacks M1/M2/M4/M5 — exatamente o comportamento que o estudo já validou
  como correto para Mali.

## 7. Veredito

**Sim — o host Black-Android continua sendo a base certa para o
Darkwatch-Android.** O HEAD não se moveu desde o estudo (zero commits no
main desde 01/11/2026; `v1.8.1` = `8e9c6fc`), todos os mecanismos M1–M12
estão presentes e byte-idênticos, os requisitos (minSdk 29, arm64, Vulkan
1.1, NDK 28.2.13676358) não mudaram, e não há breaking change. O suporte a
Mali é capability-gated (nunca por nome de GPU), o que é exatamente o que o
Darkwatch precisa para rodar no S20+ (Mali-G77) e no S23 (Adreno 740) com o
mesmo binário. O único trabalho de integração novo é o pin divergente do SDK
(§5) e a portagem dos hooks do Darkwatch (§6.2) — nenhum dos dois invalida a
base.

## 8. Fontes

- Clone fresco: `~/workspace/darkwatch-android/host-ref/black-android`
  (HEAD `8e9c6fc7d570503ea68d039cff16c09339ee6d30`).
- Estudo-base: `~/workspace/xbox-ports-ref/black-android/BLACK-ANDROID-MALI-STUDY.md`.
- Repo Darkwatch (para o §5/§6.2): `~/workspace/darkwatch-android`
  (`config/xbexbe-toolchain.json`, `xbexbe/config/game.toml`,
  `launcher/supported-disc.json`).
