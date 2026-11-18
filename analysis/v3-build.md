# Darkwatch-Android v3 — build

- **Data:** 16/11/2026 ~00:11 -03
- **Escopo:** menu touch (fix `SetMenu`), diagnóstico HRTF na 1ª voz processada, FPS on por
  padrão + migração, log do quad do filme. Nenhuma outra mudança.

## 1. Correção feita numa edição (1 linha, include faltando)

A build 2 falhou com **um único erro** no log inteiro (82 linhas lidas):

```
src/game/native_menu.cpp:466:12: error: no type named 'SetMenu' in namespace 'input'
```

Diagnóstico: o símbolo **existe** — a intenção da edição estava certa, só faltava a
declaração visível na TU:

- `input::SetMenu(bool)` é declarado em `src/common/mouse_keyboard.h:46`
  ("game thread, each tick: a menu page is up") e definido em
  `native/touch.cpp:379` (`void SetMenu(bool menu) { g_menu = menu; }`), onde alimenta
  `input::g_menu` (`native/touch.cpp:51`), lido por `InMenus()` (`touch.cpp:742`), que
  decide os botões `When::Menus` (`ButtonShown`, `touch.cpp:750-751`). Antes desta v3
  ninguém chamava `SetMenu` — `g_menu` ficava falso para sempre.
- `native_menu.cpp` incluía `core/input.h` (que declara `SetMenuMode`, outro flag:
  `g_menu_mode`, roteamento de input — já acionado por `app::SetMenuPointer`, que chama
  `SetMenuMode`), mas não `common/mouse_keyboard.h`.
- **Correção mínima:** adicionado `#include "common/mouse_keyboard.h"` após
  `#include "common/menu_cursor.h"` em `native_menu.cpp:10`, preservando CRLF
  (469 linhas CRLF). Nenhuma outra edição foi tocada. As demais 6 edições compilaram
  na 1ª tentativa (graphics_cinematic.cpp e graphics_view.cpp passaram no build 2).

## 2. Incidentes de infra (não relacionados às edições)

- **Proxy morto no restart:** relançado (`proxy-forward.py`, vivo em 127.0.0.1:8888).
- **CA de egresso rodou de novo:** o CA vivo (`C0:9E:50:CE…`, `/etc/ssl/certs/hatch-egress-ca.pem`)
  não estava no truststore do Gradle (aliases live/live-2/live-3 eram CAs antigos).
  Importado como `hatch-egress-live-4` → truststore com 125 entradas.
- **`/etc/ssl/certs/java/cacerts` zerado:** reconstruído do bundle (121 certs) + CA vivo → 122 entradas.
- **Build 1 falhou:** `SDK location not found` — sem `ANDROID_HOME` no env e sem
  `local.properties` no projeto. Retentado com
  `ANDROID_HOME=/home/hatch/Android/Sdk` (a v2 não documentou essa var).
- Nenhum daemon Gradle ocioso travando lock desta vez; nenhum problema de JDK
  (Temurin 17 `~/jdk-dl/jdk-17.0.20.1+1`, igual à v2).

## 3. Build v3

- **Comando:** `./gradlew assembleRelease -PversionCode=1794787851 -PversionName=1.2`,
  NDK `28.2.13676358`, `BUILD SUCCESSFUL in 54s` (18 tasks executadas, 31 up-to-date).
- **versionCode:** `1794787851` (timestamp Unix novo), **versionName:** `1.2`.
- **APK:** `android/app/build/outputs/apk/release/app-release-signed.apk` — **53.020.285 bytes**.
- **Assinatura:** `apksigner verify` exit 0, certificado SHA-256
  `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` — chave do MvC2
  (`F2:86:3C:0F…`). ⚠️ O `app-release.apk` sem sufixo (53.015.138 bytes) segue assinado
  com o debug keystore padrão — **nunca entregar esse arquivo**.
- **Badging:** package `com.cowkillers.darkwatch`, versionCode `1794787851`,
  versionName `1.2`, minSdk 29, targetSdk 34.
- **Ship gate — PASS:** `llvm-nm -D` no `libmain.so` extraído do APK assinado:
  508 indefinidos, **zero com prefixo de projeto** (fps60_, settings_, rt_, larecomp,
  adrenotools, Java_, hook_, Darkwatch, game::).
- **Prova dos fixes no artefato (1 ocorrência de cada no `libmain.so`):**
  - `HRTF spatial table installed` — diagnóstico do mixer linkado;
  - `movie: quad submitted` — log do quad do filme linkado;
  - `%.0f FPS` — formato do FpsCounter linkado.

## 4. O que observar no próximo log do S23

1. Linha `dsound: HRTF spatial table installed: [0x3C62D4]=...` na 1ª voz processada
   (a v2 provou o fix pelo comportamento, mas a linha nunca apareceu — agora o log
   está no `WarnVoiceProcessing`, que roda a cada voz).
2. Botões de menu touch (D-pad/Enter/Back) aparecendo nas telas de menu — o
   `input::SetMenu(menu)` agora alimenta `g_menu` a cada frame.
3. Contador de FPS visível por padrão (sem precisar ligar no painel).
4. Linha `movie: quad submitted %ux%u fullscreen=%d` quando o filme introdutório
   for submetido (se o jogo chegar a submeter o quad).

## 5. Fix do menu — o que era e por quê (provas)

- **Causa provada:** `DarkwatchMenuUi` (`src/game/native_menu.cpp:451-460`) calcula
  `bool menu` a cada frame e chama `app::SetMenuPointer(host || menu)`, mas NUNCA
  chamava `input::SetMenu(menu)`; zero chamadores de `SetMenu(` na árvore inteira.
  `g_menu` (`native/touch.cpp:51`, nasce `false`) ficava falso para sempre, e
  D-pad/Enter/Back — todos `When::Menus` (`touch.cpp:546-556`) — só aparecem quando
  `InMenus()` (`touch.cpp:742`, lê `g_menu`) é verdadeiro (`ButtonShown`,
  `touch.cpp:750-751`). As telas de menu renderizavam, mas os controles nunca
  apareciam.
- **Fix:** 1 linha, `input::SetMenu(menu);` junto ao `SetMenuPointer`, + o include
  que faltava (§1).
- **Decisão `host`:** só `menu`, não `host`. `host` = os painéis ImGui do próprio host
  (configurações de gráficos `DarkwatchGraphicsVisible`, versus
  `DarkwatchVersusVisible`) — o jogo não está num menu ali, então nenhum botão de
  menu do jogo deve aparecer; é o equivalente ao `IsMenuPage` do Black. O ponteiro
  do mouse nesses painéis já era ligado pelo `SetMenuPointer`.

## 6. Investigação do vídeo de introdução — conclusão

- **Os filmes NÃO são Bink.** São CRI Sofdec (`.sfd`): `movies/intro.sfd`,
  `movies/mainmenu.sfd`, `movies/m01s1.sfd` etc. (lista em
  `src/game/graphics_cinematic.cpp`, `AuthoredMovieBars`). O `BinkDoFrame = 0` no
  `game.toml` é irrelevante — o jogo não referencia Bink em lugar nenhum (zero
  ocorrências no código gerado). Não há decoder a construir.
- **O decoder já existe e é o código do próprio XBE.** As seções PSFD (biblioteca
  Sofdec) estão no XBE e foram recompiladas; os hooks CRI (`DarkwatchCriCreate` /
  `DarkwatchCriDestroy`, `game.toml:487-494`) só adicionam trava de lifetime e
  chamam as funções originais (`cri_lifetime.cpp`). O patch do PC não toca filmes.
- **O port de PC toca os filmes.** Prova: o hook `DarkwatchFitMovie`
  (`game.toml:430-433`, "Complete movie quad before submission; original
  bytes/draw: issue35-cutscene-aspect-20261029") existe porque as cutscenes
  renderizam no PC e precisaram de correção de aspecto. O mesmo código guest roda
  no Android.
- **`skip_intros` não é a causa:** a chave nem aparece no dump de settings do log_27
  (default `false`, no launcher e no `options.h:17`) — o intro deveria tentar tocar.
- **O que a v3 faz:** nada de decoder — só o log diagnóstico (§4.4). Ele distingue
  os dois cenários no próximo teste no S23:
  - Se a linha `movie: quad submitted 640x480 fullscreen=1` aparecer, o player
    roda e submete o quad — o problema é renderização (textura do filme preta no
    backend Vulkan). Custo do fix real: médio — diagnosticar o caminho de upload
    da textura do filme e corrigir.
  - Se a linha nunca aparecer, o player nem começa (caminho de startup CRI).
    Custo maior — investigar o startup do player.
  - **Recomendação:** aguardar o log da v3 antes de buildar qualquer coisa no vídeo.

## 7. START na tela de perfil — gap aberto (não inventado)

- **Não foi possível provar no código que a tela de criar perfil exige START.**
  Evidência a favor de D-pad + A bastarem: o widget de teclado on-screen do jogo
  (`kKeyboard`, `native_menu.cpp:395-404`) navega com D-pad/ponteiro e seleciona
  letras com click/A (`ctx.eax |= 0x10`); os cliques de menu cobrem confirmar via
  A (ação 4, `1u << action`); o Black, que é o espelho, também NÃO tem botão START
  nos menus. E o caminho do teclado Android (`SetTextEntry`/`g_text`) tem ZERO
  chamadores na árvore inteira — o modo texto nunca ativa, ou seja, a digitação é
  pelo teclado on-screen do jogo, não pelo IME.
- **O que falta provar:** se a tela de perfil tem uma linha DONE/OK confirmável com
  A, ou se a confirmação é o bit START. Isso é UI do guest e não foi verificado.
- **NÃO implementado nesta v3** (não inventar UI sem prova). Desenho pronto caso o
  teste mostre que precisa: uma entrada em `kButtons`, antes de `"zoom"` (o zoom
  tem que continuar por último — `kZoomButton`):
  `{"start", "Start", Icon::Pause, kBit + 4, When::Menus}` + um `Place` no índice
  22 em cada um dos 3 presets (ex.: `{0.92f, 0.60f, 0.05f}`). O `Apply()`
  (`touch.cpp:1155`) alimenta os bits do pad direto, então o botão mandaria START
  nos menus sem passar pela lógica `pause_backs` do caminho de teclado. Ressalva
  cosmética: `TouchName(kBit + 4)` passaria a devolver "PAUSE" (primeiro match) —
  só o nome exibido na tela de bindings.

## 8. Linha diagnóstica HRTF — por que a da v2 nunca apareceu (corrigido)

- **Causa raiz:** o jogo NUNCA chama `DirectSoundDoWork` — zero call sites no código
  gerado (só a definição do símbolo, `image_symbols.h:267-268`). O check da v2
  vivia dentro do handler HLE de `DirectSoundDoWork` (`device.cpp:163`), que nunca
  roda — por isso a linha não apareceu no log_23 nem no log_27, embora o trap
  tenha sumido (o fix da v2 foi provado pelo comportamento).
- **Correção:** o mesmo check once foi movido para `WarnVoiceProcessing`
  (`src/sound/mixer.cpp:309`), que comprovadamente roda — o log_27 mostra os
  warnings de voz HRTF a partir de 47 s. Uma voz pedindo processamento HRTF prova
  que o jogo já passou pelo callback espacial em `[0x3C62D4]` (a v1 travava na
  primeira chamada dessas). O check antigo no `DirectSoundDoWork` foi mantido
  (inofensivo, caso algum caminho o chame).

## 9. Contador de FPS — o render já existia

- `FpsCounter(double fps)` (`src/game/graphics.cpp:356-374`) já estava completo e é
  chamado todo frame (`graphics.cpp:1377`, via `DrawUi`); o único gate era
  `view::Snapshot().show_fps`. Nada de overlay novo foi construído.
- **Ligado por padrão:** default `show_fps = true` (`graphics_view.h`) + migração
  em `Load` (`graphics_view.cpp:119-123`): arquivos antigos — escritos com o
  default `false` — viram `true` uma vez (chave `fps_default`); o toggle do painel
  (`graphics.cpp:1646-1647`) continua valendo depois, e `Save` grava
  `fps_default = 1` para a migração não reaplicar. Prova no artefato: strings
  `%.0f FPS` e `fps_default` presentes no `libmain.so` (verificadas pelo
  coordenador).
