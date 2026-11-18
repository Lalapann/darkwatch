# Darkwatch v14 — build (diagnóstico: quem escreve vsc[96]/vsc[97], só `d3d8.cpp` do host)

Entregue 16/11/2026 ~10:37 -03. Verificado por mim no artefato antes da entrega.
Aval do usuário: (a v14 foi pedida como diagnóstico; aguardar o aval dele para a v15
conforme a tabela de decisão abaixo).

## APK

- `android/app/build/outputs/apk/release/app-release-signed.apk` — **53.030.006 bytes**
- SHA-256 `ece94dd6990291dabbdf86fd5f59539285fb9a25968de92fe43f0528600fdfb2` (byte-idêntico ao `app-release.apk`)
- Package `com.cowkillers.darkwatch`, **versionCode 1794825340** (timestamp novo, maior que o da v13, 1794823641), **versionName 2.3**
- `apksigner verify` exit 0, cert SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` (chave do MvC2)
- Ship gate PASS: `llvm-nm -D` no `libmain.so` — 509 indefinidos (mesma contagem da v6–v13), **zero com prefixo de projeto**
- Gradle `BUILD SUCCESSFUL in 1m 40s` (49 tasks). Verificação em `android/app/build/verify/v14/` (`libmain.so`, `undef.txt`, `nm-full.txt`, `manifest-v14.txt`, `VERIFY-v14.md`)

## O que mudou — só `android/src/d3d/d3d8.cpp` (o do host)

Diagnóstico apenas. Nenhuma mudança de comportamento no jogo, nenhum fix
de vídeo, nada no launcher. Todos os diagnósticos v4–v13 intactos
(`movie: vsc`, `movie: verts`, `movie: consts`, `movie: vs src begin`,
`movie: pair`, `movie: decoded`, `movie: guest raw`, `movie: draw pipe=` —
todos conferidos no `libmain.so` com as mesmas contagens da v13).

### QUAL d3d8.cpp é compilado — e onde o hook foi

- `android/CMakeLists.txt:14`: `GAME = ${REPO}/src` — "the game's hooks, sound,
  Direct3D 8 and settings"; linha 128: `file(GLOB GAME_HOST_SOURCES ${GAME}/*/*.cpp)`
  → **`android/src/d3d/d3d8.cpp` é o compilado**.
- `android/CMakeLists.txt:123`: o GLOB do runtime do SDK exclui
  `/xdk/(dsound|d3d8)\.cpp$` → **`android/sdk/runtime/xdk/d3d8.cpp` NÃO é
  compilado** (mtime 2026-11-15 16:02, intocado; não mexi nele).
- Os dois diagnósticos caíram dentro das funções do host que já recebem o
  fluxo de constantes do filme:
  - `LoadVertexProgramHandle` (`android/src/d3d/d3d8.cpp:1003`, hook nas linhas
    1020–1050) — roda no load de cada VS; é onde os `def`s da declaração do
    shader entram em `vsc` via `LoadVertexConstants(reg, …)` (linha 1020).
  - `ApplyVertexConstantMethod` (`android/src/d3d/d3d8.cpp:1532`, hook nas linhas
    1545–1562) — é o funil por onde TODA escrita em `vsc` passa, inclusive as
    do `LoadVertexConstants` (linhas 1567–1573) e as dos métodos do pushbuffer
    (linhas 1593 e 1645). Nenhuma escrita em `vsc[96]`/`vsc[97]` escapa dele.

### Diagnóstico 1 — `movie: vsdef` (defs 96/97 do VS no load)

Em `LoadVertexProgramHandle`, logo depois do loop que carrega as constantes
de declaração (`LoadVertexConstants`, linha 1020) e antes do `if (select)`:

- Varre `shader->constants` procurando os regs 96 e 97.
- Shaders que declaram 96/97: log em todo load, cap 32/sessão
  (`vsdef_hits`). Shaders sem eles: só os 16 primeiros loads
  (`vsdef_absent`) — para o load do filme não se esconder atrás de
  shaders alheios.

Tags exatas (4 formatos LOGI, um por combinação presente/ausente):

- `movie: vsdef handle=%08X ndefs=%zu reg96=(%.4f,%.4f,%.4f,%.4f) reg97=(%.4f,%.4f,%.4f,%.4f)`
- `movie: vsdef handle=%08X ndefs=%zu reg96=(%.4f,%.4f,%.4f,%.4f) reg97=absent`
- `movie: vsdef handle=%08X ndefs=%zu reg96=absent reg97=(%.4f,%.4f,%.4f,%.4f)`
- `movie: vsdef handle=%08X ndefs=%zu reg96=absent reg97=absent`

### Diagnóstico 2 — `movie: vscwrite` (trace de escritas em vsc[96]/vsc[97])

Em `ApplyVertexConstantMethod`, logo depois do `memcpy` que escreve o
componente em `g_state.vsc[g_constant_load][component]`:

- Só dispara quando o float4 fecha (`component == 3`) e o slot é 96 ou 97.
- Só loga quando o valor MUDOU (comparado com o `prev` estático do slot);
  cap 32 mudanças/sessão (`seq`), mas o contador segue — o `seq` da linha
  diz quantas mudanças já houve mesmo depois do cap.
- O `vs_handle` logado é `g_state.vs_handle` (o VS selecionado no momento
  da escrita) — amarra a escrita ao shader ativo.

Tag exata (1 formato LOGI):

- `movie: vscwrite seq=%u reg=%u val=(%.4f,%.4f,%.4f,%.4f) vs_handle=%08X`

### Strings de prova no `libmain.so` (conferidas por mim)

- Novas: `movie: vscwrite` ×1, `movie: vsdef` ×4.
- `movie: vsc` ×4 (eram 3 na v13 — o 4º é a linha `movie: vscwrite`, que casa
  com o prefixo no grep por substring).
- Preservadas (contagens idênticas à v13): `movie: verts` ×7,
  `movie: consts` ×1, `movie: vs src begin` ×1, `movie: pair` ×1,
  `movie: decoded` ×1, `movie: guest raw` ×1, `movie: draw pipe=` ×1,
  `HRTF spatial table installed` ×1, `input: touch guest_port=` ×1,
  `%.0f FPS` ×1, `jump` ×5. Look v9 presente
  (`touch::LookActive` / `touch::AddLook` definidos no .so não stripado
  do intermediário — o .so do APK é stripado, igual na v12/v13).
- Funções compiladas confirmadas no intermediário desta build (mtime 10:37):
  `LoadVertexProgramHandle` (T) com seus estáticos `vsdef_hits` /
  `vsdef_absent`, e `ApplyVertexConstantMethod` (t) com seus estáticos
  `prev` / `seq`.

### Confirmação no APK final (conferida por mim)

- `aapt2 dump xmltree` no APK: LauncherActivity `configChanges=0x2274`
  (correção da v12 presente); DarkwatchActivity `configChanges=0x2ff4`.
- Layouts byte-idênticos aos de antes (SHA-256): retrato
  `2db603cd…0a089d`, paisagem `38621818…14e959`;
  LauncherActivity.java `96083b3d…6a75a`.

## Tabela de decisão — como ler o próximo log

Contexto: o log da v13 matou a hipótese do off-by-96 por número — os `def`s
NÃO estão nos slots de programa (`movie: vsc [0..7]` todos zerados) e as
constantes de viewport do SDK estão exatas (`vsc[58]=(320,-240,16777215,0)`,
`vsc[59]=(320,240,0,0)`). A causa do vídeo segue provada: o quad do filme
colapsa porque `c96=(0,0,16777215,1)` e `c97=(0,0,0,0)` no primeiro draw do
filme (`oPos.xyz = v0.xyz*c[96] + c[97]` = (0,0,0) nos 4 vértices). O que
falta é **quem escreve vsc[96] e se algo escreve (1,1,1,1) ali**. É o que
a v14 responde.

| O que o log da v14 mostrar | Leitura | Próximo passo (v15) |
|---|---|---|
| Defs do VS do filme contêm 96→(1,1,1,1) + `movie: vscwrite` mostra escrita em vsc[96] DEPOIS do load | Defs certos, algo sobrescreve depois | v15 investiga/corrige esse caminho (quem escreve, com `vs_handle` + `seq`) |
| Defs contêm 96→(0,0,16777215,1), ou nenhum 96, + trace NUNCA mostra (1,1,1,1) em vsc[96] | O jogo nunca escreve o valor certo por draw | v15 investiga o caminho por-draw do filme (pushbuffer do draw sub_001FE063 ou o próprio `def`) |
| Trace mostra (1,1,1,1) escrito em vsc[96] mas depois sobrescrito antes do draw | Problema de ordenação entre o write e o draw | v15 investiga a ordem write→draw |
| Trace mostra que NADA escreve em vsc[96] na sessão inteira | O valor (0,0,16777215,1) vem da inicialização/estado inicial | v15 investiga a inicialização de `vsc` (quem preenche o slot 96 no boot) |

Notas de leitura:

- O `vsdef` do filme é o load cujo `handle` bate com o do VS do filme
  (`movie: vs src begin` da v13). Se nenhum `vsdef` trouxer reg96, o filme
  não declara 96 — e o `vscwrite` diz se alguém escreve 96 por draw.
- O `vscwrite` só loga MUDANÇA de valor: se o primeiro write já for
  (0,0,16777215,1) vindo do zero inicial, ele aparece como `seq=0`.
  Se `seq` parar antes de 32 sem (1,1,1,1), o valor certo nunca passou por ali.
- O `vs_handle` do `vscwrite` amarra cada escrita ao VS ativo; compare com
  o handle do filme para saber se a escrita veio do draw do filme ou de
  outro shader.

## Como testar

1. Instalar por cima da v13 (mesma chave, sem desinstalação limpa).
2. Intro + menu, 1–2 min (o filme roda por volta dos 11 s, como na v13).
3. Mandar o log e procurar `movie: vscwrite` e `movie: vsdef` (~11 s).
