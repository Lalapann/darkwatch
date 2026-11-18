# Darkwatch v17 — build (FPS maior + editor HUD + CHOOSE CHARACTER mobile)

- **versionName 2.5, versionCode 1794832802** (timestamp Unix, gerado na hora do build)
- **APK:** `android/app/build/outputs/apk/release/app-release-signed.apk` — **53.036.669 bytes**, SHA-256 `f975780bd84445ce627b3e09df9f58277fc1032a59b3728f258905d98070d140`
- Cópia de verificação byte-idêntica em `build/verify/v17/app-release-signed.apk`
- Build: `BUILD SUCCESSFUL in 1m 11s` (Gradle 8.7, AGP 8.5.2). Instala por cima da v16, sem desinstalação limpa.

## 1. FPS maior (1 constante)

- `android/src/game/graphics.cpp:367`, `FpsCounter`: `const float height = 20 * scale` → `28 * scale` (~40% maior; no S23, ~30 px → ~42 px de altura). Só a constante; posição, cores e resto da função intocados.

## 2. Editor de HUD — a entrada não existia; o editor já existia

**Verificação (o plano supunha que faltava um botão; a realidade era pior):**
- A linha existe nos dados: `android/src/common/menu.cpp:294` `{Kind::Value, kTouchEdit, "EDIT CONTROLS POSITION"}`, handler em `:589-593` (`if (step) touch::EditLayout()`).
- Mas é inalcançável: o painel da engrenagem (`DrawPanel`, `menu.cpp:908`) é só CHEATS — `g_page` nasce `kCheatsPage` (`:735`) e nunca é reatribuído; não há abas. `rows::Page(kTouchPage)` existe mas ninguém o seleciona.
- E `ControlsContent` (`graphics.cpp:735`) não renderiza as linhas de `menu.cpp` — é uma página ImGui escrita à mão, sem botão de edição.

**Caminho do editor verificado (sem mudar o editor):** `touch::EditLayout()` (`android/native/touch.cpp:1727`, limpa os dedos, `Recount()`, `OpenEditor()` `:747` põe `g_editing = true`) → editor com drag/barra Reset/−/+/esconder/Cancelar/Concluir → Concluir salva via `CloseEditor(true)` → `SaveLayout()` (`:731`, grava `layout.toml`) → `LoadLayout` na próxima abertura; Cancelar descarta via `CloseEditor(false)` restaurando `g_before` (`:821-830`).

**Mudança feita:**
- `android/src/game/graphics.cpp:807-810` — botão `EDIT CONTROLS POSITION` (300×39) em `ControlsContent`, logo após `CONTROLLER LAYOUT...`, que chama `touch::EditLayout(); Close();`. O `Close()` derruba a página do host (mesmo mecanismo do BACK, via `g_leave` + back sintético ao guest), então o editor desenha sobre o jogo, não sob o painel. Herda o `BeginDisabled(capturing...)` da seção, como o botão vizinho.
- `android/src/game/graphics.cpp:35-38` — forward declaration de `touch::EditLayout()` no padrão que `menu.cpp:49` já usa (nenhum `.cpp` de `src/` inclui `native/host.h`).
- Ressalva: sair para o editor descarta o rascunho não aplicado da página CONTROLS (mesmo comportamento do BACK sem APPLY).
- Prova no artefato: string `EDIT CONTROLS POSITION` ×1 no `libmain.so`.

## 3a. Roteamento do toque — causa raiz provada no código

**A causa:** `Dispatch` (`android/native/main.cpp`): `if (touch::OnEvent(e)) return;` e só depois `ui::OnEvent(e)`. Quando `app::MenuOpen()` é true, `touch::OnEvent` (FINGER_DOWN, `native/touch.cpp` ~:1205) só segura o tap no botão kPanel e o resto cai pro ImGui. Mas a página CHOOSE CHARACTER é uma página do host disparada pelo jogo (`g_characters_owner`, `g_visual` em `src/game/graphics.cpp`) e NÃO marca `app::MenuOpen()` (flag do painel de opções, `src/common/menu.cpp:74` `g_open`, `:1043`, setada em `:1049`) — então o touch engolia todo tap (virava Look/botão) e o ImGui nunca recebia o clique no CONTINUE. O D-pad/Enter funcionava por outro caminho (navegação de gamepad via `PadNavigation`), por isso só o toque falhava. Confirmado ainda: `DarkwatchMenuUi` (`native_menu.cpp:453-467`) exclui deliberadamente as páginas do host de `input::SetMenu` (só menus do jogo marcam `g_menu`).

**O teste usado:** `DarkwatchGraphicsVisible()` (`graphics.cpp:1373`) = `g_visual && !g_leave && !g_configuring`. `g_visual` é atribuído em `DarkwatchGraphicsPad:1300` a partir de `visual` (`:1278`), que cobre **todas** as páginas do host: rota Visual, Audio, Controls, `multiplayer_pause`, `g_characters_owner`, `g_quit_owner`, `coop.owner`. Reforçado pelos sets diretos na abertura: `DarkwatchCharactersOpen:1164`, `DarkwatchDesktopQuitOpen:1171`, `DarkwatchPauseMenuContent:1369`, `PublishCoopSetup:138`. É o mesmo teste que `DarkwatchMenuUi` já usa (`native_menu.cpp:453`).

**Mudança feita:**
- `android/native/touch.cpp:1214` — no `FINGER_DOWN` de `OnEvent`, o guarda passou a ser `if (!g_editing && (app::MenuOpen() || DarkwatchGraphicsVisible() || DarkwatchVersusVisible()))`, com `HitButton` + só `kPanel` passando; o resto retorna `false` e cai no `ui::OnEvent` no `Dispatch`. `MenuOpen()` não foi tocado (é lido em `Active()`, `Apply()`, `Draw()`, `LookActive()`).
- `android/native/touch.cpp:40,42` — forward declarations das duas funções (mesmo padrão de `menu.cpp`).
- Desvio pequeno, com motivo: incluído `DarkwatchVersusVisible()` (`versus_menu.cpp:229`) no teste — é a outra metade exata do teste `host` de `DarkwatchMenuUi:453`, e a página Versus sofria do mesmo bug; sem ela, um tap na Versus continuaria engolido.
- Preservação: tap em botão de toque continua no touch (só `kPanel` passa no guarda; `!g_editing` protege a barra do editor). Detalhe: os botões D-pad/Enter/Back de toque (`When::Menus`) nem são desenhados nas páginas do host (só existem com `g_menu` true), então na prática o `HitButton` ali só alcança a engrenagem (`Always`) e o Pause (`Game`) — nada foi removido. Navegação por D-pad/Enter (fix v6) intacta.

## 3b. CHOOSE CHARACTER single-player como janela mobile

- `android/src/game/graphics.cpp:1122-1172` — só o interior de `CharactersContent` foi reempilhado (janela/moldura intactas; co-op `:1000-1060` e demais páginas intocadas). Preview à esquerda e texto `"Preview unavailable. Verify files in the launcher."` mantidos verbatim; nome do personagem na coluna direita em escala `1.0f` (era `.85f`, encolhe para a coluna); PREVIOUS/NEXT lado a lado com `60 * scale` de altura; CONTINUE em destaque com `64 * scale` na largura da coluna; BACK com `56 * scale` abaixo. BACK segue fora do `BeginDisabled` (Esc/GamepadBack/clique direito preservados) e CONTINUE segue fazendo só `g_character_choice = int(g_character_draft)` → fluxo `ContinueSinglePlayer` → capítulo intacto.
- **Nuance:** o implementador reempilhou o interior com botões de tamanho mobile, mas manteve a janela/moldura fullscreen do painel — não criou uma janela/card centrada separada. O funcional (toque no CONTINUE, item 3a) não depende disso. Se o visual ainda parecer "painel de PC" no teste, a janela separada fica para uma v18.

## Preservado (verificado)

- Fix do vídeo v16 em `android/src/d3d/d3d8.cpp` intacto (BackBufferScale em `ApplyDeviceTargets`, `:387-391`, presente; arquivo não editado).
- Todos os diagnósticos v4–v16, Look v9, jump Y + remap v7, flush de log v6, fix do launcher v12.
- Launcher: nenhum arquivo de `android/app/src/main/` tocado. Hashes no tree iguais aos pré-v11: portrait `2db603cdac4c638abf1186d5445f37718d2e6c6a317d7077853615be4f0a089d`, land `38621818ff170c11eb74f5a5d64e58435f8079bcf0a71d16ca581dd58914e959`, LauncherActivity.java `96083b3d0df46a7278351d38b73d5162708fadca8100a42cee6e2dc0acd6a75a`.
- `config/xbexbe-toolchain.json` modificado no git status é pré-existente (não desta v17). `android/` é untracked no git (não aparece no diff).

## Verificação do APK (feita por mim, no artefato assinado)

| Check | Resultado |
|---|---|
| `apksigner verify --print-certs` | exit 0, cert SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` |
| `aapt2 dump badging` | pacote `com.cowkillers.darkwatch`, versionCode `1794832802`, versionName `2.5` |
| Ship gate (`llvm-nm -D`, caminho completo do NDK) | **509 indefinidos, 0 com prefixo de projeto** |
| Strings de prova no `libmain.so` | `EDIT CONTROLS POSITION` ×1; `movie: vs src begin` ×1, `movie: verts` ×7, `movie: consts` ×1, `movie: vsc` ×4, `movie: vsdef` ×4, `movie: vscwrite` ×1, `movie: dev96C=` ×1, `movie: decoded` ×1, `movie: guest raw` ×1, `movie: draw pipe=` ×1, `movie: present draws=` ×1, `movie: bind` ×2, `movie: guest upload` ×1, `movie: quad submitted` ×1, `HRTF spatial table installed` ×1, `input: touch guest_port=` ×1, `%.0f FPS` ×1, `jump` ×5 |
| Look v9 | `touch::LookActive` e `touch::AddLook` definidos (`T`) no `libmain.so` |
| Manifest (`aapt2 dump xmltree`, APK primeiro) | LauncherActivity `configChanges=0x2274`, DarkwatchActivity `0x2ff4` |

## Incidentes de build (resolvidos, nenhum tocou código)

1. **JDK do sistema sumiu** (`which java` vazio) — usado o Temurin persistente `~/jdk-dl/jdk-17.0.20.1+1/bin` (Java 17.0.20.1).
2. **Quota de disco estourou na 1ª tentativa de assinatura** (`Disk quota exceeded` no `apksigner sign` in-place; `df` mostrava 40 GB livres, quota btrfs zerada). Liberados ~514 MB só de artefato regenerável próprio: `app/build/intermediates/{merged_native_libs, native_symbol_tables, stripped_native_libs}` (cópias derivadas dos .so; objetos do `cxx/` preservados, sem rebuild nativo). Re-assinado com `--out` (evita o move in-place).
3. Proxy-forward OK (127.0.0.1:8888 respondendo, sem relançar); CA de egresso sem rotação (`hatch-egress-live-5`, `9C:94:B5:42…`, 126 entradas); daemon Gradle parado antes do build; `GRADLE_USER_HOME=/home/hatch/.gradle` + `GRADLE_OPTS=-Djava.net.preferIPv4Stack=true` + `ANDROID_HOME`/`ANDROID_SDK_ROOT` exportados.
- versionCode anotado em `~/workspace/darkwatch-android/build-v17-versioncode.txt`.

## Como testar no S23

1. Instalar por cima da v16, sem desinstalação limpa.
2. **FPS maior:** abrir o jogo — o contador no canto superior direito tem que estar visivelmente maior (~40%).
3. **Editor HUD:** abrir a engrenagem → CONTROLS → tocar em `EDIT CONTROLS POSITION`. O editor abre sobre o jogo (arrastar um botão, usar −/+ para tamanho, Concluir). Sair e voltar ao jogo e confirmar que a posição salvou; abrir de novo e Cancelar para confirmar que descarta.
4. **CHOOSE CHARACTER:** ir até a seleção de personagem e tocar em CONTINUE — tem que abrir a seleção de capítulo (o comportamento que o D-pad+Enter já tinha). Testar também PREVIOUS/NEXT por toque.
5. Se a página ainda parecer "painel de PC" demais (moldura fullscreen), avisar — a janela/card centrada separada fica para v18.
