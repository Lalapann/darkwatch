# Darkwatch-Android — mapeamento do host (hooks + patch + pin + esqueleto)

- **Data:** 2026-11-15
- **Base:** Darkwatch: Darker Edition 0.8.0 (`~/workspace/darkwatch-android`, commit do repo
  linkssy2/DarkwatchDarkerEdition) + host Black-Android HEAD `8e9c6fc` (v1.8.1).
- **Referências:** `analysis/black-head-diff.md` (host Black, §6) e
  `analysis/xbox-ports-survey.md` (demais ports, top 3 reaproveitáveis).
- **Método:** hooks lidos arquivo a arquivo (ver §1); patch classificado por hunk
  (ver §3); pin comparado por diff dos dois checkouts do SDK (ver §2).

## Resumo executivo

| Item | Resultado |
|---|---|
| Hooks (a) portáveis como estão | **70 / 78** |
| Hooks (b) precisam adaptar | **8 / 78** |
| Hooks (c) descartar | **0 / 78** |
| Patch `xbexbe.patch` (10.213 linhas, 47 arquivos) | Maioria portável como comportamento; D3D12/XAudio2/Win32 descartam-se com o host Windows (ver §3) |
| Pin do SDK recomendado | **`99078b1` (o do Black)** — ver §2 |
| Esqueleto `android/` | Pronto, NÃO buildável (falta ISO + recompile + hooks portados) — ver §4 |
| Arquivos do jogo / ISO / XBE neste projeto | **Nenhum** — nada baixado, nada incluído |

## 1. Mapeamento dos hooks (`xbexbe/src/common/`)

- **Escopo corrigido:** a tarefa falava em 86 arquivos; o número real é **78 `.cpp`**
  em `src/common/` (78 no disco = 78 únicos no CMakeLists — as contagens maiores
  vinham de 5 menções duplicadas no CMakeLists: `character_content.cpp`,
  `shader_preparation.cpp`, `render_shaders.cpp`, `third_person_locomotion.cpp`,
  `ragdolls.cpp`). Os `.cpp` restantes do CMakeLists são do SDK
  (`runtime/gpu/d3d12.cpp`, `gtao.cpp`, `shaders.cpp`) ou ferramenta de PC
  (`src/tools/prepare_hd_ui.cpp`, usa `windowscodecs`/`ole32`), não hooks do jogo.
- **Método:** leitura dos arquivos + grep de triagem (`windows.h`, `Win32`, `HWND`,
  `XAudio2`, `D3D12`, `ImGui_ImplWin32`, `CreateFile`, `BCrypt`, `_wfopen`, `socket`,
  `curl`, `MessageBox`, `GetModuleFileName`). Arquivos com hit lidos nos trechos
  relevantes; sem hit, amostrados e verificados por includes/símbolos.
- **Resultado surpreendente (bom): zero XAudio2, zero D3D12, zero `ImGui_ImplWin32`,
  zero rede em todo `src/common/`.** O áudio passa pela abstração `audio::` do SDK
  e os 8 `online_*.cpp` são emulação local via memória do guest (`std::chrono`) —
  sem socket/HTTP. Nenhum arquivo é (c): `desktop_quit.cpp` ("Quit to Desktop")
  vira "Sair do jogo" no Android.
- **Limite:** `xbexbe/third_party/` (submódulo XboxXBERecomp) não existe neste
  workspace — os headers do SDK não puderam ser lidos. A classificação assume que
  o host Black fornece as mesmas APIs do SDK que o build Windows usa. Confirmar na
  integração: `app::Window()`, `app::Desktop()`, `app::ExeDir()`,
  `diag::CaptureDir()`, `audio::SetSoundOutput` e um caminho de saída
  (`SDL_EVENT_QUIT` ou equivalente).

### 1.1 (b) PRECISA ADAPTAR — 8 arquivos

**Tabela (b) — detalhe por arquivo:**

| Arquivo | Classe | Motivo exato (linhas/símbolos) | O que fazer no Android |
|---|---|---|---|
| `shader_preparation.cpp` (385 linhas) | (b) | `#include <windows.h>` (l.18) e `#include <bcrypt.h>` (l.19), sem `#ifdef _WIN32`; SHA-256 via BCrypt em `Digest()` (l.75–83: `BCryptOpenAlgorithmProvider`, `BCryptCreateHash`, `BCryptHashData`, `BCryptFinishHash`, `BCRYPT_SHA256_ALGORITHM`); `StampPath()` (l.~130–136) monta caminho wide com prefixo `\\?\` (`L"\\\\?\\"`, `L"\\\\?\\UNC\\"`) e `std::filesystem::path::native()` wide; `WriteStamp()` (l.150–158): `GetCurrentProcessId()`, `GetTickCount64()`, `CreateFileW`, `WriteFile`, `FlushFileBuffers`, `CloseHandle`, `MoveFileExW(MOVEFILE_REPLACE_EXISTING \| MOVEFILE_WRITE_THROUGH)`, `DeleteFileW`. | Trocar o hash por SHA-256 portável (OpenSSL/BoringSSL do NDK, ou implementação própria pequena — o mesmo `Digest()` pode ser reescrito sem BCrypt); reescrever `WriteStamp()` no padrão POSIX já existente em `save_storage.cpp` (ramo `#else`: `open(O_WRONLY\|O_CREAT\|O_EXCL)`, `fsync`, `rename`); `StampPath()` sem prefixo `\\?\` (usar `std::filesystem::path` narrow); sufixo temporário com `getpid()` + `steady_clock` em vez de `GetCurrentProcessId()`/`GetTickCount64()`. Atenção: `darkwatch::PrepareShaders()` (l.361) é o gate dos 4.514 shaders (`kTotal`, l.36–38) — sem ele não há cache de shaders. |
| `character_content.cpp` (291 linhas) | (b) | `#include <windows.h>` (l.7) e `#include <bcrypt.h>` (l.8), sem guarda; `OpenCharacterArchive()` (l.181–213): `CreateFileW` (l.185, `FILE_FLAG_SEQUENTIAL_SCAN`), `GetFileSizeEx` (l.191), `ReadFile` (l.200/205), BCrypt SHA-256 (l.192–208), `CloseHandle` (l.213/231); `CharacterArchiveSet` guarda `std::array<HANDLE,3>` (l.219–240). Paths `D:\\packfile.pck` / `D:\\LvlSingl.pck` / `D:\\audio.pck` (l.14–59, 263–265) são **do guest Xbox** (resolvidos por `kernel::ResolvePath`, l.182) — esses não são problema. | Mesmo tratamento de `shader_preparation.cpp`: abrir com `open()`/`ifstream` POSIX e hashear com o SHA-256 portável compartilhado (ideal: extrair `Digest()` para um `sha256.h` comum aos dois arquivos); `HANDLE` → `int` fd ou `std::ifstream`. Risco funcional: `CampaignFeedbackReady()` depende desse hash — se falhar no Android, personagens/campanha não liberam. |
| `graphics.cpp` (1.788 linhas) | (b) | `#include <windows.h>` (l.3) sem guarda; único uso Win32 é a enumeração de modos de vídeo em `DarkwatchGraphicsWindow()` (l.1195–1198): `MONITORINFOEXW`, `GetMonitorInfoW(MonitorFromWindow(static_cast<HWND>(window), MONITOR_DEFAULTTOPRIMARY), …)`, `DEVMODEW`, `EnumDisplaySettingsW`. O resto é ImGui-core (portável) + `app::Desktop()` (l.1204, já usado como fallback). | Guardar o bloco l.1195–1198 com `#ifdef _WIN32` (ou `#ifndef __ANDROID__`); no Android, popular `g_modes` só com `app::Desktop()` + os modos que o host expuser (resolução do display via SDL/`ANativeWindow`). Nada mais a mudar: `ImGui::GetIO()`, `ImGui::GetForegroundDrawList()` etc. são backend-agnósticos. |
| `hd_ui.cpp` (144 linhas) | (b) | Classe `HdUi : public gpu::Extension` faz mmap Win32 do pack HD: `HANDLE file_ = INVALID_HANDLE_VALUE, mapping_ = nullptr` (l.27), `UnmapViewOfFile`/`CloseHandle` (l.39–41), `CreateFileW` (l.49), `GetFileSizeEx` (l.51), `CreateFileMappingW(PAGE_READONLY)` (l.54), `MapViewOfFile(FILE_MAP_READ)` (l.56). **Armadilha:** `hd_ui.cpp` não inclui `<windows.h>` diretamente — os tipos vêm transitivamente de um header do SDK (`app/app.h` ou `gpu/ext.h`, não conferível aqui porque `third_party/` está ausente). | Reescrever `Open()` com POSIX: `open()` + `fstat()` + `mmap(PROT_READ, MAP_PRIVATE)` + `munmap()`/`close()`; guardar o ramo Win32 com `#ifdef _WIN32` (mesmo padrão de `save_storage.cpp`). Confirmar na integração de onde vem o `HANDLE` hoje. |
| `controls.cpp` | (b) | `#include <windows.h>` (l.3) sem guarda; `ControlsDefaults()` usa `VK_ESCAPE`, `VK_RETURN` (l.~40); `ControlsKeyName()` (l.~300–324) usa `VK_LBUTTON`/`VK_RBUTTON`/`VK_MBUTTON`/`VK_XBUTTON1`/`VK_XBUTTON2`, `VK_SHIFT`, `VK_CONTROL`, `VK_MENU`, `MapVirtualKeyW(key, MAPVK_VK_TO_VSC)`, `GetKeyNameTextW()` e `WideCharToMultiByte(CP_UTF8, …)` (l.323). | No Android não existem códigos VK nem `MapVirtualKeyW`. Mapear os códigos de tecla do host: usar os códigos de `core/input.h` (`input::PcAction`, `input::kMouseWheel*` — já usados no arquivo) e, para o nome exibido, tabela própria ou códigos SDL (`SDL_GetKeyName`) vindos do host; fallback existente `snprintf(utf8, "Key %u", key)` (l.324) já cobre o caso sem nome. `ControlsLoad/Save` (toml) não mudam. |
| `fatal_assert.cpp` (35 linhas) | (b) | `#include <windows.h>` (l.7) sem guarda; lê a memória do guest via API do host Windows: `ReadProcessMemory(GetCurrentProcess(), base + address, out, size, &copied)` (l.~17) com `SIZE_T`. | No Android o `base` do guest já é um ponteiro mapeado no próprio processo: trocar por `std::memcpy(out, base + address, size)` após o mesmo check de limites (`address + size <= 1<<32`, já existente). Função é só diagnóstico (log `guest assertion: …` via `LOGE`). |
| `desktop_quit.cpp` (279 linhas) | (b) | `#include <windows.h>` (l.3); único uso Win32 é o disparo da saída em `ConfirmDesktopQuit()` (l.157): `PostMessageW(static_cast<HWND>(app::Window()), WM_CLOSE, 0, 0)`. Todo o resto (l.15–150, 162–279) é lógica portável de menu do guest: `mem::IsCommitted`, `kernel::CallGuest`, `DarkwatchCampaignReplayFinish`, `DarkwatchInvalidateMenuSnapshot`. | Trocar `PostMessageW(WM_CLOSE)` por um caminho de saída do host Android — ex.: `SDL_PushEvent(SDL_EVENT_QUIT)` (o `main.cpp` do Black já trata `SDL_EVENT_QUIT`) ou `app::RequestQuit()` se o SDK/host expuser; se não houver API de saída, a linha "QUIT TO DESKTOP" vira "Sair do jogo" chamando `ANativeActivity_finish` via JNI no launcher. Não descartar o arquivo: a injeção da linha no menu principal e o `ContinueSinglePlayer()` são reaproveitáveis. |
| `character_voice_diagnostic.cpp` (253 linhas) | (b) | Único ponto Win32: `FILE* file = _wfopen(path.c_str(), L"ab")` (l.133) — `_wfopen` e literal wide não existem no NDK. Resto portável (`std::filesystem::path`, `std::fprintf`, `std::getenv("DARKWATCH_CHARACTER_VOICE_TRACE")` l.28). | Trocar por `std::fopen(path.string().c_str(), "ab")` (ou `std::ofstream` com `ios::app`, como `skin_palette_diagnostic.cpp` já faz). Diagnóstico só ativo com a env var — no Android fica inerte salvo se o launcher passar o caminho por outro meio. |
### 1.2 (a) PORTÁVEL como está — 70 arquivos

**Tabela (a) — detalhe por arquivo:**

| Arquivo | Classe | Motivo | O que fazer no Android |
|---|---|---|---|
| `ambient_occlusion.cpp` | (a) | Só hooks `X86_FUNC` + `#include "xdk/d3d8.h"` (l.7, header do SDK XboxXBERecomp, presente no host Android como no Windows) + `gpu` hooks. Zero Win32. | Nada. |
| `audio_settings.cpp` | (a) | Só API `audio::` do SDK (`SurroundEnabled`, `SetSoundOutput`, `SoundOutput::Surround51/71`, l.17–43) + toml++. Nenhum XAudio2/DirectSound/WASAPI em `src/common/`. | Nada. Confirmar na integração que o backend de áudio do host Black expõe `audio::SetSoundOutput`. |
| `boss_intro.cpp` | (a) | Hooks puros (`mem::IsCommitted`, `memcpy`/`memcmp`); lido na íntegra (55 linhas). | Nada. |
| `camera_input.cpp` | (a) | Hooks + `controls.h`/`graphics_view.h`/`graphics_camera.h`/`kernel/kernel.h`. | Nada. |
| `campaign_replay.cpp` | (a) | Hooks + `kernel/kernel.h`/`kernel/memory.h`. | Nada. |
| `carry_all_weapons.cpp` | (a) | Hooks + `controls.h`/`graphics_view.h`/`cpu/x86_context.h`. | Nada. |
| `character_audio.cpp` | (a) | Hooks; `std::getenv("DARKWATCH_ONLINE_CAMPAIGN_PROBE")` (l.92, 179) + `fprintf(stderr)` — diagnóstico opcional, inerte sem a env var. | Nada. (No Android a env var não existe por padrão; ligar o probe exige outro meio.) |
| `character_melee.cpp` | (a) | Hooks + `character_runtime.h`/`character_voice_diagnostic.h`. | Nada. |
| `character_preview.cpp` | (a) | ImGui-core (`ImGui::GetWindowDrawList`, l.241) + `std::ifstream` (l.166) + `std::filesystem::path`. Sem Win32. | Nada. Requer contexto ImGui do host (Black já cria, `main.cpp:301`). |
| `character_runtime.cpp` | (a) | Hooks + STL (`std::atomic`, `thread_local` cache, l.41–51, 521). | Nada. |
| `character_secondary.cpp` | (a) | Hooks puros (251 linhas, nenhum token de plataforma). | Nada. |
| `character_selection.cpp` | (a) | toml++ + `std::mutex`. | Nada. |
| `character_throw.cpp` | (a) | Hooks + `cpu/x86_ops.h`. | Nada. |
| `coop.cpp` | (a) | Hooks + `core/input.h` (abstração de input do SDK). | Nada. |
| `coop_characters.cpp` | (a) | Hooks + `app/app.h`/`native_menu.h`. | Nada. |
| `coop_respawn_weapons.cpp` | (a) | Hooks + `core/log.h`. | Nada. |
| `coop_saves.cpp` | (a) | Hooks + `kernel/*`. | Nada. |
| `cri_diagnostic.cpp` | (a) | Hooks + `core/diag.h`/`core/log.h`. | Nada. |
| `cri_lifetime.cpp` | (a) | Hooks + `std::recursive_mutex`; lido na íntegra (67 linhas). | Nada. |
| `ejected_clips.cpp` | (a) | Hooks + `fprintf(stderr)` diagnóstico. | Nada. |
| `ejected_clips_contacts.cpp` | (a) | Hooks + `cpu/x86_ops.h`. | Nada. |
| `ejected_clips_runtime.cpp` | (a) | Hooks + `fprintf(stderr)` diagnóstico. | Nada. |
| `game_info.cpp` | (a) | `#include <windows.h>` (l.69) e `GetForegroundWindow()` (l.743) já estão sob `#ifdef _WIN32` (l.66–70, 742–745); no Android o ramo some e `foreground=false`. Resto: `app::kGame`, `InitDirectMouse`, hooks de mira. | Nada. Nota: `InitDirectMouse` (`input::SetMouseToStick(false)`) é específico de mouse de PC — inerte no Android, sem necessidade de remover. |
| `graphics_camera.cpp` | (a) | Hooks + `app/app.h`/`core/log.h`/`cpu/*`. | Nada. |
| `graphics_cinematic.cpp` | (a) | Hooks + `app/app.h`. | Nada. |
| `graphics_hud.cpp` | (a) | Hooks + `x86_ops.h`. | Nada. |
| `graphics_presentation.cpp` | (a) | Hooks + `#include "xdk/d3d8.h"` (l.4, SDK). | Nada. |
| `graphics_reticle.cpp` | (a) | Hooks + `graphics_camera.h`/`graphics_hud.h`. | Nada. |
| `graphics_route.cpp` | (a) | Hooks + `kernel::Current()`/`kernel::CallGuest` (l.241–434). | Nada. |
| `graphics_view.cpp` | (a) | toml++ (`LoadView`/`SaveView`, l.54–154). | Nada. |
| `grenade_switch.cpp` | (a) | Hooks + `cpu/x86_ops.h`. | Nada. |
| `ground_pound.cpp` | (a) | Hooks + `controls.h`; lido (147 linhas). | Nada. |
| `horse_diagnostic.cpp` | (a) | Hooks + `audio::TraceVoice` (l.276) + `core/diag.h`. | Nada. |
| `horse_voice_diagnostic.cpp` | (a) | Hooks + `audio::TraceVoice` (l.184); comentário "XACT" (l.164) refere-se ao formato do jogo, não a API Windows. | Nada. |
| `language.cpp` | (a) | toml++ + `std::filesystem`/`std::ifstream` (l.435–460). | Nada. |
| `menu_cursor.cpp` | (a) | ImGui-core (`ImGui::GetForegroundDrawList`, l.116) + `std::ifstream` (l.32). | Nada. Requer contexto ImGui do host. |
| `monster_audio.cpp` | (a) | Hooks + `monster_vocals.inc` (dados). | Nada. |
| `native_menu.cpp` | (a) | ImGui-core (`ImGui::GetIO().AppFocusLost`, l.460) + `core/input.h` + `core/diag.h` + `std::chrono`/`std::mutex`. | Nada. Requer contexto ImGui do host. |
| `online_area_travel.cpp` | (a) | Hooks + `std::chrono::steady_clock`. Sem sockets/rede. | Nada. |
| `online_campaign_barrier.cpp` | (a) | Hooks + `std::chrono`. Sem rede. | Nada. |
| `online_characters.cpp` | (a) | Hooks puros. Sem rede. | Nada. |
| `online_cinematics.cpp` | (a) | Hooks + `online_cinematic_resources.h`. Sem rede. | Nada. |
| `online_encounter_authority.cpp` | (a) | Hooks puros. Sem rede. | Nada. |
| `online_named_events.cpp` | (a) | Hooks puros. Sem rede. | Nada. |
| `online_session_probe.cpp` | (a) | Hooks + `std::fopen`/`std::fprintf` + `std::getenv("DARKWATCH_ONLINE_SESSION_PROBE")` (l.92–98) + `std::this_thread::sleep_for` (l.1010). Diagnóstico local; **nenhuma chamada de rede/socket**. | Nada. Inerte no Android sem a env var. |
| `online_story_events.cpp` | (a) | Hooks + `std::chrono`/`std::deque`. Sem rede. | Nada. |
| `player_corpses.cpp` | (a) | Hooks + `core/log.h`. | Nada. |
| `prompts.cpp` | (a) | Hooks + `std::ifstream` (l.116) + `core/diag.h`; `snprintf(name, "VK%02X", key)` (l.164) é só formatação de string, não API Win32. | Nada. |
| `ragdolls.cpp` | (a) | Hooks + `cpu/x86_ops.h`. | Nada. |
| `render_shaders.cpp` | (a) | Só `gpu::ShaderHooks` + `std::string` (reescrita de HLSL em `VertexProgram`); lido na íntegra (50 linhas). | Nada. Nota: a reescrita HLSL depende do backend do SDK; no host Android o caminho é HLSL→SPIR-V via glslang (como no Black). |
| `revolver_ammo.cpp` | (a) | Hooks + `cpu/x86_ops.h`. | Nada. |
| `save_profile_io.cpp` | (a) | `std::filesystem` + `kernel::ResolvePath("U:\\", 0)` (l.49–54) — `U:\` é drive do **guest Xbox**, resolvido pelo host; não é path Windows do host. | Nada. |
| `save_storage.cpp` | (a) | **Já dual-plataforma:** `#ifdef _WIN32` (l.10–18) escolhe `CreateFileW`/`MoveFileExW`, e o ramo `#else` (l.14, 123–154) usa POSIX (`open(O_WRONLY\|O_CREAT\|O_EXCL)`, `fsync`, `rename`). Compila no Android sem tocar. | Nada no código; validar em runtime no Android a atomicidade (fsync/rename) e o diretório de saves resolvido pelo host. |
| `script_resume.cpp` | (a) | Hook mínimo (7 linhas, só `cpu/x86_ops.h`). | Nada. |
| `script_timing.cpp` | (a) | Hook mínimo (só `cpu/x86_context.h`). | Nada. |
| `skin_palette.cpp` | (a) | Hooks + `kernel/*`. | Nada. |
| `skin_palette_diagnostic.cpp` | (a) | Hooks + `std::getenv("XBE_SKIN_PALETTE_TRACE")` (l.68) + `std::filesystem::create_directories`/`std::ofstream` p/ `diag::CaptureDir()` (l.193–194). | Nada. Exige que `diag::CaptureDir()` aponte p/ diretório gravável no Android. |
| `skip_intro.cpp` | (a) | Hooks puros; lido na íntegra (17 linhas). | Nada. |
| `sound_pool.cpp` | (a) | Hooks puros; lido na íntegra (33 linhas). | Nada. |
| `starter_grip.cpp` | (a) | Hooks + include de `../../../launcher/body_weapon_grips.inc` (dados do launcher). | Nada. |
| `third_person_aim.cpp` | (a) | Hooks + `graphics_camera.h`. | Nada. |
| `third_person_body.cpp` | (a) | Hooks + `cpu/x86_ops.h`. | Nada. |
| `third_person_death.cpp` | (a) | Hooks + `kernel/*`. | Nada. |
| `third_person_locomotion.cpp` | (a) | Hooks + `cpu/x86_ops.h`. | Nada. |
| `third_person_reload.cpp` | (a) | Hooks + `cpu/x86_ops.h`. | Nada. |
| `third_person_visibility.cpp` | (a) | Hooks + `graphics_camera.h`. | Nada. |
| `third_person_weapon.cpp` | (a) | Hooks + include de `../../../launcher/body_reload_parts.inc` (dados do launcher). | Nada. |
| `versus_menu.cpp` | (a) | ImGui-core (`ImGui::Begin("Versus Characters"…)`, l.257–273) + hooks. | Nada. Requer contexto ImGui do host. |
| `weapon_input.cpp` | (a) | Hooks + `controls.h`/`weapon_wheel.h`. | Nada. |
| `weapon_wheel.cpp` | (a) | ImGui-core (`ImGui::GetForegroundDrawList`, l.163) + hooks. | Nada. Requer contexto ImGui do host. |
### 1.3 (c) DESCARTAR — nenhum arquivo

Nenhum dos 78 é exclusivamente Windows. Fora do escopo desta tabela, mas registrado:
`src/common/windows.manifest` e `src/common/game.rc.in` são artefatos de build
Windows (manifesto/ícone) e não entram no APK; o `darkwatch_hd_ui_builder`
(`src/tools/prepare_hd_ui.cpp`) é ferramenta de PC.

### 1.4 Os 8 arquivos mais arriscados (ordem de risco)

1. **`shader_preparation.cpp`** — maior superfície Win32 (BCrypt, `\\?\`,
   `CreateFileW`/`MoveFileExW`, `GetTickCount64`) e é o gate dos 4.514
   shaders; sem ele não há cache de shaders no Android. Exige SHA-256
   portável + ramo POSIX.
2. **`graphics.cpp`** — 1.788 linhas, UI inteira do jogo em ImGui + enumeração
   de modos de vídeo Win32; qualquer erro no `#ifdef` quebra o menu ou a
   lista de resoluções. Depende de `app::Desktop()` no host.
3. **`character_content.cpp`** — hash SHA-256 (BCrypt) dos `.pck` como portão
   de liberação de personagens/campanha; falha silenciosa aqui = conteúdo
   travado sem mensagem clara.
4. **`hd_ui.cpp`** — mmap Win32 do pack HD; `windows.h` nem é incluído
   diretamente (vem transitivamente do SDK, não conferível aqui) — risco de
   o arquivo nem compilar no host Android até a reescrita POSIX.
5. **`controls.cpp`** — nomes de teclas dependem de `MapVirtualKeyW`/
   `GetKeyNameTextW`; no Android precisa de mapeamento novo (SDL/host) ou o
   menu de controles mostra só "Key N".
6. **`desktop_quit.cpp`** — precisa de um caminho de saída real no host
   Android (`SDL_EVENT_QUIT` / `finish()`); sem ele a linha "Sair" fica muda
   e o usuário não consegue fechar o jogo pelo menu.
7. **`save_storage.cpp`** — classificado (a), mas o ramo POSIX nunca rodou no
   Android: validar `fsync`/`rename` atômicos e o diretório de saves no
   armazenamento do app antes de declarar pronto.
8. **`character_voice_diagnostic.cpp`** — `_wfopen` (l.133) é trivial, mas é o
   tipo de detalhe que quebra o build inteiro e passa despercebido por ser
   "só diagnóstico".

### 1.5 Observações gerais para o port

- **Padrão a reutilizar:** `save_storage.cpp` já mostra como o repo faz
  dual-plataforma (`#ifdef _WIN32` / `#else` POSIX). Aplicar o mesmo padrão
  a `shader_preparation.cpp`, `character_content.cpp` e `hd_ui.cpp` em vez
  de inventar outro.
- **SHA-256:** usado em 2 arquivos (`shader_preparation.cpp`,
  `character_content.cpp`) via BCrypt. Unificar num único `Digest()` portável
  (BoringSSL do NDK ou implementação header-only) e compartilhar.
- **ImGui:** 7 arquivos usam ImGui-core (`graphics.cpp`,
  `character_preview.cpp`, `menu_cursor.cpp`, `native_menu.cpp`,
  `versus_menu.cpp`, `weapon_wheel.cpp` + `graphics.h` via `graphics.cpp`).
  Nenhum usa backend Win32 — o host Black já cria o contexto ImGui e usa
  SDL3, então esses arquivos compilam como estão.
- **Diagnósticos por env var:** `character_audio.cpp`,
  `character_content.cpp`, `character_voice_diagnostic.cpp`,
  `online_session_probe.cpp`, `skin_palette_diagnostic.cpp` ligam traces por
  `std::getenv(...)`. No Android essas vars não existem por padrão — os
  diagnósticos ficam inertes; se o port quiser usá-los, o launcher precisa
  expor outro gatilho (toggle/argumento).
- **"Online" não é rede:** os 8 `online_*.cpp` são hooks de sincronização
  local (co-op emulado via memória do guest, `std::chrono` para timeouts).
  Nenhum socket, HTTP ou DNS em todo `src/common/`.
- **Caminhos de guest:** `D:\*.pck`, `U:\` e `\\?\` aparecem no código, mas
  `D:`/`U:` são drives do Xbox resolvidos por `kernel::ResolvePath` — só o
  `\\?\` de `shader_preparation.cpp` é path de host Windows de verdade.
- **A verificar na integração** (SDK ausente neste workspace): se o host
  Black-Android expõe `app::Window()`, `app::Desktop()`, `app::ExeDir()`,
  `diag::CaptureDir()`, `audio::SetSoundOutput`/`SurroundAvailable` e um
  caminho de saída (`SDL_EVENT_QUIT` ou equivalente) com as mesmas
  assinaturas do Windows.

## 2. Pin do SDK — DECIDIDO: `99078b1` (o do Black)

- **Veredito: usar `99078b1` para o port inteiro** (host Android + recompile do jogo).
  É o pin contra o qual o host Black foi escrito e testado, e a mudança a partir do
  pin do Darkwatch é pequena e compatível (ver abaixo). Fonte: `/tmp/dw-sdk-pin.md`
  (comparação completa); checkouts em `/tmp/sdk-40e9c35` e `/tmp/sdk-99078b1`;
  diff líquido em `/tmp/sdk-pin-diff.txt`.
- **Correção de premissa: os pins NÃO divergem.** `40e9c35` (15/10, "Add BLACK porting
  information to README") é **ancestral** de `99078b1` (18/10, "Release ships the
  compiler instead of the game code") — 8 commits, 3 dias, diff líquido de 9 arquivos
  (+103/−31). Verificado independentemente: `git merge-base` = `40e9c35`,
  `git log 40e9c35..99078b1` = 8 commits, diffstat confere.
- **O fluxo DLL não existe em nenhum dos dois pins.** Foi adicionado em `b47e2e9` e
  revertido em `3010abc` dentro do intervalo (net zero); `game_code.cpp` não existe
  em nenhum checkout. O fluxo só existe no main a partir de `4256397` (21/10), onde
  `dispatch.cpp` passa a usar `LoadLibraryW`/`GetProcAddress` (Windows-only) — ou
  seja, **`99078b1` é o último commit seguro, o teto, não o piso.** Não subir para
  o main: quebra o build Android em `dispatch.cpp`, no `XbeRecomp.cmake` e no formato
  do código gerado. O pin do Black não é obrigatório *por causa* do DLL entre estes
  dois pins — os dois são pré-DLL; ele é recomendado porque é o pin testado do host
  e traz 3 fixes (abaixo).

### 2.1 Diff da API do runtime (só `runtime/gpu/shaders.h` mudou nos headers)

Nenhum header que o host usa mudou: `app/app.h`, `kernel/kernel.h`, `xdk/hle.h`,
`core/input.h`, `gpu/backend.h`, `audio/audio.h`, `core/log.h`, `core/diag.h`,
`kernel/memory.h`, `xdk/d3d8.h`, `xdk/layout.h`, `gpu/texture.h`, `gpu/vertex.h`,
`gpu/state.h` — zero diff. `cmake/XbeRecomp.cmake` é byte-idêntico. `SDK_VERSION`
é `0.1.0` nos dois pins.

| Arquivo | Mudança | Impacto no Android |
|---|---|---|
| `runtime/gpu/shaders.h` | Novo enum `kTexTarget = 8`; nova função `ReadsViewportOffset()`; `DrawConstants` ganha `float rtshift[4]` no fim (2080 → 2096 bytes, medido compilando; com o `hostscale[4]` do patch, 2112 — todos < 3072, `kUboRange` do host) | Adições compatíveis, nada removido/renomeado. |
| `runtime/gpu/shaders.cpp` | Nova `TexUv()` (shift de RT via `rtshift`), `ReadsViewportOffset()`, `kCommonTail` ganha `rtshift` | **Inerte p/ o host Vulkan:** o Black nunca seta `kTexTarget` nem escreve `c.rtshift`; `TexUv()` reduz-se ao comportamento antigo. `ReadsViewportOffset()` só é chamada pelo `d3d12.cpp` (excluído). |
| `runtime/kernel/xboxkrnl.cpp:1234,1247` | `XC_AUDIO_FLAGS` (índice 9) `0x00010001` → `0` | **Revalidar:** o `GetSpeakerConfig` do Black não lê a flag, mas o game code pode consultar o índice 9 diretamente. |
| `runtime/gpu/d3d12.cpp` | `PointScale()` → `TargetScale()` + `RenderTargetShift()` | Zero impacto Android — excluído do build. |
| `runtime/xdk/dsound.cpp` | Nova `StereoFold()` (−3 dB) e mix aditivo em vez de máximo | Zero impacto Android se o host seguir o Black (exclui `dsound.cpp`); afeta o build Windows. |
| `runtime/audio/xaudio2.cpp` | Fila adaptativa (starve → depth 3..10) | Zero impacto Android — excluído. |
| `templates/game/*`, `README.md` | Release empacota `compiler/` sem game code | Só empacotamento Windows; o runtime em `99078b1` ainda não tem o fluxo DLL. |

### 2.2 O que `99078b1` traz de graça (fixes que `40e9c35` não tem)

1. Render-target reads com pixel offset correto (`09f0a37`) — relevante p/ o
   Darkwatch, cujo patch trabalha pesado nessa área (viewport offset / `hostscale`).
2. Mixagem estéreo correta dos bins (`9482feb`).
3. Kernel reporta stereo (`5f760a2`).
4. Fila de áudio anti-starvation (`05c551b`).

### 2.3 Teste de aplicação do `xbexbe.patch` no pin do Black

`git apply --check`: exit 0 em `40e9c35`, exit 1 em `99078b1`. **`42/47 arquivos
aplicam limpos; 308/317 hunks aplicam; 9 hunks rejeitados em 5 arquivos`** (confirmado
hunk a hunk com `git apply --reject` em cópia descartável).

| Arquivo | Hunks rejeitados | Natureza |
|---|---|---|
| `runtime/audio/xaudio2.cpp` | 1/2 (`@@ -16`, reescrita de `StartOutput`) | O pin mudou a lógica de fila dentro da mesma função. Só afeta o build Windows. |
| `runtime/gpu/d3d12.cpp` | 4/107 (`@@ -511`, `@@ -1529`, `@@ -2040`, `@@ -2179`) | O pin renomeou `PointScale()` → `TargetScale()` e removeu o `-0.5` em `texsize.zw`. Só afeta o build Windows. |
| `runtime/gpu/shaders.cpp` | 1/8 (`@@ -53`, `kCommonTail`) | O patch adiciona `float4 hostscale;` onde o pin adicionou `float4 rtshift;` — **rebase trivial mas obrigatório** (outros hunks do patch referenciam `hostscale`; sem ele o HLSL gerado não compila). |
| `runtime/gpu/shaders.h` | 1/2 (`@@ -96`, `DrawConstants`) | O patch adiciona `float hostscale[4];` onde o pin adicionou `float rtshift[4];`. **A ordem tem que ser idêntica nos dois lados** (struct ↔ `kCommonTail`). |
| `runtime/xdk/dsound.cpp` | 2/31 (`@@ -203` `SpeakerGain`, `@@ -216` `Levels`) | O pin inseriu `StereoFold()` no mesmo ponto. Merge: `SpeakerGain(v, b) * StereoFold(b)` — tratam coisas diferentes e são compatíveis. Só afeta o build Windows (o Android usa `src/sound/`). |

**Para o Android, só importam `shaders.h`/`shaders.cpp`.** `hostscale` × `rtshift`
são dois mecanismos p/ o mesmo problema (half-pixel) com semânticas diferentes
(`rtshift` é por estágio de textura; `hostscale` corrige `oPos` no vertex shader
e os pontos) — no merge os dois `float4` coexistem, ordem igual nos dois lados.
Atenção: com o `hostscale` zerado (o `vulkan.cpp` do Black não o preenche), a
correção de viewport vira no-op seguro no Android; se o Darkwatch quiser a
correção atuando, o `vulkan.cpp` precisa preencher `hostscale[2]/[3]` como o patch
faz no `d3d12.cpp`.

### 2.4 O que revalidar ao mudar de pin (`40e9c35` → `99078b1`)

- [ ] Rebase dos 9 hunks e build do `darkwatch_xbe` (Windows).
- [ ] Áudio: kernel agora reporta stereo; mix soma em vez de max; confirmar com o
      `dsound.cpp` mergeado (7.1 / XTLK).
- [ ] Visual de render targets: `rtshift` muda como RTs são lidos (espelhos, scopes,
      glow chain); comparar antes/depois.
- [ ] Atualizar `config/xbexbe-toolchain.json` (`"commit"` → `99078b1…`) e prover o
      checkout em `third_party/XboxXBERecomp` (hoje inexistente no workspace).
- [ ] Android: rebuild do `libmain.so` com `99078b1` + patch rebasado; conferir
      `sizeof(DrawConstants)` = 2112 ≤ 3072 e a ordem `rtshift`/`hostscale`.
- [ ] Áudio no aparelho: confirmar que o Darkwatch não depende do `XC_AUDIO_FLAGS`
      antigo (`0x00010001`).
- [ ] Não subir para o main (fluxo DLL, §2 acima).

Se ficar no `40e9c35`: nada a rebasar agora, mas perde-se os 3 fixes, diverge-se do
host Black de referência, e o próximo rebase será maior que estes 9 hunks.

## 3. Classificação do `patches/xbexbe.patch` (10.213 linhas, 47 arquivos)

O patch foi feito sobre o SDK pinado `40e9c35`. Classificação por arquivo — o que é
fix de gameplay/SDK portável (aplica-se no Android, no pin certo) vs. o que é
D3D12/XAudio2/Win32 (morre com o host Windows; o comportamento, quando for fix de
jogo, precisa ser re-expresso no host Vulkan/SDL do Black).

**Regra de leitura:** o `CMakeLists.txt` do Black exclui do `libmain.so` exatamente
`runtime/app/`, `core/input.cpp`, `gpu/d3d12.cpp`, `gpu/render_thread.cpp`,
`audio/xaudio2.cpp`, `xdk/dsound.cpp` e `xdk/d3d8.cpp` — ou seja, o patch do Darkwatch
nesses arquivos NÃO é herdado automaticamente: o que for fix de comportamento do jogo
tem que ser portado como comportamento para `src/sound/`, `src/d3d/` e `native/`.

### 3.1 DESCARTAR no Android (host Windows — sem equivalente a aplicar)

| Arquivo do patch | Linhas | Por quê descarta | O que fazer no lugar |
|---|---|---|---|
| `runtime/gpu/d3d12.cpp` | 1.485 | Backend D3D12 inteiro (MSAA `SelectSamples`, `RenderScale`, `ClearPresentationBars`, `CapSaveRaw`, gamma LUT). Só existe no Windows. | O comportamento (escala de render, MSAA 1/2/4x) já existe no host Vulkan do Black (`render_percent`, `dynamic_resolution.cpp`); o `msaa_samples` do `app.h` do Darkwatch vira opção do host. |
| `runtime/gpu/gtao.cpp` / `gtao.h` | 410+72 | GTAO via D3D12 (`ID3D12*`, `DXGI`, `windows.h`). | O Black não tem GTAO. Se quiser AO no Android, reimplementar no Vulkan — fora do escopo da v1. |
| `runtime/gpu/xegtao/*` (core.inl 856, types.inl 265, XeGTAO.h 263, LICENSE, UPSTREAM.md) | 1.397 | XeGTAO é matemática pura (HLSL/C++), mas só tem consumidor no backend D3D12. | Guardar como referência; sem consumidor Vulkan, não entra na v1. |
| `runtime/audio/xaudio2.cpp` | 150 | XAudio2 (`IXAudio2`, `CoCreate`, mastering voice). | O host Android usa SDL3 (`native/audio.cpp` + `src/sound/`). O log detalhado de sessão (`processed/submitted/played`) é ideia reaproveitável no `src/sound/` se o áudio falhar. |
| `runtime/app/main.cpp` | 259 | `wWinMain`, `WndProc`, `ImGui_ImplWin32`, crash dump Windows, `MessageBoxW`. | Substituído por `native/main.cpp` do Black (loop SDL, `Pace()`, lifecycle). |
| `runtime/app/game_files.cpp` | 89 | `MessageBoxW` p/ erro de arquivos (o resto é lógica de verificação, ver 3.2). | A parte `MessageBoxW` vira log/toast no Android; a verificação de arquivos já existe no `native/game_files.cpp` do Black. |
| `runtime/gpu/ext.h` (parte D3D12) | 23 | Tipos `ID3D12*` no backend. | N/A — o `backend.h` do host Vulkan é outro. |

### 3.2 PORTÁVEL como comportamento (o patch não aplica direto, o fix precisa ser portado)

Estes arquivos são excluídos do build Android pelo filtro do Black — mas o conteúdo
é fix de jogo, não de plataforma. Portar como comportamento, não como patch:

| Arquivo do patch | Linhas | Conteúdo portável | Para onde vai no Android |
|---|---|---|---|
| `runtime/xdk/dsound.cpp` | 952 | Modelo de atenuação de vozes (`VoiceDataAttenuation`, `MillibelAttenuation`, `VoiceAttenuation` — matemática pura, wrapping de 32 bits), `FlushEx`/streams, `AuditExports`. | `src/sound/` do Black (`buffers.cpp`/`mixer.cpp`/`streams.cpp`): re-expressar a atenuação e o flush. O áudio CRI/`sound_pool` do Darkwatch depende disto. |
| `runtime/xdk/d3d8.cpp` | 415 | HLE D3D8: `GetVertexShaderFunction`/`LoadVertexShaderProgram` (+103 linhas), rastreio de primitiva imediata (`g_im_prim`), `SetScissors`, `CopyRects`, `SetGammaRamp`, `SetPixelShaderConstant`. | `src/d3d/d3d8.cpp` do Black: comparar função a função e portar o que faltar — é o arquivo que decide se o jogo desenha certo. |
| `runtime/core/input.cpp` / `input.h` | 654+105 | Lógica SDL portável: slots fixos no multiplayer, `PadBindings`/`PcBindings` rebindáveis, captura de botão, mouse-to-stick, `ReportSdlError`. Só os códigos `VK_*` (0x26/0x28/…) são Win32. | `native/input.cpp` do Black: importar o modelo de bindings/slots; trocar VK por keycodes SDL/Android. |
| `runtime/gpu/render_thread.cpp` | 107 | Anel de headers, `StateRanges`, fences — backend-agnóstico. | `src/d3d/render_thread.cpp` do Black (M10): comparar e portar os deltas. |
| `runtime/gpu/shaders.cpp` / `shaders.h` / `state.h` / `sampler_policy.h` | 43+3+17+21 | Geração de HLSL (`VertexProgramHlsl`, `PointHlsl`, `sbyte`, `ilu_exp`) — o HLSL é o mesmo que o glslang compila no Android. | Direto: o `native/vk_shader.cpp` do Black compila esse HLSL; os deltas de `shaders.cpp` viajam com o SDK. |
| `runtime/gpu/backend.h` | 23 | Interface do backend (sem D3D12). | Referência p/ conferir a interface `gpu::Backend` do host Vulkan. |

### 3.3 PORTÁVEL — aplica no pin certo (SDK runtime, fora do filtro do Black)

| Arquivo do patch | Linhas | Conteúdo | Nota Android |
|---|---|---|---|
| `runtime/app/settings.cpp` / `app.h` | 152+29 | Settings toml: `render_percent`, `msaa_samples`, `aspect_ratio`, `ambient_occlusion`, `brightness_percent`, `Snapshot()`/`Normalize()`/`Apply()`, `Save()` atômico. `std::filesystem` é portável. | O Black tem seu próprio `app::Settings`; importar os campos novos (`aspect_ratio`, `brightness_percent`) p/ `src/common/options.h`. |
| `runtime/kernel/files.cpp` | 221 | Resolução de paths do guest, `NtCreateFile`/`NtOpenFile`/`NtQueryDirectoryFile`, offsets. `fopen` é portável. | Aplica no SDK; validar no pin escolhido (§2). |
| `runtime/kernel/xboxkrnl.cpp` / `objects.cpp` / `threads.cpp` / `boot.cpp` / `disc.h` / `layout.h` / `kernel.h` | 41+36+2+4+4+6+5 | Fixes de kernel (objetos, threads, boot, disco). | Aplica no SDK; validar no pin escolhido. |
| `runtime/xdk/xnet.cpp` | 54 | `XOnlineStartup`/`Cleanup` com refcount, `XOnlineGetUsers` (enumeração offline, sem rede), `WSAStartup`. O "Winsock" aqui é a camada de thunks XNet do SDK, não Winsock do host. | Aplica no SDK (o Black não exclui `xnet.cpp`); system-link real precisa validar sockets no Android — fora da v1. |
| `runtime/xdk/xapi.cpp` / `layout.h` / `d3d8.h` | 3+6+1 | Pequenos fixes XDK. | Aplica no SDK. |
| `runtime/core/log.cpp` / `log.h` / `diag.h` | 69+25+11 | Logging/diagnóstico (`fopen`, `std::filesystem`). | Portável; o host Android já loga via logcat (`core/log.h` do Black). |
| `runtime/cpu/dispatch.cpp` / `x86_ops.h` | 28+11 | Dispatch x86→C++ (o coração do recompilado, roda no ARM64 via código gerado). | Aplica no SDK. |
| `runtime/audio/audio.h` | 22 | Interface de saída de áudio (largura de frame fixada antes do primeiro render). | Portável; o Black exclui só o `xaudio2.cpp`, não o header. |
| `xdk/5849/signatures.toml` / `layout.toml` | 27+2 | Dados de símbolos/layout do XDK 5849 — específicos do Darkwatch. | Essenciais p/ o recompile; viajam com o `game.toml`. |
| `tools/symbols/main.cpp` / `tools/recomp/codegen.cpp` | 12+3 | Ferramentas de PC (símbolos, codegen). | Roda no PC durante o recompile, não vai p/ o APK. |
| `cmake/XbeRecomp.cmake` | 3 | Adiciona `kImageSize` ao lado de `kImageSha1`. | O Black gera `kImageSha1` no próprio CMakeLists; importar o `kImageSize` se o host precisar. |
| `runtime/app/system_info.cpp` | 2 | Info do sistema p/ log. | Portável. |

### 3.4 O que o patch perde se o pin for o do Black — ver §2 (decidido: `99078b1`)

O patch foi escrito contra `40e9c35`; o pin escolhido é `99078b1`. **Nada se perde
em conteúdo** — nenhum hunk é descartado, 308/317 aplicam limpos e os 9 rejeitados
precisam de rebase manual (detalhe na §2.3; p/ o Android só `shaders.h`/`shaders.cpp`
importam). Os hunks de §3.1 morrem de qualquer jeito (são host Windows); os de §3.2
precisam ser portados como comportamento independentemente do pin.

## 4. Esqueleto `android/` — o que contém e o que falta

Criado como cópia do host Black-Android HEAD `8e9c6fc` em
`~/workspace/darkwatch-android/android/` (73 arquivos, 2,1 MB, zero arquivos
do jogo — verificado: nenhum `.xbe`/`.iso`/`.pck`).

### 4.1 O que foi copiado (genérico, §6.1 do black-head-diff)

`native/vulkan.cpp`, `vk_shader.cpp/.h`, `main.cpp`, `dynamic_resolution.cpp`,
`audio.cpp`, `input.cpp`, `touch.cpp`, `gyro.cpp`, `ui.cpp`, `game_host.cpp`,
`host.h`, `game_files.cpp`, `update.cpp`, `native/compat/`, `src/d3d/`,
`src/sound/`, `src/audio/output.h`, `src/common/aspect.h`, `keys.h`,
`mouse_keyboard.h`, `CMakeLists.txt`, `tools/`, `build.bat`, `build.gradle`,
`settings.gradle`, `gradle/`, `app/build.gradle`, `AndroidManifest.xml`,
`LICENSE`. `README.md` e `CLAUDE.md` reescritos para Darkwatch.

### 4.2 O que foi trocado

- `config/game.toml` ← o do Darkwatch, byte-idêntico (title `0x43430016`,
  entry `0x159E95`, XDK 5849, `partitions = 128`).
- Pacote Java `com.racas.black` → **`com.cowkillers.darkwatch`** (diretório,
  `package`, `BlackActivity` → `DarkwatchActivity`, `namespace`/`applicationId`,
  `SHARED = "Darkwatch"`, pasta `/storage/emulated/0/Darkwatch`, JNI
  `Java_com_cowkillers_darkwatch_DarkwatchActivity_nativeLoose*` em
  `native/input.cpp`, `UpdateChecker` → repo `CowKillers/darkwatch-android`,
  `DARKWATCH_KEYSTORE*` no Gradle e no workflow).
- `src/common/europe.patch` removido + todo o código de conversão de XBE
  europeu em `native/game_files.cpp` (`EuropePatch`, `ConvertEurope`,
  `kEuropeSha1`, bloco `.incbin`, `PatchReader` — este último ficou sem uso) +
  `EUROPE_PATCH` no `CMakeLists.txt`. `kImageSha1` continua gerado pelo CMake
  a partir de `assets/default.xbe` — passa a ser o SHA-1 do XBE do Darkwatch
  automaticamente quando a ISO chegar.
- `src/game/` (hooks do BLACK) removido; no lugar, `darkwatch_hooks.cpp`
  (vazio, só comentário) + `README-DARKWATCH-HOOKS.md` explicando onde os
  hooks do Darkwatch entram.
- `src/common/game_info.cpp`: só identidade (title/log/settings/missing) →
  Darkwatch; a tabela `.options` continua a do BLACK, marcada `TODO-DARKWATCH`.
- `src/common/options.h`, `menu.cpp/.h`, `translations.cpp/.h`: mantidos como
  estrutura, com banner `TODO-DARKWATCH` no topo. `src/sound/mixer.cpp`:
  comentários descrevem o mixing do BLACK — nota no topo.
- `ci/` (XBE criptografado do BLACK) e `.github/workflows/build.yml` removidos
  — sem CI com XBE neste projeto.
- `build.bat`: `GAME_TITLE=Darkwatch`; mensagem de falta de jogo ajustada p/
  a revisão pinada.

### 4.3 Os 3 achados do survey incorporados (`native/vulkan.cpp`, com origem marcada)

1. **PES5 quirk G57 + DXT incondicional** — toggles `kDwDecodeDxtOnCpuAlways`
   e `kDwMaliForceRenderPasses` (ambos `false` por padrão). O Black não usa
   extended dynamic state, então o análogo do quirk G57 aqui é forçar
   render passes (`dynamic_ = false`) em Mali (vendor `0x13B5`) em vez de
   dynamic rendering; o DXT incondicional muda `tx.decode` para
   `bc && (!bc_ || kDwDecodeDxtOnCpuAlways)`.
2. **reSOT fallback "pipeline rejeitado → pula o draw"** — os dois sítios de
   criação de pipeline (`FullScreenPipeline`, `EnsurePipeline`) retornam pipe
   nulo com log, e o draw site já retornava em pipe nulo (`if (!pipe) return;`
   — o comportamento já existia; o que faltava era o log e o sítio silencioso
   do `FullScreenPipeline`).
3. **DW5 padrão "nomear passo + GPU"** — os logs de falha de pipeline agora
   incluem nome da GPU, vendor ID e driver version. O `PickDevice` já fazia
   isso p/ rejeições; os caminhos de pipeline não faziam.

### 4.4 O que falta para a primeira build (além da ISO)

1. ISO/XISO do usuário com a revisão pinada (SHA-256 `72fc8033…`).
2. Recompile no PC (`build.bat`: extrai o XBE, gera `generated/game/` — 128
   partições, esperar ~2× o tempo da primeira build do BLACK).
3. Hooks do Darkwatch portados (§1) para `src/game/` + `src/common/`.
4. Rebase dos 9 hunks do `xbexbe.patch` no pin `99078b1` (decidido, §2.3) e
   atualização de `config/xbexbe-toolchain.json` + `third_party/XboxXBERecomp`.
5. Arte do launcher + layout touch personalizado.
6. Detalhe: pin fechado (`99078b1`) — o `CMakeLists.txt` do esqueleto já carrega
   esse pin; o README do esqueleto foi atualizado junto.

## 5. Fontes

- `~/workspace/darkwatch-android/xbexbe/CMakeLists.txt`,
  `xbexbe/src/common/`, `patches/xbexbe.patch`, `config/xbexbe-toolchain.json`,
  `dependencies.lock.json`, `launcher/supported-disc.json`.
- `~/workspace/darkwatch-android/host-ref/Black-Android` (HEAD `8e9c6fc`).
- `analysis/black-head-diff.md`, `analysis/xbox-ports-survey.md`.
- Mapeamento detalhado dos hooks: `/tmp/dw-hook-mapping.md` (fonte da §1).

## 6. Próximos passos (ordem)

1. Pin fechado (§2: `99078b1`) — o `android/CMakeLists.txt` já carrega esse pin;
   confirmar o `GIT_TAG` na primeira build e atualizar o README do esqueleto (feito).
2. Portar os 8 arquivos (b) — começar por `shader_preparation.cpp` (gate dos 4.514
   shaders) com o `Digest()` SHA-256 portável compartilhado com `character_content.cpp`.
3. Copiar os 70 arquivos (a) para `android/src/game/` + `android/src/common/` (onde
   houver colisão de nome com o host Black, o do Darkwatch vence — são os hooks do jogo).
4. Portar como comportamento os fixes de §3.2 (`dsound.cpp` → `src/sound/`,
   `d3d8.cpp` → `src/d3d/d3d8.cpp`, `input.cpp` → `native/input.cpp`).
5. Receber a ISO, rodar `build.bat`, conferir `kImageSha1` no log, probe no S23.
6. Primeiro teste no S20+ (Mali-G77) com os toggles do §4.3 desligados; ligar
   `kDwDecodeDxtOnCpuAlways` / `kDwMaliForceRenderPasses` um de cada vez se houver
   sintoma (geometria esticada, upload BC, pipeline rejeitado).
