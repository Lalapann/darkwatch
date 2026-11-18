# Darkwatch-Android — APK v1: relatório de build

Data: 15/11/2026. Build v1 concluída e verificada. APK assinado com a chave do MvC2,
ship gate PASS. **Não testado no aparelho** (S23/S20+ pendentes) — entrega é do orquestrador.

## Artefato

| Campo | Valor |
|---|---|
| APK assinado | `~/workspace/darkwatch-android/android/app/build/outputs/apk/release/app-release-signed.apk` |
| Tamanho | 53.020.285 bytes (~50,6 MB) |
| Pacote | `com.cowkillers.darkwatch` |
| versionCode | **1794764821** (timestamp Unix novo, gerado no launch da build12) |
| versionName | `1.0` |
| Assinatura | SHA-256 `f2863c0f abd8886a ea8c1904 2f61d0d2 e960600a 0fc8d53c 759da95c 54553fd8` — **chave do MvC2** (`F2:86:3C:0F…`), alias `androiddebugkey` |
| Build Gradle | `BUILD SUCCESSFUL in 1m 18s` (build12, log `/tmp/darkwatch-v1-build12.log`) |
| .so no APK | `libmain.so` 45.996.496 B, `libSDL3.so` 1.569.760 B, `libc++_shared.so` 1.253.544 B (arm64-v8a) |

Atenção: o Gradle assina o `app-release.apk` (53.014.194 B) com o debug keystore
padrão (`~/.android/debug.keystore`, SHA-256 `8cd567a7…`) — **esse arquivo NÃO é o
entregável**. O entregável é o `-signed.apk`, re-assinado com o keystore do MvC2
(`apksigner sign --ks ~/workspace/user/keystores/mvc2-debug.keystore --ks-pass
pass:android --key-pass pass:android`) e verificado com `apksigner verify
--print-certs`. Não confie no `app-release.apk` sem o sufixo.

`default.xbe` **não vai dentro do APK** — por desenho, não por falha: o launcher
importa o data pack (3,91 GB, 23 arquivos verificados, `analysis/datapack.md`) do
armazenamento do celular; o APK é só runtime + launcher. `android/assets/default.xbe`
existe no projeto como referência de build, e a mensagem de dado ausente
(`kGame.missing`) orienta o usuário a colocar o jogo na pasta Darkwatch do celular.

## Ship gate — PASS

`llvm-nm -D` (NDK 28.2.13676358) em `libmain.so` extraído do APK assinado:

- 508 símbolos indefinidos no total; 260 resolvidos dentro do APK
  (libSDL3.so / libc++_shared.so / o próprio libmain.so);
- 248 sem provedor no APK — **todos de sistema**: libc (malloc, memcpy, socket,
  pthread_*, mmap…), libm (sin, cos, pow, log…), liblog (`__android_log_print`),
  libandroid (`__system_property_get`), libdl (`dl_iterate_phdr`) e libvulkan
  (todas as `vk*`);
- **zero símbolo com prefixo do projeto sem provedor** (fps60_, settings_, rt_,
  larecomp, adrenotools, Java_, hook_, Darkwatch, game::). Os únicos dois
  "hits" do grep foram `getsockopt`/`setsockopt` — falso positivo do padrão
  `opt`, são funções libc;
- `libSDL3.so`: zero símbolo de projeto indefinido;
- os 5 símbolos do glue novo estão **definidos** em libmain.so
  (`_ZN4game3OptEv`, `_ZN4game12BootLanguageEv`,
  `_ZN4game17LanguageAvailableE…`, `_ZN4game12HasLanguagesEv`, `_ZN4game8HudShownEv`).

Verificação em `~/workspace/darkwatch-android/build/verify/` (`.so` extraídos,
`/tmp/nm-main.txt`, `/tmp/def-*.txt`, `/tmp/undef-main.txt`).

## 1. Integração (pendências do `hooks-port.md`) — feita

- `android/native/main.cpp`: inclui `common/controls.h` +
  `common/darkwatch_host_input.h`; `kAspects[]` (`auto, 16:9, 4:3, 21:9, 32:9,
  16:10`); `Table()` grava `aspect_ratio` (string, formato do SDK),
  `msaa_samples`, `ambient_occlusion`, `brightness` (de `brightness_percent`);
  `Load()` lê os quatro de volta (aspect por match de string, brightness
  clamp 50–150, AO por `is_boolean()`) — espelhando
  `sdk/runtime/app/settings.cpp:73-84,101-110`. `#include <optional>` p/ `std::nullopt`.
- `Dispatch()`: após o switch, `if (darkwatch::ControlsSdlEvent(e)) return;`
  e depois `input::OnSdlEvent(e);` antes de `touch::OnEvent(e)`. **Desvio
  deliberado da sugestão do relatório (intake primeiro): capture-first** — a
  captura tem que consumir a tecla para ela não chegar também ao jogo;
  documentado em comentário no código. Eventos de sensor retornam antes;
  focus/gamepad passam (ControlsSdlEvent retorna false p/ eles).
- `android/native/audio.cpp`: `#include "audio/audio.h"`; `StartOutput()` chama
  `SetOutputChannels()` com o nº real de canais do dispositivo lido via
  `SDL_GetAudioStreamFormat(g_stream, nullptr, &obtained)` (fallback 2) + log.
  (SetOutputChannels mapeia tudo que não é 6/8 p/ 2.)

## 2. Fixes de build desta sessão (diagnosticados no LOG INTEIRO)

Builds 1–10 falharam; cada erro foi lido no log completo antes do fix. Os
versionCodes das tentativas sem APK: 1794762206, 1794762516, 1794762836,
1794762966, 1794763094, 1794763151, 1794763258, 1794763320, 1794763387 (morta
pelo restart do runtime), 1794763656 (build10, link), 1794764782 (build11,
Java).

1. **CMakeLists.txt:86** — `file(SHA256)` falhava em 4 headers
   (`render_shaders.h`, `shader_preparation*.h`): vivem em `src/common/`,
   não `src/game/` (o xbexbe mantém os 6 arquivos de game em `src/common/`;
   o Android dividiu .cpp→`src/game/`, .h→`src/common/`). Fix: 4 caminhos
   em `SHADER_PREPARATION_INPUTS` → `${GAME}/common/...` + comentário.
2. **`sdk/runtime/gpu/gtao.cpp`** — `gtao.h:9` inclui `<d3d12.h>` (só Windows).
   O comentário do CMakeLists já dizia que gtao.cpp era excluído, mas o regex
   só tinha `d3d12|render_thread`. Fix: regex →
   `/gpu/(d3d12|render_thread|gtao)\.cpp$`. Segunda metade:
   `darkwatch_gpu_shaders.cpp` chamava `Gtao::ShaderSources()` via
   `gpu/gtao.h`. Fix: removido o include e replicado `Gtao::ShaderSources()`
   verbatim como `GtaoShaderSources()` (mesmas strings `kDeclarations`/
   `kConstants`/`kCrop`/`kPrefilter`/`kMain`/`kDenoise`/`kComposite` de
   `gtao.cpp:290-305` + mesmos `#include "gpu/xegtao/types.inl"` /
   `core.inl`), retornando `std::array<BackendShaderSource, 7>`. Zero
   referências a `Gtao` restantes em `src/`/`native/`. GTAO segue só-carimbo
   (o backend Vulkan nunca o executa — mesmo status do AmbientOcclusion no-op).
3. **`src/common/menu.cpp:28`** — `#include "game/weapons.h"`: o arquivo não
   existe em lugar nenhum (nem no xbexbe). `menu.cpp` é resto do Black
   (TODO-DARKWATCH); `DrawWeapons()` usava `weapons::Current/Give/FillAmmo/
   FillMedkits`, APIs só do Black. O Darkwatch não tem essa API (armas são
   cycling/seleção: `DarkwatchWeaponCycleAction`/
   `DarkwatchQueueWeaponSelection` em `carry_all_weapons.h`). Fix: removido
   o include, apagado `DrawWeapons()` (com comentário), removidos o call site
   e a dica da página de cheats. Toggles de cheat mantidos — todos são campos
   reais de `game::Options` (`options.h`).
4. **`sdk/runtime/gpu/ext.h`** (interface de extensão D3D12) — incluído por
   `gameplay_textures.h`, `hd_ui.cpp`, `prompts.cpp`; falha em `<d3d12.h>`.
   O relatório de mapeamento (linha 317) já dizia ext.h N/A no host Vulkan.
   O backend Vulkan não tem mecanismo `gpu::Extension`/`Target`/`Context`;
   só `hd_ui.cpp` (`class HdUi final: public gpu::Extension`) usa, e só p/
   `Shaders()`/`TextureRevision()`/`ReplaceTexture()` (portáveis).
   `gpu::TextureReplacement` é usado portavelmente por gameplay_textures/
   spectral_hand_textures/prompts/character_preview. `gpu::ShaderHooks` +
   `g_shader_hooks` vivem no portável `gpu/shaders.h` e SÃO usados (setado
   direto em `game_info.cpp:74`, `InitDirectMouse`). Fix: criado o shim
   **Android `android/src/gpu/ext.h`** (sombreia o header do SDK porque
   `src/` precede `sdk/runtime/` no `target_include_directories`):
   `TextureReplacement` verbatim, `Extension` mínimo só com os três virtuais
   portáveis + `g_extension`/`SetExtension` (semântica do SDK, também seta
   `g_shader_hooks`). Documentado no shim: o HdUi continua abrindo/verificando
   `hd-ui.pack` e se registrando, mas o backend Vulkan nunca chama
   `ReplaceTexture` — **a troca de texturas do HD UI é INERTE no Android até
   o renderer ganhar um hook de extensão**. Nenhum comportamento fingido.
5. **`src/game/controls.cpp`** — "member access into incomplete type 'const
   SDL_Event'": `union SDL_Event;` em `controls.h:41` estava DENTRO de
   `namespace darkwatch`, declarando outro tipo (`darkwatch::SDL_Event`).
   Fix: forward declaration movida p/ escopo global (antes de reabrir
   `namespace darkwatch`), com comentário. `darkwatch_host_input.h` e
   `native/host.h` já declaravam no escopo global (correto).
6. **`src/game/shader_preparation.cpp:303`** — `std::jthread` indisponível:
   `_LIBCPP_AVAILABILITY_SYNC` exige API 34; o build mira android-29. Fix:
   `std::vector<std::thread>` fora do try, `join()` explícito nas duas saídas
   (retorno de sucesso e catch), com comentário. Nenhum stop token era usado.
7. **`src/audio/output.h` vs `sdk/runtime/audio/audio.h`** — ambos definiam
   `audio::kRate = 48000` → redefinição em `native/audio.cpp` (meu include
   de audio.h) e `src/sound/mixer.cpp`. Fix: removido `kRate` do host
   `src/audio/output.h`, que agora faz `#include "audio/audio.h"` (header
   do SDK canônico, mesmo valor 48000, sem ciclo). A redeclaração idêntica
   de `StartOutput` nos dois headers é legal e não foi tocada.
8. **`native/main.cpp`** (pré-existente, não da minha integração) — `void
   Save()` vs `bool Save()` do SDK `app.h:39` ("functions that differ only in
   their return type cannot be overloaded"); os chamadores (`graphics.cpp`,
   `versus_menu.cpp`, `coop_characters.cpp`) usam como bool. Fix: `bool
   Save()` retornando `bool(f)`. E `BLACK_COMMIT` não declarado (o CMakeLists
   gera `build_info.h` com `DARKWATCH_COMMIT "b3854ce"`); fix: o `LOGR` usa
   `DARKWATCH_COMMIT`.

### Bloqueio do link (build10) — 4 símbolos indefinidos, resolvido

Os quatro eram declarados em `android/src/common/options.h` (header do Black
mantido como estrutura, TODO-DARKWATCH) **sem definição em lugar nenhum** —
verificado por grep em todo o `xbexbe/src/` e `android/src/`:

- `game::Opt()`, `game::HudShown()`, `game::BootLanguage()`,
  `game::LanguageAvailable(const std::string&)`.

Investigação: os 78 .cpp do xbexbe estão todos no Android (diff das listas:
zero faltando; 11 arquivos a mais no Android são glue do host). O build
Windows nunca precisou deles — não tem arquivos do host Black. No Android,
os únicos usuários são arquivos herdados do Black: `menu.cpp`,
`translations.cpp`, `native/touch.cpp`, `native/vulkan.cpp` — nenhum hook
Darkwatch (`src/game/*.cpp`) usa `game::Opt()`.

Fix: criado **`android/src/common/darkwatch_game_options.cpp`** (novo arquivo
de glue, mesmo padrão dos outros `darkwatch_*`), definindo os cinco (o quinto,
`HasLanguages()`, declarado mas nunca chamado — definido por completude):

- `Opt()`: uma instância `Options` estática, forma do Black. O renderer lê
  `fog/bloom/screen_filter/anti_aliasing/hdr` ao vivo, o touch lê
  `walk_speed/keys`, o painel lê `audio_output/dynamic_resolution` — os
  toggles do painel aplicam na hora. **Mas nada persiste esses campos**:
  `kGame.options` está vazio e `kGame.load/save` nunca os tocam — restart
  volta tudo p/ os defaults de `Options{}`. Persistir é follow-up, não stub
  silencioso. Os toggles de cheat do painel escrevem em `Opt()` mas nenhum
  hook Darkwatch os lê — **cheats do painel são mortos na v1** (mesmo status
  "estrutura mantida" do menu).
- `BootLanguage()`: travado de `Opt().language` na primeira chamada, forma
  do Black. Nada carrega `o.language` do toml neste build, então trava
  `"int"` (inglês) salvo se o painel mudar antes.
- `LanguageAvailable(code)`: pertinência a `game::kLanguages`. O Black
  checava catálogos no disco; aqui as traduções do painel são **compiladas**
  (`translations.cpp` `kEntries` traz fra/deu/ita/esp/ind, com fallback p/
  inglês por entrada), então todo código de `kLanguages` está disponível.
  Isso é só o idioma do **painel** — nada a ver com `darkwatch::language`
  (tradução do texto do jogo, que carrega
  `language/<code>/language_text.bin` do disco sob seu próprio setting).
- `HudShown()`: `true`. O Black media o último draw do HUD (250 ms); os
  hooks Darkwatch não têm esse sinal (`graphics_hud.cpp` não tem timestamp
  de draw) e ligá-lo seria instrumentação nova, não fix de build. Precedente:
  ShaolinMonks-Android retorna `true`. Efeito: botões touch aparecem sempre
  que o jogo não está num menu.

### Build11 — erro Java (1 linha)

`TouchLayout.java:226: error: cannot find symbol: class List` — faltava
`import java.util.List;` no launcher. Fix: import adicionado. Build12 passou.

## Ambiente (reprodutibilidade)

- Proxy-forward relançado após restart do runtime; vivo em 127.0.0.1:8888.
- CA de egresso rodou no restart (~17:23): `17:BB:3E:81:…:E4:46`, importado
  como `hatch-egress-live-2`. Truststore do Gradle
  `/home/hatch/gradle-truststore-cacerts`: 123 entradas (inclui o CA vivo);
  `/etc/ssl/certs/java/cacerts`: 122.
- JDK do sistema sumiu no restart; o "os-intent replay" a restaurou, mas as
  builds usaram o fallback Temurin `~/jdk-dl/jdk-17.0.20.1+1`
  (`JAVA_HOME=/home/hatch/jdk-dl/jdk-17.0.20.1+1`).
- O wrapper do Gradle precisou de proxy explícito (o `gradle.properties` só
  vale depois do Gradle iniciar): `GRADLE_OPTS='-Dhttps.proxyHost=127.0.0.1
  -Dhttps.proxyPort=8888 -Dhttp.proxyHost=127.0.0.1 -Dhttp.proxyPort=8888
  -Djavax.net.ssl.trustStore=/home/hatch/gradle-truststore-cacerts
  -Djavax.net.ssl.trustStorePassword=changeit'`, mais
  `JAVA_TOOL_OPTIONS='-Djava.net.preferIPv4Stack=true'` e o bin do NDK
  (`ndk/28.2.13676358/toolchains/llvm/prebuilt/linux-x86_64/bin`) no PATH.
  Comando: `./gradlew assembleRelease -PversionCode=$(date +%s) -PversionName=1.0`.
- `gradlew` não era executável (`chmod +x`); `third_party/SDL` estava vazio
  (o task `fetchSDL` clonou SDL release-3.4.16); CMake FetchContent baixou
  glslang 16.0.0, tomlplusplus v3.4.0, imgui v1.91.0 no primeiro configure.

## Riscos conhecidos / áreas não testadas

- **Nada foi testado no aparelho.** Próximo passo: instalar no S23 (com o
  data pack importado pelo launcher) e no S20+ (Mali). Sem isso, nada sobre
  boot, render, áudio ou input está provado.
- **Poderes e pulo sem botão touch próprio** — slot de granada provisório
  (herdado do relatório do launcher-touch); o painel de poderes do Darkwatch
  ainda não tem mapeamento touch dedicado.
- **Cheats do painel mortos** (ver §2, `Opt()`): os toggles escrevem em
  `game::Options` mas nenhum hook lê — o painel mostra, o jogo ignora.
- **Opções do painel não persistem** entre restarts (ver §2, `Opt()`).
- **HD UI inerte** no Android (ver §2, item 4): `hd-ui.pack` é aberto e
  verificado, mas `ReplaceTexture` nunca é chamado pelo backend Vulkan.
- **GTAO no-op** (ver §2, item 2): shaders replicados p/ o catálogo, nunca
  executados pelo backend Vulkan — mesmo status do AmbientOcclusion.
- **Idioma do painel**: trava em inglês no boot; a linha LANGUAGE oferece
  fra/deu/ita/esp/ind (compilados), com `(RESTART)` ao trocar — não confundir
  com a tradução PT-BR do texto do jogo (`darkwatch::language`, separada).
- **`HudShown()` = true** (ver §2): botões touch visíveis fora de menus,
  inclusive durante cinemáticas — cosmético.
- O `app-release.apk` sem sufixo está assinado com a chave debug padrão —
  **nunca entregar esse arquivo**; o entregável é o `-signed.apk`.

## Arquivos alterados/criados nesta sessão

- Criados: `android/src/common/darkwatch_game_options.cpp`,
  `android/src/gpu/ext.h` (shim).
- Editados: `android/native/main.cpp`, `android/native/audio.cpp`,
  `android/CMakeLists.txt`, `android/src/game/darkwatch_gpu_shaders.cpp`,
  `android/src/common/menu.cpp`, `android/src/common/controls.h`,
  `android/src/game/shader_preparation.cpp`, `android/src/audio/output.h`,
  `android/app/src/main/java/com/cowkillers/darkwatch/TouchLayout.java`.
- Logs: `/tmp/darkwatch-v1-build.log`, `build2` … `build12` (build12 = sucesso).
