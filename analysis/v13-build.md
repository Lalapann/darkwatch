# Darkwatch v13 — build (diagnóstico off-by-96, só `vulkan.cpp`)

Entregue 16/11/2026 ~07:11 -03. Verificado por mim no artefato antes da entrega.
Aval do usuário: "Sim, faz a v13".

## APK

- `android/app/build/outputs/apk/release/app-release-signed.apk` — **53.028.966 bytes**
- SHA-256 `3c792fdbd14b0848a4881bd7de85e3629bfa38decef761a1ddd66737041203ec` (byte-idêntico ao `app-release.apk`)
- Package `com.cowkillers.darkwatch`, **versionCode 1794823641** (timestamp novo, maior que o da v12, 1794821409), **versionName 2.2**
- `apksigner verify` exit 0, cert SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` (chave do MvC2)
- Ship gate PASS: `llvm-nm -D` no `libmain.so` — 509 indefinidos (mesma contagem da v6–v12), **zero com prefixo de projeto**
- Gradle `BUILD SUCCESSFUL in 2m 56s` (49 tasks). Verificação em `android/app/build/verify/v13/` (`libmain.so`, `undef.txt`, `manifest-v13.txt`, `VERIFY-v13.md`)

## O que mudou — só `android/native/vulkan.cpp`

Diagnóstico apenas. Nenhuma mudança de comportamento no jogo, nenhum fix
de vídeo, nada no launcher. Todos os diagnósticos v4–v12 intactos.

- Helper novo `DumpMovieVsc(const State& s)` (linhas 3092–3106), logo depois
  de `DumpMovieVerts` (que termina na linha 3077). `static bool dumped`
  once-por-sessão, mesmo padrão do `DumpMovieVerts`/`DumpMovieVsSrc`.
- Chamada na linha 3486, dentro do mesmo `if (stages.movie0)` das chamadas
  `DumpMovieVsSrc(s, a, sh)` e `DumpMovieVerts(s, a, c)`, logo depois delas.
  O `State& s` do `Draw()` já estava no escopo.
- Acesso confirmado em código antes de escrever: `s.vsc` é
  `std::array<std::array<float, 4>, 192>` em
  `android/sdk/runtime/gpu/state.h:175` ("hardware order: D3D register + 96");
  `DumpMovieVerts` já lê `s.vsc[96]`/`s.vsc[97]` — o novo helper segue o
  mesmo acesso. `kViewportScale=58` / `kViewportOffset=59` confirmados em
  `android/src/d3d/d3d8.cpp:232-233`.

### Tag exata do diagnóstico novo

Uma linha por slot, formato `movie: vsc [i]=(%.4f,%.4f,%.4f,%.4f)`:

- `movie: vsc [0]` … `movie: vsc [7]` — os 8 primeiros slots de programa
  (onde os `def`s cairiam se o load for sem bias);
- `movie: vsc [58]` e `movie: vsc [59]` — constantes de viewport do SDK
  (sanity: escala ~320/-240, z ~16777215);
- `movie: vsc [94]` … `movie: vsc [99]` — a vizinhança de c96/c97, como o
  shader lê.

16 linhas no total, uma única vez por sessão, no primeiro draw do filme
(junto a `movie: verts` / `movie: consts` / `movie: vs src`).

### Strings de prova no `libmain.so` (conferidas por mim)

- Nova: `movie: vsc` ×3 (os 3 formatos LOGI distintos — os dois loops
  compartilham um formato).
- Preservadas: `movie: verts` ×7, `movie: consts` ×1,
  `movie: vs src begin` ×1, `movie: pair` ×1, `movie: decoded` ×1,
  `movie: guest raw` ×1, `movie: draw pipe=` ×1,
  `HRTF spatial table installed` ×1, `input: touch guest_port=` ×1,
  `%.0f FPS` ×1, `jump` ×5. Look v9 presente
  (`touch::LookActive` / `touch::AddLook` definidos no .so não stripado
  do intermediário — o .so do APK é stripado, igual na v12).
- Função compilada confirmada no intermediário:
  `gpu::_GLOBAL__N_1::DumpMovieVsc(State const&)` com seu `dumped`
  estático próprio.

### Confirmação no APK final (conferida por mim)

- `aapt2 dump xmltree` no APK: LauncherActivity `configChanges=0x2274`
  (correção da v12 presente); DarkwatchActivity `configChanges=0x2ff4`.
- Layouts byte-idênticos aos de antes (SHA-256): retrato
  `2db603cd…0a089d`, paisagem `38621818…14e959`;
  LauncherActivity.java `96083b3d…6a75a`.

## Tabela de decisão — como ler o próximo log

Contexto: o log da v12 provou que o quad do filme colapsa porque
`c96=(0,0,16777215,1)` e `c97=(0,0,0,0)` no primeiro draw do filme
(`oPos.xyz = v0.xyz*c[96] + c[97]` = (0,0,0) nos 4 vértices). Difuso
branco, UVs certas, fog desligado, textura boa — tudo inocente por número.
Mecanismo provável: os `def`s c0/c1 da declaração do VS do filme são
carregados sem o bias +96 (`ParseDeclaration` guarda o reg cru em
`vs.constants`; `LoadVertexProgramHandle` carrega com
`LoadVertexConstants(reg, …)` sem bias), caindo em `vsc[0]`/`vsc[1]`
enquanto o shader lê `vsc[96]`/`vsc[97]`.

| Leitura no log (`movie: vsc`, ~11 s) | Veredito |
|---|---|
| `vsc[0]=(1,1,1,1)` **e** `vsc[1]=(0,0,0,0)` | **off-by-96 PROVADO.** Os `def`s do filme estão nos slots de programa 0/1, 96 slots abaixo de onde o shader lê. Fix da v14 = somar o bias +96 no load das constantes de declaração (`LoadVertexProgramHandle` / `LoadVertexConstants`, reg + 96). |
| `vsc[0]` qualquer outra coisa | Os `def`s **NÃO** estão nos slots de programa. A causa do c96 errado está em outro lugar (pushbuffer por draw, ou o próprio `def` do shader) — **sem inventar fix sem a prova**. Próximo passo então: comparar `vsc[94..99]` com o que o pushbuffer escreve por draw e re-ler a declaração do VS do filme. |
| `vsc[58]`/`vsc[59]` fora do esperado (escala ≠ ~320/-240 ou z ≠ ~16777215) | Sanity falhou — o problema é mais amplo que o load de declaração (constantes de viewport do SDK também erradas); reavaliar antes de qualquer fix. |
| `vsc[96]=(0,0,16777215,1)` e `vsc[97]=(0,0,0,0)` de novo | Confirma que a v13 reproduz a v12 (mesmo c96/c97); o veredito vem de `vsc[0]`/`vsc[1]`. |

Notas de leitura:
- `16777215` = `zscale` (2^24 − 1) — aparece no z da escala de viewport.
  Se `vsc[96]` trouxer `(0,0,16777215,1)`, vale comparar com `vsc[58]`
  (esperado `(~320,~-240,16777215,0)`): um c96 que pareça "vsc[58] com
  x/y zerados e w=1" aponta para resto velho de outro shader, não para
  os `def`s do filme.
- `vsc[94..99]` mostra o que de fato está ao redor do que o shader lê —
  se algum slot vizinho trouxer `(1,1,1,1)` ou `(0,0,0,0)` no lugar
  errado, anote o índice exato: ele diz quantos slots o load errou.

## Como testar

Instalar por cima da v12, sem desinstalação limpa (mesma chave, versionCode
maior). Intro + menu 1–2 min, fechar e mandar o
`darkwatch_xbe-session_NNN.log`. No log, procurar `movie: vsc` (~11 s,
primeiro draw do filme) e ler pela tabela acima.
