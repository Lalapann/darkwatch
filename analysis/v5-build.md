# Darkwatch-Android — v5: input do menu (D-pad / Enter / START)

## O que o código provou (por que o D-pad/Enter não avançavam)

Duas causas reais, combinadas. Nenhuma delas é "o jogo não vê controle conectado" no sentido da hipótese original — o Pad chega com `connected=true` enquanto o toque dura. O problema é a dinâmica + a falta do START.

### Causa 1 — a porta 0 só existia enquanto o dedo estava na tela (corrida dos 250 ms)

- `touch::Apply` (`native/touch.cpp:1155-1178`) só marca `pad.connected = true` **se algum botão estiver sendo usado naquele instante** (`if (used)`). Entre toques, `connected` volta a `false`.
- O `XInputGetState` do SDK (`third_party/XboxXBERecomp/runtime/xdk/xapi.cpp`) chama `input::Poll(port)` e, se `!p.connected`, devolve **1167 `ERROR_DEVICE_NOT_CONNECTED`** sem escrever nenhum estado.
- A thread `UpdatePorts` do mesmo arquivo amostra `Poll(p, false).connected` a **cada 250 ms** e escreve o bitmask de portas inseridas; o jogo abre e fecha a porta 0 dinamicamente (`sub_001FCD9F` → `sub_001FCCB8` abre / `sub_001FCD0B` fecha, no código gerado) e só polla portas abertas. Um tap curto de ~100 ms tem menos de 50% de chance de ser visto pelo sampler.
- Agravante: o D-pad do touch é pulsado por `DpadStep` (`touch.cpp:849-857`: 120 ms ligado, 330 ms desligado, depois 60 ms a cada 180 ms) — a janela efetiva é menor que o toque.
- Agravante 2: o gate do próprio jogo em `sub_001E987A` (`x86_recomp.60.cpp:15471-15509`) descarta **todo** o input do frame, incluindo D-pad, enquanto `[esi+0x21] != 0` e nem A nem START estiverem presentes. D-pad sozinho nunca destrava.
- Correção de rota: `GetControllerPromptSnapshot` (`input.cpp:473-475`) é só UI do host (prompts na tela, único chamador `prompts.cpp:668`); o guest nunca o vê. A hipótese (a) original estava no lugar errado.
- A linha diagnóstica `input: guest_port=...` (`input.cpp:787`) é registrada **antes** de `touch::Apply` — mesmo um log longo nunca mostraria os apertos do touch.

### Causa 2 — a tela de título (PRESS START) só aceita START, e não havia START no touch

- O hit `kPressStart` é o índice **9** (`src/game/native_menu.cpp:183-189`, comentário: "EDC83 consumes action9 only"). No guest, `sub_000EDC83` consome a ação 9; sem ela, cai no timer do attract movie (30 s).
- O `DarkwatchMenuInput` (`native_menu.cpp:352-370`) injeta o bit 9 (`ctx.eax |= 0x200`) só por mudança de `key_presses` (teclado PC), clique do mouse PC ou `skip_intro` (default `false`). O cursor do touch nunca alimenta o `PointerSnapshot`.
- O único START da tabela `kButtons` era `pause` = `kBit + 4`, `When::Game` — escondido nos menus. Sem controle físico e sem `skip_intro`, o título era intransponível por toque. D-pad e Enter são irrelevantes ali.

### O que NÃO é causa (provado)

- **Perfil / teclado on-screen:** o Done é uma célula da grade como as letras (`native_menu.cpp:211`) e o confirma é a ação 4 = A (`:392-401`). START não é necessário no perfil. `SetTextEntry` tem zero chamadores (o IME Android nunca ativa) — digita-se só pela grade do jogo.
- **Zeramento do Pad pelos hooks:** `DarkwatchGraphicsPad` só zera o Pad quando um menu do host está ativo (`g_visual || g_leave || g_block_release`, `graphics.cpp:1354-1357`); `QueryGraphicsMenuRoute` devolve `Hidden` para título, menu principal e perfil → o Pad **não** é zerado nelas. `DarkwatchVersusPad` só zera com o versus visível. O zeramento não explica o travamento nessas telas.
- **Menu principal:** D-pad navega e A confirma, em princípio — exceto pelo gate da causa 1.

## O fix (v5)

Só `native/touch.cpp` e `native/input.cpp`. Nada no vídeo (v4.1, outro trabalho), nada nos outros limites.

1. **Botão START nos menus** (`touch.cpp:561`): `{"start", "Start", Icon::Pause, kBit + 4, When::Menus}`, inserido **antes** de `"zoom"` (zoom tem que continuar por último — `kZoomButton = size-1`). + 1 `Place` `{0.84f, 0.62f, 0.05f}` em cada um dos 3 presets (linhas 587/601/615), antes do Place do zoom. O `Apply()` já alimenta o bit direto no Pad → botão vira bit 4 → ação 9. Ressalva cosmética conhecida: `TouchName(kBit+4)` passa a devolver `"PAUSE"` (primeiro match, `touch.cpp:1762-1775`) — só rótulo, sem efeito funcional.
   - Correção ao relatório do investigador: o índice 22 que ele citou estava errado — o zoom ocupava o 22; o start entrou no 22 e o zoom foi para o 23 (stick para o 24). Os `Layout`s continuam consistentes (a build falharia se a contagem de Places divergisse).
2. **Porta 0 conectada de forma estável** (`input.cpp:810`, dentro de `Poll`, após `touch::Apply`): `if (port == 0) p.connected = true;`. O touch é o controle da porta 0 — um controle real fica conectado entre os apertos. Com a porta sempre aberta, o sampler de 250 ms e o abre/fecha do jogo mantêm o handle, e as bordas de D-pad/A chegam a cada frame. Não afeta a captura de botões (o latch fica dentro do `if (!captured)`) nem os pads físicos (que já marcam `connected`).
3. **Diagnóstico junto** (`input.cpp:817`): log `input: touch guest_port=%d connected=%u buttons=%04X menu=%u` **depois** do `Apply` (só muda de estado), para o próximo log provar que o toque chega ao guest. A linha antiga (`input:`) foi mantida como estava.

## Build v5

- Gradle `./gradlew assembleRelease -PversionCode=1794792138 -PversionName=1.4`, NDK 28.2.13676358, `BUILD SUCCESSFUL in 1m 7s` (18 tasks executadas). `./gradlew --stop` antes (1 daemon parado; mesmo incidente de lock da v2/v4, prevenido).
- Ambiente: proxy-forward vivo (127.0.0.1:8888 OK), truststore com 122 certs, JDK no PATH, `ANDROID_HOME=/home/hatch/Android/Sdk`, `JAVA_TOOL_OPTIONS='-Djava.net.preferIPv4Stack=true'`, NDK bin no PATH, keystore via `DARKWATCH_KEYSTORE*` no env.
- **APK:** `android/app/build/outputs/apk/release/app-release-signed.apk` — **53.016.226 bytes**, versionName `1.4`, **versionCode `1794792138`**, package `com.cowkillers.darkwatch`.
- **Assinatura (verificada por mim):** `apksigner verify` exit 0 no `app-release.apk` como saiu do Gradle, cert SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` (chave do MvC2). O `-signed` é cópia byte-idêntica (mesmo SHA-256 `ea4e33a9…`) — o Gradle não gerou o arquivo `-signed` desta vez; a cópia foi feita após verificar a assinatura, como na v4.
- **Ship gate: PASS** — `llvm-nm -D` no `libmain.so`: 508 indefinidos, **zero com prefixo de projeto**.
- **Prova do fix no artefato:** `input: touch guest_port=` ×1 no `libmain.so`; diagnósticos da v4 intactos (`movie: bind` ×2, `movie: guest upload` ×1, `movie: target upload` ×1, `HRTF spatial table installed` ×1). Objetos `touch.cpp.o` e `input.cpp.o` rebuildados às 01:22, após as edições (01:21).

## O que testar no S23

1. **Tela de título (PRESS START):** apertar o botão **START** novo (canto inferior direito, acima do Enter). Tem que avançar — é o bloqueio total que esta v5 resolve.
2. **Menu principal:** D-pad navega, **Enter** confirma. Se ainda falhar, mandar o log longo: a linha nova `input: touch guest_port=0 connected=1 buttons=...` prova se o toque chega ao guest.
3. **Perfil (teclado):** D-pad move na grade, Enter seleciona a letra; Done é uma célula da grade, confirma com Enter (A). Não precisa de START.
4. O vídeo continua sem imagem nesta build — é a v4.1, que depende do log diagnóstico da v4 (ainda pendente).

## Pendências / não provado

- Quem arma o gate `[esi+0x21]` em `sub_001E987A` e em qual tela — os escritores `=1` encontrados pertencem a outro struct; não dá para atribuir o arming a título, menu ou perfil.
- Se o guest aceita A na tela de título por outro caminho — `sub_000EDC83` foi lida só até o teste da ação 9.
- Com que frequência `sub_001FCD9F` roda nos menus — chamada via ponteiro/vtable, sem call-site direto localizado.
- Follow-up fora do escopo: alimentar o `PointerSnapshot` com o cursor do touch, para o tap direto nas linhas do menu funcionar (hoje o tap não faz nada — só D-pad/Enter/START).
