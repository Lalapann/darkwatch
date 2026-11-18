# Darkwatch-Android v6 — log com flush + CHOOSE CHARACTER

Data: 15/11/2026 ~01:41 -03 (build), versionName 1.5, versionCode 1794793236.
APK: `android/app/build/outputs/apk/release/app-release-signed.apk` (53.016.338 B).

## 1. Correção: o log NÃO era "exportado cedo demais"

Conclusão minha nas análises dos logs 29/30/31 estava **errada**. O que o código
prova (`third_party/XboxXBERecomp/runtime/core/log.cpp`):

- `Write()` só dá `fflush` por linha quando `lv >= Warn` **ou**
  `SessionEnabled()` é verdadeiro. Linhas INFO vão para o buffer do stdio.
- `SessionEnabled()` (`runtime/core/log.h`) lê a env `XBE_SESSION_LOG == "1"`
  (com cache estático na primeira chamada). No Android ela nunca está setada.
- `logx::Flush()` só roda em `SDL_EVENT_QUIT`/`SDL_EVENT_TERMINATING`
  (`native/main.cpp:328-331`, saída limpa) ou quando o buffer enche.
- Fechar o jogo deslizando para fora (kill) **perde tudo depois do boot** —
  por isso os logs 29/30/31 terminam todos aos ~0,7 s mesmo com sessões
  longas (os prints da run 31 provam a sessão longa). O log_27 tem 77 s
  porque aquela sessão saiu limpa.

Detalhe: `kVerbose` é verdadeiro nesta build (nem `NDEBUG` nem `XBE_RELEASE`
definidos), por isso os logs são numerados (`darkwatch_xbe_030.log`) e as
linhas INFO são escritas — só não são descarregadas.

## 2. Fix do flush (pequeno, mecanismo provado)

`native/main.cpp`, antes do `logx::Init` (linha 376):

```cpp
setenv("XBE_SESSION_LOG", "1", 1);
```

+ `#include <cstdlib>`. O setenv tem que vir antes do Init porque
`SessionEnabled()` faz cache na primeira chamada (e o `Init` já a chama).
Nada no `log.cpp` do SDK foi editado.

Efeitos colaterais do modo sessão (todos intencionais, provados no código):

- **Flush por linha**: o próximo log contém linhas depois de 0,7 s mesmo com
  kill (ex.: `movie: quad submitted`, `input: touch guest_port=`).
- **Nome do arquivo muda**: `darkwatch_xbe-session_NNN.log` (antes
  `darkwatch_xbe_NNN.log`), numeração recomeça em 001 para o novo prefixo.
  A pasta é a mesma (`files/logs/`).
- **Formato da linha muda**: `[  12.345] [info] [t1234] msg` (antes
  `[  12.345] msg`). Os diagnósticos continuam encontráveis por substring.

## 3. CHOOSE CHARACTER — diagnóstico provado no código

A tela **não é um menu nativo do jogo — é uma página host em ImGui**.
`DarkwatchCharactersOpen` (`src/game/graphics.cpp:1160-1164`) abre a página;
o guest fica parado no menu principal por trás do overlay.

O que a tela exige (verificado):

- **PREVIOUS / NEXT** (`graphics.cpp:1137-1144`): mudam `g_character_draft`.
  São `ImGui::Button` navegáveis; o foco existe (PREVIOUS vermelho no print 3
  = `IsItemFocused()` em `MenuButton`, `graphics.cpp:458-460`).
- **CONTINUE** (`graphics.cpp:1152`): `MenuButton("CONTINUE")` seta
  `g_character_choice`; o consumo em `DarkwatchGraphicsPad`
  (`graphics.cpp:1242-1256`) chama `ContinueSinglePlayer`
  (`desktop_quit.cpp:122-146`) e, se voltar não-zero, fecha a página e abre
  a seleção de capítulo. Se falhar: `g_character_choice = -2` e a mensagem
  `"Could not open chapter selection. Try again."`.
- **BACK** (`graphics.cpp:1155-1156`): `MenuButton("BACK") || Escape ||
  GamepadBack() || RightClick` → `Close()` — volta ao **menu principal do
  guest**, não ao PROFILES.
- **Não há gate do jogo aqui** (nada como `sub_001E987A` ou `kPressStart`):
  enquanto a página host está no ar, o Pad do guest é zerado
  (`graphics.cpp:1353-1357`). `g_character_ready` (`graphics.cpp:1113-1116`)
  libera os botões assim que o usuário solta tudo — descartado como bloqueio.

### O defeito: corrida da flag HasGamepad (provado)

1. Touch → Pad: `touch::Apply` escreve D-pad nos bits 0–3 e Enter
   (`kAnalogA`) em `analog[0]`.
2. `DarkwatchGraphicsPad` publica `g_pad`: `keys = (pad.buttons & 15) |
   (analog[0]>30 ? 16:0) | (analog[1]>30 ? 32:0)` (`graphics.cpp:1342`).
3. `PadNavigation` (`graphics.cpp:521-544`) traduz `g_pad` em
   `io.AddKeyEvent(GamepadDpad*, GamepadFaceDown, GamepadFaceRight)` e seta
   `io.BackendFlags |= HasGamepad` (linha 543).
4. **A ordem do frame** (`VulkanBackend::RenderUi`, `native/vulkan.cpp:3320-3322`)
   é `ui::NewFrame()` → `ImGui::NewFrame()` → `app::kGame.ui()` (onde roda o
   `PadNavigation`). O `PadNavigation` enfileira as teclas **depois** que o
   `NewFrame` já as consumiu.
5. E `ui::NewFrame` (`native/ui.cpp:127-134`) faz
   `io.BackendFlags &= ~HasGamepad;` e retorna cedo quando não há gamepad SDL
   — no celular só com touch, a flag é limpa **todo frame, antes do NewFrame**.
6. O ImGui só aceita navegação por gamepad quando
   `nav_gamepad_active = (ConfigFlags & NavEnableGamepad) &&
   (BackendFlags & HasGamepad)` (`imgui.cpp:9236`, `12271`) — isso barra
   mover o foco, ativar com FaceDown e até `io.NavActive`.
   `NavEnableGamepad` **está** ligado (`native/main.cpp:323`); faltava só a
   `HasGamepad`, falsa exatamente quando o ImGui lê as teclas e verdadeira
   exatamente quando ninguém as lê.

Consequência: com touch apenas, D-pad nunca move o foco e Enter/A nunca ativa
o botão focado — em **todas** as páginas host ImGui (Characters, Pause, Quit,
Graphics, Áudio, Controles), não só nesta. Com controle físico (gamepad SDL),
`ui::NewFrame` seta a flag e tudo funciona — é por isso que as telas nativas
(título, PROFILES) funcionam por toque e esta não: nelas o **guest** lê o Pad
direto; aqui quem lê é o ImGui.

O toque direto no CONTINUE também não é alternativa: `touch::OnEvent`
reivindica todo `FINGER_DOWN` (`touch.cpp:1140-1148`), `ui::OnEvent` nunca
roda para o dedo, e a emulação toque→mouse do SDL está desligada
(`main.cpp:370-371`). O tap-para-clicar (`touch.cpp:1046-1052`) alimenta
`input::Cursor()`, que **não tem nenhum chamador** (código morto). START é
irrelevante aqui: o bit 4 fica fora da máscara `(pad.buttons & 15)`.

Exceção provável: **BACK deve funcionar** — `GamepadBack()`
(`graphics.cpp:546-548`) usa `IsKeyPressed(GamepadFaceRight)` puro, que não é
barrado por `nav_gamepad_active`. O usuário provavelmente consegue **voltar**
ao menu principal, mas não consegue **avançar** — exatamente o relato dele.

### Fix: 1 linha (`native/ui.cpp`)

Removida a linha 128:

```cpp
io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
```

É o único lugar que limpa a flag (só `ui.cpp:128` limpa; `ui.cpp:134` e
`graphics.cpp:543` setam). No frame N, `PadNavigation` seta a flag e enfileira
as teclas; no frame N+1, `ui::NewFrame` deixa a flag como está (retorno cedo,
sem gamepad SDL) e `ImGui::NewFrame` consome as teclas com
`nav_gamepad_active=true` → D-pad move o foco, FaceDown ativa o botão focado.
Risco: a flag fica setada mesmo sem controle físico — inofensivo, porque a
navegação só reage a teclas de gamepad efetivamente enfileiradas; sem input,
nada se move. Nenhum botão novo no `kButtons` — nenhum input faltava; o que
faltava era a flag.

### "Preview unavailable" (secundário, sem fix aqui)

`preview::Draw` (`src/game/character_preview.cpp`) retorna `false` quando o
estado não está pronto — o preview é uma malha pré-extraída desenhada por
software a partir de `character-previews.pack`. O pack não carregou / não
finalizou no atlas. Não tem relação com o travamento do input.

## 4. Build v6 — verificação (feita por mim)

- Gradle `assembleRelease`, NDK 28.2.13676358, `BUILD SUCCESSFUL in 1m 2s`
  (com `./gradlew --stop` antes). Objetos `main.cpp.o` e `ui.cpp.o`
  rebuildados às 01:41, após as edições.
- APK `app-release-signed.apk`: **53.016.338 bytes**, package
  `com.cowkillers.darkwatch`, versionName `1.5`, **versionCode 1794793236**.
  O Gradle assinou o `app-release.apk` direto com a chave do projeto; o
  `-signed` é cópia byte-idêntica (mesmo SHA-256
  `55ad930d…`), feita após verificar a assinatura.
- `apksigner verify` exit 0, cert SHA-256
  `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8`
  (chave do MvC2).
- Ship gate **PASS**: `llvm-nm -D` no `libmain.so`: 509 indefinidos (v5: 508;
  o novo é `setenv@LIBC`, sistema), **zero com prefixo de projeto**.
- Prova no artefato (strings no `libmain.so`): `XBE_SESSION_LOG` ×2,
  `movie: bind` ×2, `movie: guest upload` ×1, `movie: target upload` ×1,
  `input: touch guest_port=` ×1, `HRTF spatial table installed` ×1,
  `movie: quad submitted` ×1. Diagnósticos da v4 e da v5 intactos.
- Arquivos tocados: só `android/native/main.cpp` (setenv + include) e
  `android/native/ui.cpp` (remoção da linha 128). Nenhum toque no vídeo
  (v4.1 aguarda o log que esta v6 vai produzir).

## 5. O que testar no S23

1. **CHOOSE CHARACTER:** D-pad tem que mover o foco vermelho
   PREVIOUS → NEXT → CONTINUE → BACK; Enter ativa o botão focado.
   CONTINUE → seleção de capítulo. BACK → menu principal do guest.
   (Se o CONTINUE for ativado e aparecer
   `"Could not open chapter selection. Try again."`, o próximo gate é o
   `ContinueSinglePlayer` — só se avalia depois que o botão voltar a ser
   ativável.)
2. **Log:** o arquivo agora é `darkwatch_xbe-session_NNN.log` na pasta
   `files/logs/`, com linhas depois de 0,7 s mesmo se o jogo for fechado
   deslizando para fora. Mandar esse arquivo após jogar pelo intro + menu:
   ele decide o vídeo (v4.1) — `movie: bind` / `movie: guest upload` /
   `movie: target upload` — e prova o input na CHOOSE CHARACTER
   (`input: touch guest_port=0 connected=1 buttons=...`).
3. As páginas host (Pause, Quit, Graphics, Áudio, Controles) também devem
   responder ao D-pad/Enter agora — mesmo fix.
