# Darkwatch-Android — port dos hooks (hooks-port)

Data: 15/11/2026. Engenheiro de portagem de hooks. Usuário: CowKillers.
Origem: `xbexbe/src/common/` (78 `.cpp`) + patch `patches/xbexbe.patch`.
Destino: `android/src/game/` + `android/src/common/`; fixes §3.2 em `android/src/d3d/`, `android/src/sound/`, `android/native/input.cpp`.

**Status: port completo, sem build.** Nenhum APK foi construído (proibido pela tarefa); a verificação é por
grep + revisão, não por compilação. O agente de build valida depois.

## 1. Os 70 hooks (a) — copiados como estão

77 `.cpp` → `android/src/game/`; `game_info.cpp` → `android/src/common/` (única colisão com o host Black;
o do Darkwatch vence). Total: **78 arquivos (70 (a) + 8 (b))**.

- Todos os `.h`/`.inc` de `xbexbe/src/common/` foram copiados (88 arquivos em `src/common/`, incluindo os 6 do
  Black: `aspect.h`, `keys.h`, `menu.h`, `mouse_keyboard.h`, `options.h`, `translations.h`; sem colisão de headers).
- Placeholder `android/src/game/darkwatch_hooks.cpp` **apagado**.
- NÃO copiados: `windows.manifest`, `game.rc.in`, `src/tools/prepare_hd_ui.cpp`.
- `.inc` do launcher: `starter_grip.cpp`/`third_person_weapon.cpp` incluíam
  `"../../../launcher/body_weapon_grips.inc"` / `"body_reload_parts.inc"` — os arquivos NÃO estão em
  `xbexbe/launcher/` (não existe); estão em `~/workspace/darkwatch-android/launcher/`. Copiados para
  `android/src/common/` e os includes trocados para `"common/body_weapon_grips.inc"` /
  `"common/body_reload_parts.inc"`.

## 2. Os 8 arquivos (b) — portados

| Arquivo | Portado | O que mudou |
|---|---|---|
| `shader_preparation.cpp` | sim | `Digest()` → `darkwatch::Sha256Hex` portável (único, sem BCrypt em nenhuma plataforma); `StampPath()` com ramo `#ifdef _WIN32` (prefixo `\\?\`) e ramo POSIX narrow; `WriteStamp()` com ambos os ramos (POSIX: `open` O_EXCL + write loop + `fsync` + `close` + `rename` + fsync do diretório, mesmo padrão de `save_storage.cpp`, sufixo com `getpid()` + `steady_clock`); mensagem `"The Windows shader compiler could not be identified."` → `"The shader compiler could not be identified."`; includes POSIX `<cerrno>`, `<chrono>`, `<fcntl.h>`, `<unistd.h>` sob `#else`; `bcrypt.h` removido (sem uso). |
| `character_content.cpp` | sim | `OpenCharacterArchive()` com ambos os ramos; tipo `ArchiveHandle` (`HANDLE` no Win32, `int` fd no POSIX, `kInvalidArchive` = `INVALID_HANDLE_VALUE`/`-1`); ramo POSIX usa `open` + `fstat` (confere `pin.size`) + `darkwatch::Sha256` incremental em chunks de 64 KB + checagem de byte extra; `CharacterArchiveSet` com `std::array<ArchiveHandle,3>` + `CloseArchive`; `bcrypt.h` removido; paths `D:\*.pck` são do guest Xbox (resolvidos por `kernel::ResolvePath`) — não mexidos. |
| `graphics.cpp` | sim | `#include <windows.h>` → `#include "common/keys.h"`; bloco de enumeração de modos (l.1195–1201: `MONITORINFOEXW`, `GetMonitorInfoW`, `DEVMODEW`, `EnumDisplaySettingsW`) guardado com `#ifdef _WIN32`; no Android `g_modes` só com `app::Desktop()` + sort/unique existentes; `(void)window;` no ramo `#else`. |
| `hd_ui.cpp` | sim | `Open()` com ambos os ramos (Win32 `CreateFileW`/`CreateFileMappingW`/`MapViewOfFile`; POSIX `open` + `fstat` + `mmap(PROT_READ, MAP_PRIVATE)`); membros `HANDLE file_, mapping_` → `int file_ = -1` no ramo `#else`; destrutor com `munmap`/`close` no ramo POSIX; includes POSIX sob `#else`. |
| `controls.cpp` | sim | Sem `windows.h`; inclui `<SDL3/SDL.h>` + `"common/darkwatch_sdl_keys.h"` + `"common/keys.h"`; `ControlsMessage` virou shim que retorna `false` (sem message pump no Android) + `ControlsSdlEvent(const SDL_Event&)` real (KEYDOWN com `repeat` consumido, botões do mouse, wheel, `SDL_EVENT_WINDOW_FOCUS_LOST` cancela captura; Escape cancela, Back/Delete limpa, 0/F1/F3/LWIN/RWIN reservado); `ControlsKeyName` com tabela estática de nomes VK + fallback `snprintf("Key %u")` (sem `MapVirtualKeyW`/`GetKeyNameTextW`); `ControlsDefaults` mantém `VK_ESCAPE`/`VK_RETURN`/`'B'`. `ControlsSdlEvent` declarado em `src/common/controls.h` com forward `union SDL_Event;`. |
| `fatal_assert.cpp` | sim | `ReadProcessMemory(GetCurrentProcess(),...)` → `std::memcpy(out, base + address, size)` com o mesmo check (`address && address + size <= 1<<32`); `SIZE_T` → `size_t`; `windows.h` removido. |
| `desktop_quit.cpp` | sim | `PostMessageW(WM_CLOSE)` → `SDL_PushEvent` de `SDL_EVENT_QUIT` (`main.cpp:310` trata com `logx::Flush()` + `kernel::Shutdown(0)`); inclui `<SDL3/SDL.h>`. |
| `character_voice_diagnostic.cpp` | sim | `_wfopen(path.c_str(), L"ab")` → `std::fopen(path.string().c_str(), "ab")`; diagnóstico só ativo com env `DARKWATCH_CHARACTER_VOICE_TRACE` — inerte no Android por padrão. |

Decisão que sustenta o port: o espaço de keycodes é o VK do Windows, não `SDL_Keycode`
(`android/src/common/keys.h`: "numbered as Windows numbers its keys so the settings files keep their meaning;
native/touch.cpp turns SDL's scancodes into these"). `touch.cpp:265` `VkOf(SDL_Scancode)` mapeia scancode→VK.
Portanto os bindings VK dos hooks são compatíveis com o host — basta trocar `#include <windows.h>` por
`#include "common/keys.h"`.

## 3. Infraestrutura compartilhada

- **`android/src/common/darkwatch_sha256.h`** (novo): `darkwatch::Sha256Hex` (FIPS 180-4, one-shot) + classe
  streaming `Sha256` (`Update`/`Finish` por blocos de 64 bytes, para `character_content.cpp` hashear `.pck` de GBs
  sem carregar tudo em memória). Motivo: o NDK não tem headers OpenSSL/BoringSSL; o `crypto` do SDK
  (`sdk/runtime/kernel/crypto.h`) é só SHA-1 + HMAC/RC4. Teste one-shot: 8/8 vetores batem com `sha256sum`
  (vazio `e3b0c442…`, `abc` `ba7816bf…`, string NIST 56 bytes `248d6a61…`, 1.000.000×`a` `cdc76e5c…`, 55/56/64/65×`a`).
  Teste streaming: 11/11 tamanhos (0, 1, 55, 56, 63, 64, 65, 127, 128, 1000, 100000 bytes, chunks de 1/7/63/64/100)
  batem com o one-shot.
- **`android/src/common/darkwatch_sdl_keys.h`** (novo): `darkwatch::SdlScancodeToVk(SDL_Scancode)` +
  `SdlMouseButtonToVk(uint8_t)`, inline, espelhando `native/touch.cpp` `VkOf`/`VkOfButton` (evita duplicar a tabela
  em `controls.cpp` e em `native/input.cpp`).
- **`android/src/common/keys.h`**: adicionados `VK_LWIN=0x5B`, `VK_RWIN=0x5C`, `VK_NUMLOCK=0x90`,
  `VK_OEM_102=0xE2` (usados pelos hooks, faltavam na tabela do Black).
- **`android/CMakeLists.txt`**: adicionado `${GAME}/common` ao `target_include_directories` (hooks incluem headers
  irmãos nus: `"controls.h"`, `"desktop_quit.h"` etc.); replicado o bloco `SHADER_PREPARATION_INPUTS` +
  `file(GENERATE... shader_preparation_build.h)` de `xbexbe/CMakeLists.txt:142`, com caminhos adaptados
  (`${GAME}/game/...`, `${REPO}/config/game.toml`, `${SDK}/runtime/gpu/...` — incluindo `d3d12.cpp`/`gtao.cpp`,
  excluídos do build mas parte do fingerprint, pois mudam o HLSL gerado); `${CMAKE_CURRENT_BINARY_DIR}` já estava
  nos includes; `set_source_files_properties` com `DARKWATCH_PRIVATE_CLIPS` para `${GAME}/game/ragdolls.cpp` e
  `${GAME}/game/third_person_locomotion.cpp` (como em `xbexbe/CMakeLists.txt:94-96`). O glob
  `file(GLOB GAME_HOST_SOURCES CONFIGURE_DEPENDS ${GAME}/*/*.cpp)` já cobre os hooks copiados — nenhuma lista
  manual necessária. Conferido: 89 `.cpp` sob `android/src/*/` entram no glob, incluindo os 3 novos
  (`darkwatch_app_settings.cpp`, `darkwatch_gpu_shaders.cpp`, `darkwatch_audio_output.cpp`); `native/input.cpp`
  entra via `ANDROID_SOURCES` como antes.
- **`android/src/common/options.h`**: campos §3.2 adicionados a `game::Options`: `uint32_t aspect_ratio = 0`
  (app::AspectRatio: 0 Auto, 1 16:9, 2 4:3, 3 21:9, 4 32:9, 5 16:10) e `uint32_t brightness_percent = 100` (50–150).
  Nota: os hooks leem `app::Get().aspect_ratio`/`brightness_percent` (o `app::Settings` do SDK já os tem,
  `sdk/runtime/app/app.h:18-30`); os campos em `game::Options` são a camada do jogo, espelhando-os.

## 4. Colas (pré-requisito de link dos hooks — não estavam na lista literal da tarefa)

- **`android/src/common/darkwatch_app_settings.cpp` + `.h`** (novos): `app::Snapshot()`/`Normalize()`/`Apply()`/
  `RenderAspect()`/`RenderSize()`/`InvalidateOutput()`/`PreparingShaders()`/`FinishPreparation()`/`SetMenuPointer()`,
  que `native/main.cpp` não define (só `Get()`/`Load()`/`Save()`/`LogSettings()`/`LogSystem()`/`ApplyDisplay()`/
  `Desktop()`/`Output()`/`Widescreen()`/`RenderScale()`/`ExeDir()`). Portado de `settings.cpp` do SDK patchado:
  `Normalize` (clamps: `aspect_ratio` <6, `brightness_percent` 50–150, `render_percent` 25–200, `msaa_samples` ∈
  {1,2,4}, etc.), `Snapshot()` = `Get()`, `Apply` = `Get() = Normalize(...)` (sem mutex — o host também não tem),
  `RenderAspect`/`RenderSize` (aspect-fit + render percent, com `OutputOf`/`AspectOf`), `InvalidateOutput()` no-op
  (o `Desktop()` do host lê `ScreenMode()` ao vivo, sem cache), `PreparingShaders()` = flag atômica file-static
  `g_preparing` (default false), `FinishPreparation(code)` = `logx::Flush()` + `std::exit(code)` (`[[noreturn]]`,
  como o SDK), `SetMenuPointer(bool)` = `input::SetMenuMode(enabled)`. Header declara
  `darkwatch::SetPreparingShaders(bool)` para o agente de integração ligar a run isolada de preparação de shaders.
  NÃO redefinidos (já existem em `main.cpp`): `Widescreen()`, `RenderScale()`, `Output()`, `Save()`, `Load()`,
  `Get()`, `Desktop()`, `ApplyDisplay()`, `LogSettings()`, `ExeDir()`.
- **`android/src/game/darkwatch_gpu_shaders.cpp`** (novo): `ShaderCompilerCacheIdentity`/`ShaderCacheContains`/
  `PrepareShaderCache`/`BackendShaderSources`/`PrepareVertexShaderCache`/`MsaaSamples` (declaradas em
  `sdk/runtime/gpu/backend.h:14-20,71`, definidas só em `sdk/runtime/gpu/d3d12.cpp`, excluído do build), sobre
  `vkshader::Compile` (`native/vk_shader.h`). Chave = SHA-256 hex (64 chars, mesmo formato do Windows) de
  `(source + '\0' + entry + '\0' + profile + '\0' + compiler identity)`; os primeiros 16 hex digits são o uint64 da
  cache do vkshader. Identidade do compilador = `Sha256Hex("vkshader glslang-16.0.0 cache-v2")` (glslang pinado
  16.0.0 no CMakeLists; trocar a tag se o pin ou a versão da cache mudar — invalida todas as chaves). Cache em disco
  = mesmo diretório do renderer (`ExeDir()/shadercache`, arquivos `%016llx_2.spv`); `kVkShaderCacheVersion = 2` deve
  acompanhar o `kCacheVersion` privado de `native/vk_shader.cpp`. `PrepareShaderCache` chama `vkshader::Init`
  preguiçosamente (via `std::once_flag`) porque a preparação roda sem renderer (o `Init` do renderer é em
  `native/vulkan.cpp:1264`). `BackendShaderSources()` devolve as 15 fontes: `kBlitHlsl`/`kDepthHlsl`/`kDepthMsHlsl`
  **copiados verbatim de `sdk/runtime/gpu/d3d12.cpp`** (verificado byte-idêntico por script; o renderer tem cópias
  próprias em `native/vulkan.cpp` que divergiram levemente — ex. sem campos blur no blit — e estas cópias só
  alimentam o stamp, nunca o renderer), `PointHlsl()` via `gpu/shaders.h`, + 7 `Gtao::ShaderSources()`.
  `gs_5_0` (PointHlsl): sem estágio de geometria no backend Vulkan (o renderer desenha pontos sem geometry shader
  — `native/vulkan.cpp` `kPointsSalt`); o job é satisfeito com um arquivo marcador `<hash>_2.gs` (nunca carregado
  como SPIR-V), para o stamp ficar completo e o `WarmStamp()` poder passar. `cs_5_0` retorna false (sem compute).
  `PrepareVertexShaderCache` com as mesmas validações do Windows (programa vazio, tamanho % 4, > 136*4).
  `MsaaSamples()` = `app::Snapshot().msaa_samples` com clamp {1,2,4} (usado só em `graphics.cpp:1652`).
- **`android/src/sound/darkwatch_audio_output.cpp`** (novo): as 8 funções de modo de saída, portadas verbatim de
  `sdk/runtime/xdk/dsound.cpp:35-53`: `SetSoundOutput`/`GetSoundOutput`/`ActiveSoundOutput` (7.1→5.1 abaixo de 8
  canais, estéreo abaixo de 6)/`SetSurroundEnabled`/`SurroundEnabled`/`SurroundAvailable`/`OutputChannels`/
  `SetOutputChannels` (aceita 6/8, senão 2). Átomos `g_sound_output` (default Stereo) e `g_output_channels`
  (default 2). `SampleCounter()` e `TraceVoice()` NÃO estão aqui: ficam no port do mixer (`src/sound/mixer.cpp`),
  onde `Render` conta os frames processados e `Voice` carrega o estado de trace.

## 5. §3.2 — fixes de comportamento

### 5.1 `render_thread.cpp` → `android/src/d3d/render_thread.cpp` — portado

- `Op` ganha `AmbientOcclusion` após `Clear`; último range de `StateRanges()` vira
  `{At(s, &s.material), At(s, &s.draw_capture) - At(s, &s.material)}` (`State::draw_capture` já existe em
  `sdk/runtime/gpu/state.h:196-204`).
- `Draw()` com `CaptureVertices()` no ramo `#else` de `XBE_RELEASE` + `SendState(s, &capture)`; `Clear`/`Copy`/
  `Present`/`ReadBack`/`Wait` com gating `diag::Perf()` (`auto t = diag::Perf()? Clock::now(): Clock::time_point{}`);
  método `AmbientOcclusion(s, projection)` + `case Op::AmbientOcclusion` no `Execute` (chama
  `inner_->AmbientOcclusion`, default no-op em `backend.h`); `SendState(s, capture=nullptr)` com
  `Delta(&sent_.draw_capture,...)` sob `#ifndef XBE_RELEASE`; `CaptureVertices()` (limites 512 draws / 1 MiB por
  frame, 4 KiB por stream; usa `mem::VirtualFromPhysical`, `kernel::R32`, `kernel::HostPtr`, `mem::IsCommitted`,
  `CaptureVertexHash` de `backend.h:84`, `diag::CaptureEnabled()`); reset de `capture_draws_`/`capture_bytes_` em
  `Present()`; membros adicionados.
- Adaptado ao host: o host usa `SendRange` (não o loop inline do SDK) em `SendState`; `Same`/`SamePiece` NEON do
  Black mantidos.
- Símbolos verificados antes: `diag::Perf()`/`CaptureEnabled()` em `sdk/runtime/core/diag.h` (versões com env vars
  ativas quando `XBE_RELEASE` não é definido — nunca é no Android — inertes sem as env vars);
  `mem::kPage`/`IsCommitted`/`VirtualFromPhysical`, `kernel::R32`/`HostPtr` existem.
- **Gap registrado:** o backend Vulkan (`native/vulkan.cpp`, fora do escopo) NÃO sobrescreve `AmbientOcclusion` —
  o default no-op aplica e o GTAO nunca roda no Android até o renderer ganhar um override.

### 5.2 `d3d8.cpp` → `android/src/d3d/d3d8.cpp` — portado (21 passos, todos com assert)

- Adicionados blocos `#ifndef SYM_D3DDevice_GetVertexShaderFunction`/`LoadVertexShaderProgram` (o host não tinha
  nenhum dos dois); `GetVertexShaderFunction` adicionado verbatim do SDK (o host não o tinha; o patch não muda o
  corpo dele — só o cita no cabeçalho do hunk).
- Estado `VertexProgramState` (136 slots) + `g_vertex_program` + `g_constant_load`; forward decl
  `LoadVertexConstants`.
- `UpdateViewportConstants()` reescrita com multisample (`sample_scale_x/y`, `reserved_viewport_constants`, offset
  -0.5, `XDK_CDevice_Flags` bit 0x8000, mirror do viewport em `XDK_CDevice_Viewport`), **mantendo o `g_view_scale`
  do Black**; `g_own_constants` adicionado (o host não o tinha; `SetShaderConstantMode` era stub `return 0` — agora
  implementado como no SDK + `Walk`).
- `SetComplex()` com `Walk` + `UpdateViewportConstants` quando sampling; `ApplyAmbientOcclusion()` (após
  `ViewScale`, dentro de `namespace d3d`).
- `CreateDevice`: log com `multisample %X` (`R32(pp + 0x10)`) + reset do programa de vértices
  (`g_vertex_program = {}`, `g_constant_load = 0`, `SetDev` de `XDK_CDevice_VertexShaderHandle`/
  `VertexProgramStart`).
- Novo `D3D_BlockOnNonSurfaceResource` (após `BlockUntilNotBusy`); `BlockUntilVerticalBlank` por boundary de
  16,666667 ms (em vez de sleep fixo de 16 ms).
- `Walk` em `SetRenderTarget`/`SetViewport`/`SetScreenSpaceOffset` (este último também ganhou o lock que não
  tinha). `SetGammaRamp`/`CopyRects`/`SetScissors` NÃO mudam (só contexto no patch).
- Maquinaria de vertex program: `VertexProgramError`, `ReadVertexProgram`, `PublishVertexProgram`,
  `WriteVertexProgram`, `CommitVertexUpload`, `LoadVertexProgramHandle`, `SetVertexSelectionState`,
  `LoadVertexConstants`, `ApplyVertexConstantMethod` (métodos 0x1EA4 e 0xB80–0xC00), `LoadVertexShader`/
  `SelectVertexShader`/`SetVertexShader`/`SetVertexShaderConstant*` reescritos, `LoadVertexShaderProgram` sob
  `#if HAS_D3DDevice_LoadVertexShaderProgram` (HAS=0 por default → compilado fora), `TraceVertexProgram`/
  `TraceVertexSelection` sob `diag::Perf()`, `ShaderTraceSpan`.
- `CreatePixelShader`/`DeletePixelShader`/`SetPixelShader` com `XDK_PixelShader_Definition` e refcount (alocação
  `definition + sizeof(def)`, `W32(rec,1)`/`W32(rec+4,1)`).
- `DrawSource(api, caller)` (`g_state.draw_api`/`draw_caller`, só com `diag::CaptureEnabled()`), guarda
  `g_vertex_program.error` em `DrawVertices`/`DrawIndexedVertices`/`DrawUp`; `DrawUp` com params `api`/`caller`;
  `DrawVerticesUP` e `EndPush` (`DrawPushedPrimitive` com api/caller) passam `SYM(...)` + caller.
- `Walk` reescrito: validação de header (`head & 0xA0030003` → `g_walk = end`, return), payload incompleto → retry
  (`break`), `ApplyVertexConstantMethod` antes de `ApplyImmediateMethod`, `g_walk = p` (não `end`).
- Includes `<array>` e `<mutex>` adicionados explicitamente ao host.
- Verificação pós-port: diff host vs SDK patchado — nenhum símbolo Darkwatch (`g_vertex_program`,
  `LoadVertexConstants`, `ApplyVertexConstantMethod`, `DrawSource`, `AmbientOcclusion`, `BlockOnNonSurface`,
  `GetVertexShaderFunction`, `LoadVertexShaderProgram`, `sample_scale`, `reserved_viewport`, `g_constant_load`,
  `g_own_constants`) resta só do lado do SDK; `g_own_constants` confirmado no host (linha 234). O diff restante
  (767 linhas) são divergências preexistentes do Black (constantes nomeadas `kResCommon` etc., `ViewScale`,
  `gpu_frame.h`, `PersistDisplay`, formatação).
- **Divergências do host deixadas como estão (não são deltas do patch):** `DrawVertices`/`DrawIndexedVertices` do
  host NÃO chamam `Walk(Dev(kDevPush))` (o SDK base tem; o Black removeu); `EndPush` do host não chama
  `ApplyVisibilityMethod` (escreve simple state direto); `ApplyImmediateMethod` é função separada no host
  (refatoração Black).
- **Adendo desta sessão — `AdvanceFrame` no Swap:** `D3DDevice_Swap` ganhou, logo após `app::PaceFrame()`, a
  chamada `input::AdvanceFrame(steady_clock µs)` + `#include "core/input.h"`. É o Swap boundary do modelo de
  input: sem ele, `g_frame_keys` nunca é publicado e o teclado/mouse do jogo não funciona. Referência: o host
  Windows do SDK publica o frame em `app::Pace()` (`sdk/runtime/app/main.cpp:395`), e no Android o pacer é o
  `app::PaceFrame()` chamado no Swap.

### 5.3 `dsound.cpp` → `android/src/sound/` — portado (atenuação de vozes + `FlushEx`/streams)

Fonte: `sdk/runtime/xdk/dsound.cpp` (1725 linhas, já patchado). O host é o mixer estéreo do Black
(`mixer.cpp` 516 linhas com modelo próprio 3D/HRTF `Locate`/`BinScale`; `buffers.cpp` 196; `streams.cpp` 171;
`device.cpp` 235; `sound.h` com `Voice` próprio). O patch é quase uma reescrita; o port é cirúrgico: o modelo de
voz do Darkwatch entra, o mixer estéreo/HRTF do Black fica.

#### `sound.h` — `Voice` migrado para o modelo do patch

- `float volume/headroom` → `int32_t volume_mb/headroom_mb` (o XDK guarda milibels; `Db()` e `kCaps3d` removidos,
  sem mais nenhum uso).
- Novos campos (verbatim do SDK): `creation_flags`, `voice_data` (`std::optional<std::array<uint32_t,14>>`),
  `use_voice_data`, `voice_data_volume_set`, `applied_voice_data`, `applied_attenuation[32]`,
  `applied_gain[32]` (init 1.0f), `base_pitch`, `applied_pitch`, `applied_step` (init 1.0), `output`,
  `output_gain`, `default_bins`, `noactivate`, `voice_allocated`, `direction_balance{1,1}`, `rear_spread{1,0}`,
  `hrtf_data`, `filter_data`, `unsupported_voice_data`, `requested_lfo`, `envelope`, estado de amplitude
  (`amplitude_phase/frame/count/level`), `trace` (`std::optional<Trace>` com os contadores do SDK).
  Mantidos do host: `Gains gain/has_gain`, `itd`/`ear`, cache ADPCM de dois slots, `freq`, `curve`, etc.
- `Deactivate()` virou a do SDK (`v.sync = false;` + limpa `noactivate` junto com `active/paused/ending`).
- `DefaultHeadroom()` virou `int32_t` (mB: `flags & 0x382010 ? 0 : 600`).
- Declaradas 26 funções novas (atenuação, pitch, LFO/envelope, voice-data, `InitVoice`, `ReleaseBuffer`,
  `SetOutputBuffer`, `TraceState`, `FinishTrace`). Includes novos: `<array>`, `<bit>`, `<optional>`.

#### `mixer.cpp` — modelo de voz + alimentação do mixer do Black

- `namespace audio` no topo: `g_processed_frames` (estático) + `SampleCounter()` (definição única no build; a
  cola `darkwatch_audio_output.cpp` deliberadamente não o define; `xaudio2.cpp`/`dsound.cpp` do SDK estão fora do
  build). Includes novos: `"audio/audio.h"`, `"cpu/x86_ops.h"` (para `x87_to_i32`), `<cstdio>` (para
  `std::snprintf` do trace).
- Bloco Darkwatch portado **verbatim** do patch (após `Complete()`): `VoiceDataAttenuation` (clamp com wrapping
  32-bit, bins 2/6/7/8/9/10), `MillibelAttenuation` (`(0-total)<<6/100`, max 4095), `VoiceAttenuation`,
  `AttenuationGain` (`10^(-att/1280)`, 4095→0), `ApplyVoiceGains`, `ApplyVoicePitch`, `SetVoicePitch`, `SoundSpan`,
  `SetLfo`, `SetEnvelope`, `StartAmplitude`, `Amplitude`, `GetVoiceProperties`, `SetVoiceFrequency` (usa
  `x87_to_i32(ctx, 4096.0 * log2(ratio))` com constante `0x37AEC33E`, `base_pitch = 0` se rate == 48000),
  `WarnVoiceProcessing`, `RearSpread`, `SetVoiceData`, `UseVoiceData`, `SetVoiceFilter`, `ActivateVoice`,
  `SpeakerGain`. (`StereoFold` do SDK NÃO foi portado: o `Levels()` do host usa `PlaceBin`, não o fold estéreo.)
- `Levels()`: `float x = Db(v.bin_mb[b]) * v.volume * v.headroom * BinScale(at, b)` →
  `float x = SpeakerGain(v, b) * BinScale(at, b)` — o ganho aplicado já dobra volume do bin, volume da voz,
  headroom e atenuação 3D pré-computada num só número.
- `MixVoice()`: `Place at = v.applied_voice_data ? Place{} : Locate(v)` (dado pré-computado substitui a
  aproximação por coordenadas); `step` multiplicado por `v.applied_step`; `Amplitude(v)` uma vez por frame
  aplicado a `s[0]/s[1]` antes do `MixFrame` (e antes do `PushEar`, para a linha de atraso guardar a amostra com
  envelope); no `break` por voz parada, o envelope avança pelos frames restantes (o clock de 48 kHz continua no
  silêncio, como no SDK); contabilidade de trace por frame (`sampled`, `source_peak` pré-envelope,
  `amplitude_*`, `nonfinite`, `empty`/`inactive` no `break`).
- `Render()`: contabilidade de trace por voz (first-render, `paused`/`sync`/`inactive`, `FinishTrace` na janela de
  2 s) + `audio::g_processed_frames.fetch_add(frames)`; condição de skip virou a do patch
  `(v.stream ? !v.active : !v.playing)` — é isso que faz o `Pause(3)` (`noactivate`) ficar mudo até o `Pause(0)`.
- `SetBins()`/`SetBinVolumes()`: versão do SDK (`default_bins = !mixbins && !v.output` + `ApplyVoiceGains(v)` no
  fim); `DefaultHeadroom()` em mB; novos `InitVoice()` (3D flag, headroom, `voice_data` se `flags & 0x00400010`,
  `ApplyVoiceGains`, `SetVoiceFrequency(v, 0, ctx)`), `ReleaseBuffer()` (refs, `FinishTrace`, `owned`, libera o
  `output` pai), `SetOutputBuffer()` (regras de grafo do patch: só o mix-in mono de um estágio; `0x80004001` fora
  dele), `TraceState()` (matriz adaptada: o host loga o par frontal da linha dry + as linhas dos ouvidos, pois a
  matriz do host é 3×6 e não 2×2) e `FinishTrace()`.
- `audio::TraceVoice()` definido no fim do arquivo (no máximo 2 watches por processo, como no SDK; chamado pelos
  hooks `horse_diagnostic.cpp:276` e `horse_voice_diagnostic.cpp:184`).
- Verificado: as 26 funções declaradas em `sound.h` estão definidas exatamente 1 vez em `mixer.cpp`; zero
  referências restantes a `v.volume`/`v.headroom` float, `Db(` ou `kCaps3d` em `android/src/` + `android/native/`.

#### `buffers.cpp` — HLEs de buffer

- `NewBuffer(desc, out, X86Context& ctx)` + `InitVoice(v, flags, ctx)` (antes: `is3d`/`headroom` manuais);
  `DirectSoundCreateBuffer`/`IDirectSound_CreateSoundBuffer` passam `ctx`.
- `Release` → `ReleaseBuffer(v)` (refs, trace, `owned`, pai). `Play`: `ActivateVoice(v)` + `StartAmplitude(v)` se
  não estava tocando. `SetVolume`/`SetHeadroom` em mB + `ApplyVoiceGains`. `SetFrequency` →
  `SetVoiceFrequency(v, a[1], a.ctx)`. Novos: `SetPitch`, `GetVoiceProperties`, `SetEG`, `Set3DVoiceData`,
  `Use3DVoiceData`. `SetFilter` → `SetVoiceFilter` (real; antes era stub `return 0`). `SetOutputBuffer` →
  `SetOutputBuffer(v, a[1])` compartilhado (antes era stub). `SetFormat`: `FinishTrace(v, "format")` +
  `SetVoiceFrequency(v, 0, a.ctx)` + `ApplyVoiceGains(v)`. Handler `IDirectSoundBuffer_SetLFO` sob
  `#if HAS_IDirectSoundBuffer_SetLFO` (1 no `image_symbols.h` gerado).
- O macro `BUFFER` já retornava `kErrorFail` (0x80004005), igual ao SDK.

#### `streams.cpp` — streams + `FlushEx`

- `NewStream(desc, out, ctx)` extraído como helper (antes o corpo estava duplicado no HLE) + `InitVoice`;
  **novo** `HLE_STDCALL(IDirectSound_CreateSoundStream, 4)` — o host não tinha (só `DirectSoundCreateStream`).
- `FlushStream(v, trace_reason="flush")` com `FinishTrace` no topo; `SetFormat` usa `FlushStream(v, "format")` +
  `SetVoiceFrequency(0)` + `ApplyVoiceGains`; `Release` usa `FlushStream(v, "release")` + libera o `output` pai.
- `GetStatus` com bits de starvation (`0x10000` playing / `0x20000` paused-or-starved / `0x40000` starved).
- `Process`: `ActivateVoice(v)` + `if (!v.noactivate) { if (!v.active) StartAmplitude(v); v.active = true; }`.
- `Pause` com switch de 4 vias (0 resume incl. `noactivate`, 1 paused, 2 sync, 3 `noactivate` se inativo,
  default `0x80004005`).
- `SetVolume`/`SetFrequency`/`SetHeadroom` em mB; `SetFilter` real.
- Novos wrappers HLE públicos: `IDirectSoundStream_Set3DVoiceData`/`Use3DVoiceData`/`SetOutputBuffer`/`SetPitch`/
  `GetVoiceProperties`/`SetEG`; handler `IDirectSoundStream_SetLFO` sob `#if HAS_IDirectSoundStream_SetLFO`.
- `FlushEx` em si **não mudou** no patch (`if (a[3] && !v.active) return 0; FlushStream(v);` — igual ao host).

#### `device.cpp` — `AuditExports`

14 símbolos novos no `handled[]`: `Set3DVoiceData`/`Use3DVoiceData`/`SetPitch`/`GetVoiceProperties`/`SetEG`/`SetLFO`
(buffer e stream), `SetOutputBuffer` (stream), `IDirectSound_CreateSoundStream`. Todos os 14 `SYM_*`
existem em `android/generated/game/image_symbols.h` (conferido um a um).

#### dsound — o que NÃO foi portado (e por quê)

- `SurroundLevels`/`OutputLevels` 8×8 completos: o host mantém o caminho 5.1 `PlaceBin` do Black; o render do host
  é fixo em `kOuts=6` com send de reverb, não o `output_channels` 2/6/8 do SDK.
- O `Levels()` 2×2 e o `Render()` multicanal do SDK: o host mantém seu `Levels()` HRTF e seu `Render()`; só o ganho
  aplicado, o pitch e o envelope do patch alimentam os dois.
- `contribution_peak` do trace fica 0: o host dobra a voz no mix dentro de `MixFrame`, então a contribuição por voz
  não é recuperável sem mudar o `MixFrame`; o resto do trace (`sampled`, `source_peak`, `amplitude_*`,
  `nonfinite`, `empty`/`inactive`, janelas) está portado.

### 5.4 `input.cpp` → `android/native/input.cpp` — portado (modelo do SDK + adaptações Android)

Fonte: `sdk/runtime/core/input.cpp` (717 linhas, já patchado) — que o `CMakeLists.txt:121` exclui do build
(`/core/input\.cpp$`), então `native/input.cpp` tem que prover **todas** as definições de `core/input.h`.
Verificado por script: nenhuma função declarada em `core/input.h` ficou sem definição no novo `native/input.cpp`
(920 linhas). O diff contra o SDK é só o conjunto abaixo; o resto do modelo é verbatim.

**Portado verbatim do SDK:** estado global (`g_pc_bindings` com os defaults VK `0x26/0x28/0x25/0x27` setas,
`0x0D` Enter, `0x09` Tab, `'C'`, `'F'`, `0x20/'E'`, `0x1B` Esc, `'R'`, `'Q'`, `'G'`, `0x10` Shift, `0x02`/`0x01`
mouse, `'W'/'S'/'A'/'D'`, `0xDD/0xDB` colchetes, `0x14` Caps, `'V'`, `'T'`; `g_pad_bindings`, `g_pad_blocked`,
`g_pad_revision`, captura de pad, `g_wheel_*`/`g_directional_*`, `g_mouse_*`, `g_pointer`, `g_menu_key_held`,
`g_device`/`g_device_port`, `g_coop_keyboard`, `g_single_player_controller`, `g_selection_baseline`);
`PhysicalPort`, `Device`, `Family`, `ResetPointer`, `EnablePointer`, `PhysicalActivity`, `ButtonMask`,
`ReadPhysical`, `SelectSinglePlayerController`, `FinishPadCapture`, `CapturePad`, `FilterPad`, `ResetWheel`,
`ResetMouse`, `KeyDown`, `MergePc`; todas as públicas (`DefaultPcBindings`, `Get/SetPcBindings` — rejeita `0x70`
(F1), `0x72` (F3), `0x5B`, `0x5C` — `Get/SetPadBindings`, `Begin/CancelPadCapture`, `PadCapturing`,
`TakePadCapture`, `GetLastDevice`, `GetControllerPromptSnapshot` (×2), `GetControllerFamily`, `NotePcActivity`,
`GetPointerSnapshot`, `SetMenuMode`, `SetTitleScreen`, `PointerPosition`, `PointerButton`, `PointerWheel`,
`BindingKeysOverlap`, `PcActionDown`, `PcKeyDown`, `SetCoopKeyboard`, `SetSinglePlayerController`, `SetActive`,
`SetForeground`, `GetMouseSnapshot`, `SetMouseToStick`, `Key` (faixa `0x60–0x87` exceto F1/F3 e `0xBA–0xC0`,
`0xDB–0xDF`, `0xE2`), `Mouse`, `Wheel`, `SetWheelPulseDuration`, `AdvanceFrame` — com `g_wheel_duration` default
1 frame; `ControlsApply` seta 150000 µs).

**Adaptações Android (o que difere do SDK):**

- `UpdatePads()` virou no-op que retorna `true`: **nunca** `SDL_PumpEvents`/`SDL_PeepEvents` na thread do jogo —
  a main thread é dona do loop SDL (`main.cpp` Dispatch) e plug/unplug chegam via `OnPadEvent`. O estado do pad é
  lido ao vivo do SDL a cada `Poll`, então do ponto de vista do modelo o estado está sempre fresco
  (`SelectSinglePlayerController(true)` a cada `Poll`).
- `Init()`: sem `SDL_Init` (o `main.cpp` já iniciou o SDL com vídeo/eventos/gamepad/áudio/sensor), sem hints
  (nada de `WGI`/`XINPUT`/`DIRECTINPUT`/`RAWINPUT`, e sem a joystick thread — os eventos de plug têm que continuar
  chegando na main thread). `g_pc_connected = false` (um celular pode não ter teclado/mouse; o SDK põe `true`
  porque um PC sempre tem teclado). `g_pc_active = true` e `g_foreground = true` no boot (a activity abre em
  primeiro plano; os eventos de foco mantêm depois).
- `Key()`/`Mouse()`/`Wheel()` setam `g_pc_connected = true` no primeiro evento real (teclado/mouse físico
  presente). Nenhum hook chama essas três diretamente — só a intake SDL — então o flag é prova de hardware.
- `Poll(int port, bool notify_title)`: corpo do SDK + rabo do host (loose controller no port 0, `ShapeSticks`,
  detecção de uso → `touch::PadUsed()`, `touch::Apply(port, p)`, `app::kGame.pad` só se `notify_title`).
  **O rabo do host é pulado enquanto uma captura de pad é dona do poll** (`captured`): a captura lê só o pad
  físico; o overlay de touch/loose não pode vazar botão no relatório capturado.
- `Rumble()`: `app::kGame.rumble` primeiro, depois a versão do SDK (`PhysicalPort` + `SDL_GamepadConnected`,
  com o bound `port < 4` que o SDK não tinha).
- **Mantido do host:** loose controller completo (struct `Loose`, `LooseKey`, `MergeLoose`, `Axis`/`Trigger`, os
  3 JNI `Java_com_cowkillers_darkwatch_DarkwatchActivity_nativeLoose*`), `Shape`/`ShapeSticks` (deadzone radial
  com `game::Opt()`), `OnPadEvent` (declarado em `native/host.h:35`).
- **Novo — `input::OnSdlEvent(const SDL_Event&)`**, declarado em `android/src/common/darkwatch_host_input.h`
  (novo; não em `core/input.h`, que é do SDK, nem em `native/host.h`, fora do escopo): intake SDL para o
  `Dispatch` do `main.cpp`, espelhando o `WndProc`/`SyncInput` do host Windows (`sdk/runtime/app/main.cpp`):
  KEY_DOWN/UP → `Key(VkOf(scancode), down, repeat, modified)` (`modified` = Ctrl/Alt/GUI do `e.key.mod`;
  Escape também vai para `PointerButton`); MOUSE_MOTION → `Mouse(xrel, yrel)` + `PointerPosition(x, y, w, h)`
  (tamanho via `SDL_GetWindowFromID`) + `NotePcActivity(true)`; botão do mouse → `Key(vk, down)` +
  `PointerButton(vk, down)`; wheel → `Wheel(y*120)` + `PointerWheel`; GAMEPAD_ADDED/REMOVED → `OnPadEvent`
  (idempotente); FOCUS_GAINED/DID_ENTER_FOREGROUND → `SetForeground(true)` + `SetActive(true)`; FOCUS_LOST/
  WILL_ENTER_BACKGROUND → `SetActive(false)` + `SetForeground(false)`.
- **Re-assert `SyncInput` dentro do `OnSdlEvent`:** a cada evento de tecla/mouse/wheel, se em primeiro plano,
  `SetActive(true)` antes de alimentar o evento. Sem isso o teclado morre após o primeiro menu: os hooks chamam
  `input::SetActive(false)` a cada `Poll` enquanto um menu é dono do pad (`graphics.cpp:1328/1335/1357`,
  `versus_menu.cpp:251`) e **nada** nos hooks chama `SetActive(true)` — no Windows o host re-afirma a cada
  mensagem (`SyncInput`, `sdk/runtime/app/main.cpp:44-64`); no Android o `OnSdlEvent` faz esse papel. Gap
  documentado: sem o gate `ImGui::WantCaptureKeyboard` do Windows — se um painel ImGui precisar de teclado
  exclusivo (entrada de texto), as teclas também chegam ao jogo; o gate, se preciso, vai no `Dispatch`, não aqui.
- **Não portado:** o toggle F1 (`g_pc_enabled`, debug do host Windows — sem equivalente no Android).
- **A camada `input::` do `touch.cpp` NÃO foi tocada e NÃO colide:** `touch.cpp` define seu próprio `input::`
  (`g_dx`/`g_dy`, `g_down`, `Keyboard(Pad&)`, `TakeMouse`, `Down`, `VkOf`, `OnChar`, `Active()`, `Play()`,
  `TouchActive()`…) — nenhum desses nomes existe no modelo do SDK nem no novo `input.cpp`. E essa camada está
  **desconectada**: nada na árvore chama `input::Keyboard(pad)` nem `TakeMouse` — o caminho vivo de teclado é o
  `MergePc` do modelo portado. O `Poll` NÃO chama `input::Keyboard()` (duplicaria o WASD do `MergePc`).
  Consequência: o mouse-look tem um só caminho vivo — `Mouse()` → mouse-to-stick via `MergePc` — e não há dupla
  aplicação com o `AddLook`/`TakeMouse` do touch (sem chamadores).

### 5.5 Integração que falta (agente de build — `main.cpp` fora do escopo desta subtarefa)

1. **`input::OnSdlEvent(e)` no `Dispatch`:** chamar uma vez por evento, depois do `switch` existente e antes de
   `touch::OnEvent(e)` (a intake antes da UI, como o `WndProc` do Windows). A dupla entrega de gamepad
   (`switch` → `OnPadEvent` + `OnSdlEvent` → `OnPadEvent`) é inofensiva (`AddPad`/`RemovePad` são idempotentes).
   Header: `#include "common/darkwatch_host_input.h"`.
2. **`AdvanceFrame` JÁ ligado:** `D3DDevice_Swap` (`android/src/d3d/d3d8.cpp`) chama
   `input::AdvanceFrame(steady_clock µs)` logo após `app::PaceFrame()` — nenhuma ação pendente aqui.
3. **`ControlsSdlEvent`:** a ligação `Dispatch` → `ControlsSdlEvent` (captura de teclas dos menus, `controls.cpp`)
   é um passo separado, com o mesmo ponto de chamada do item 1 — o agente de integração decide a ordem entre os
   dois intakes (sugestão: `OnSdlEvent` primeiro, `ControlsSdlEvent` depois, pois a captura de menu consome a
   tecla; ver `src/common/controls.h`).
4. **`main.cpp` `Load()`/`Table()`** não leem/escrevem `aspect_ratio`, `msaa_samples`, `ambient_occlusion`,
   `brightness` no toml — as edições do menu de gráficos dos hooks para esses campos se perdem no restart até o
   agente de integração adicionar as chaves em `main.cpp` (fora do escopo).
5. **`native/audio.cpp` `StartOutput`** deveria chamar `audio::SetOutputChannels` com os canais reais do
   dispositivo (2 no telefone); até lá o output ativo é estéreo, igual ao fold 5.1→estéreo atual do host
   (`native/audio.cpp` fora do escopo).

## 6. Verificação (tarefa 4) — grep em `android/src/game/` + `android/src/common/`

Script Python que rastreia a pilha `#if` por arquivo. Tokens: `windows.h`, `BCrypt`, `CreateFileW`, `XAudio2`,
`D3D12`, `ImGui_ImplWin32`, `socket`, `getaddrinfo`, `connect(`, `send(`, `recv(`, `WSA`, `AF_INET`,
`SOCK_STREAM`.

- **Fora de `#ifdef _WIN32`: 12 hits, todos falsos positivos — zero referência real:**
  - `darkwatch_sha256.h:2,57` e `shader_preparation.cpp:84` — a palavra `BCrypt` em comentário ("used BCrypt on
    Windows", "the callers' old BCrypt").
  - `graphics.cpp:1` — `windows.h` em comentário ("not windows.h").
  - `hd_ui_filter.h:14` — `D3D12` em comentário (limite de textura 2D).
  - `third_person_body.h:7`, `starter_grip.cpp:179,180,189,192,195,196` — `socket` como soquete/junta de modelo 3D
    (`DarkwatchRifleReloadSocket`, "reload gun socket"), não socket de rede.
- **Dentro de `#ifdef _WIN32`: 9 hits, todos guardados (ramos Win32 mantidos de propósito):**
  - `game_info.cpp:69`, `character_content.cpp:10`, `hd_ui.cpp:12`, `save_storage.cpp:13`,
    `shader_preparation.cpp:21` — `#include <windows.h>`.
  - `character_content.cpp:207`, `hd_ui.cpp:67`, `save_storage.cpp:114`, `shader_preparation.cpp:154` —
    `CreateFileW`.
- **Arquivos tocados fora de `src/game/` + `src/common/`:** zero hits de `windows.h`/`BCrypt` em
  `android/src/sound/*.cpp`, `android/native/input.cpp` (e `d3d8.cpp`/`render_thread.cpp` não usam nenhum dos
  tokens fora de comentário).
- **Balanço de chaves/parênteses/colchetes:** 0 em todos os 8 arquivos tocados (`sound.h`, `mixer.cpp`,
  `buffers.cpp`, `streams.cpp`, `device.cpp`, `input.cpp`, `d3d8.cpp`, `darkwatch_host_input.h`).
- **`XBE_RELEASE` nunca é definido no build Android** (só na build Windows com `DARKWATCH_RELEASE`) — os ramos
  `#else` (diagnóstico/captura) ficam ativos; `diag::CaptureEnabled()`/`Perf()` vêm do `diag.h` patchado do SDK
  (env vars, inertes sem elas).
- **`XDK_*` macros** default `0xFFFFFFFFu` (`xdk::kUnknown`) em `sdk/runtime/xdk/layout.h` salvo override do layout
  gerado; todos os usos no port são guardados por `!= xdk::kUnknown` ou `XDK_REQUIRE`, como no SDK.

## 7. O que NÃO foi portado e por quê

- **`SurroundLevels`/`OutputLevels` 8×8** (dsound): o host mantém o caminho 5.1 `PlaceBin` do Black; o render é
  fixo em 6 canais com send de reverb. Ver §5.3.
- **`Levels()` 2×2 e `Render()` multicanal do SDK** (dsound): o host mantém seu `Levels()` HRTF e seu `Render()`.
- **`contribution_peak` do trace** (dsound): fica 0 — o `MixFrame` do host dobra a voz dentro do mix. Ver §5.3.
- **`AmbientOcclusion` no backend Vulkan** (render_thread): default no-op até o renderer ganhar um override em
  `native/vulkan.cpp` (fora do escopo). Ver §5.1.
- **Toggle F1 / gate `WantCaptureKeyboard`** (input): ver §5.4.
- **Camada `input::` do `touch.cpp`** (`Keyboard`/`TakeMouse`): deixada desconectada como estava; o caminho vivo é
  o `MergePc`. Ver §5.4.
- **Ligação do `Dispatch`** (`OnSdlEvent`, `ControlsSdlEvent`), **chaves do toml** (`aspect_ratio` etc.) e
  **`SetOutputChannels` no `StartOutput`**: passos de integração, fora do escopo desta subtarefa. Ver §5.5.
- **Nenhum build foi feito** (proibido pela tarefa); a verificação é por grep + revisão. O agente de build valida
  a compilação depois (falta ainda `generated/game/` + ISO no workspace — na verdade `generated/game/` JÁ existe
  no workspace e os 14 `SYM_*` novos foram conferidos nele).

## 8. Arquivos tocados nesta subtarefa

| Arquivo | Ação |
|---|---|
| `android/src/game/` (77 `.cpp`) + `android/src/common/game_info.cpp` | cópia dos 78 hooks (70 (a) + 8 (b)) |
| `android/src/common/` (88 `.h`/`.inc`, incl. `body_weapon_grips.inc`, `body_reload_parts.inc`) | cópia dos headers |
| `android/src/game/darkwatch_hooks.cpp` | apagado (placeholder) |
| `android/src/common/darkwatch_sha256.h` | novo (SHA-256 portável) |
| `android/src/common/darkwatch_sdl_keys.h` | novo (scancode/botão SDL → VK) |
| `android/src/common/darkwatch_host_input.h` | novo (declara `input::OnSdlEvent`) |
| `android/src/common/darkwatch_app_settings.cpp` + `.h` | novo (cola `app::`) |
| `android/src/common/keys.h` | +4 VKs (`VK_LWIN/RWIN/NUMLOCK/OEM_102`) |
| `android/src/common/options.h` | +`aspect_ratio`, `brightness_percent` |
| `android/src/game/darkwatch_gpu_shaders.cpp` | novo (cola `gpu::` shader-cache) |
| `android/src/sound/darkwatch_audio_output.cpp` | novo (cola `audio::` modo de saída) |
| `android/src/sound/sound.h` | `Voice` migrado p/ o modelo do patch + 26 declarações |
| `android/src/sound/mixer.cpp` | modelo de voz + `SampleCounter`/`TraceVoice` + alimentação do mixer |
| `android/src/sound/buffers.cpp` | HLEs de buffer do patch |
| `android/src/sound/streams.cpp` | streams/`FlushEx` + `IDirectSound_CreateSoundStream` (novo) |
| `android/src/sound/device.cpp` | +14 símbolos no `AuditExports` |
| `android/src/d3d/render_thread.cpp` | deltas §3.2 (`AmbientOcclusion`, captura) |
| `android/src/d3d/d3d8.cpp` | deltas §3.2 (vertex program etc.) + `AdvanceFrame` no Swap |
| `android/native/input.cpp` | reescrito: modelo do SDK + adaptações Android + `OnSdlEvent` |
| `android/CMakeLists.txt` | include `${GAME}/common` + bloco `SHADER_PREPARATION_INPUTS` + `DARKWATCH_PRIVATE_CLIPS` |
