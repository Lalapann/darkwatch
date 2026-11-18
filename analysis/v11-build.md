# v11 — dump do fonte do vertex shader do filme (só diagnóstico)

**Versão:** versionName `2.0`, versionCode `1794819340`
**APK:** `~/workspace/darkwatch-android/android/app/build/outputs/apk/release/app-release-signed.apk`
**Tamanho:** 53.024.534 bytes — SHA-256 `be84dd6f4daadb632f90e80f6425f94724ccbe7a3bc18267f61f92285e61f2b7`
**Data/hora da build:** 16/11/2026 ~05:56 -03 (Gradle `BUILD SUCCESSFUL in 1m 4s`, incremental)
**Escopo:** DIAGNÓSTICO APENAS. Nenhuma mudança de comportamento no jogo.
Nenhum fix de vídeo, nenhum comportamento novo. Só `android/native/vulkan.cpp`
mudou; `touch.cpp`, `input.cpp` e `main.cpp` intocados (mtimes conferidos:
só `vulkan.cpp` com mtime de hoje, 08:54 UTC).

## 1. Por que este dump (o que o log da v10 decidiu)

Log da v10 (`darkwatch_xbe-session_002_39_eh7j.log`, 958 linhas, 292 s,
sem crash) + leitura do código:

- **View trocada, morta por número:** draw `view=` == upload `view=` nas
  3 texturas (intro `82EA3080` → `B4000076FCD24000`, menu `82C22080` →
  `B4000077DF198000`, 3º filme `82EE3080` → `B4000076FCD72900`).
- **`wmask=f`** nos dois lados; **alpha-test morto** (`afunc=4` GREATER no
  filme vs `7` ALWAYS no par — os dois passam pixel opaco); **depth morto**
  na fase pareada (113 s+, filme e par com `zen=0` e o filme segue preto).
- **CORREÇÃO à hipótese da v10:** `prog=1` no log é o flag do VERTEX shader
  programável (`vulkan.cpp:853`, `sh.prog = (s.vs_handle & 1) && s.vs &&
  !s.vs->program.empty()`), NÃO do pixel. E `ff0op=4` não-zero prova que
  `s.ps` é nulo — o pixel shader do filme é FIXED-function (o `MakePixelKey`
  em `shaders.cpp` só preenche `k.ff` no caminho fixo; no programável ele
  fica zerado; `tex_modes` nunca é preenchido no caminho fixo, então
  `mode0=0` não significa nada). Ou seja: **o PS amostra a textura direto
  e modula — o PS é inocente.** O helper de UVs da v10 media o registrador
  9 (convenção do VS fixo), que NÃO se aplica ao VS programável do jogo
  (entradas só v0, v1, v2, `regs=0007`). Portanto "UVs perdidas" NÃO está
  provado — o helper media o lugar errado.
- **Suspeito restante, único:** o que o VS programável traduzido do jogo
  escreve em `oT0` (e `oPos`). O VS do filme tem vhash
  `6300B8470C9AB3AB`, gerado por `VertexProgramHlsl` via `VertexHlsl(s, a,
  sh)` quando `sh.prog` é true. Só o fonte gerado decide.

## 2. O que mudou (só `android/native/vulkan.cpp`)

### Helper novo — `DumpMovieVsSrc`, ~:2876

Colocado logo após o enum `MovieSampleSlot`, antes de `HexHead`:

- Regenera o fonte com **a mesma chamada que `EnsureVertexShader` usa**
  (`VertexHlsl(s, a, sh)`, mais o wrap `PointsHlsl` quando a topologia é
  Points — o filme é `topo=2`, nunca Points), com os mesmos
  `State`/`Assembled`/`DrawShaders` do draw. Ou seja: **é exatamente o
  fonte que foi compilado** — nenhuma fonte é guardada em cache, nenhum
  estado novo é mantido, nenhum mapa cresce em memória.
- Dispara **uma vez por sessão** (static bool local; o processo é a sessão).
- Loga, em ordem:
  1. `movie: vs src begin vhash=%016llX vkey=%016llX regs=%04X
     decode=%016llX prog=%d ghash=%016llX bytes=%zu` — `sh.vh` (hash do VS,
     o `vhash` do `movie: draw`), `sh.vkey`, `a.regs`, `a.decode`,
     `sh.prog` e o hash do programa guest (`s.vs->hash`, preenchido por
     `EnsureProgramHash` antes do draw; 0 se `sh.prog` for falso).
  2. O fonte **integral, linha por linha**, cada linha num LOGI próprio
     com prefixo `movie: vs src ` (uma linha por LOGI para nenhuma linha
     do log ser truncada; a linha é passada como argumento `%s`, então
     `%` no fonte não quebra o formato).
  3. `movie: vs src end vhash=%016llX`.
- Se o fonte estiver vazio por algum motivo, o `begin`/`end` ainda logam
  (com `bytes=0`), então a ausência do dump também é observável.

### Chamada — em `Draw()`, ~:3268

Dentro do ramo `if (stages.movie0)` do bloco do `movie: draw`, antes do
LOGI do draw:

```cpp
if (stages.movie0) {
    // v11: dump the generated VS source once per session (see
    // DumpMovieVsSrc above) — the movie draw's VS is the game's
    // programmable one, and only its source shows what oT0 gets.
    DumpMovieVsSrc(s, a, sh);
```

O dump acontece no **primeiro draw do filme da sessão** (intro, ~11 s),
antes do primeiro `movie: draw`. Não depende do throttle de 2 s do
`SampleMovieAddr` nem do `movie: pair` — é independente dos demais
diagnósticos. `pipe==1` é garantido aqui (draws com pipeline rejeitada
retornam antes).

### Preservado (nada removido nem alterado)

Todos os diagnósticos v4–v10 intactos: `movie: bind`, `movie: guest
upload`, `movie: target upload`, `movie: guest raw`, `movie: decoded`,
`movie: draw`, `movie: pair`, `movie: present draws=`, `movie: draw
skipped`, `movie: quad submitted`, `input: touch guest_port=`, HRTF,
FPS, Look v9. Conferido nas strings do artefato (§4).

## 3. Como ler o resultado no próximo log

No próximo `darkwatch_xbe-session_NNN.log`, procurar o bloco entre:

```
movie: vs src begin vhash=6300B8470C9AB3AB vkey=... regs=0007 decode=... prog=1 ghash=... bytes=...
movie: vs src <linha 1 do HLSL>
...
movie: vs src end vhash=6300B8470C9AB3AB
```

O que procurar no fonte despejado (decide o fix):

1. **A atribuição de `oT0`.** No caminho programável (`VertexProgramHlsl`
   em `shaders.cpp`), `oT0` vem de uma escrita do programa guest
   traduzida (ex.: `oT0.xy = ...` / `oT0 = ...`). Verificar **de qual
   registrador de entrada ela lê**: o vértice do filme é
   `{x, y, z, rhw; color; u, v}` (28 bytes, `graphics_cinematic.cpp`)
   mapeado para `v0, v1, v2` (`regs=0007`) — a UV tem que vir do
   registrador que carrega o par `(u, v)`.
   - Se `oT0` lê o registrador certo da UV → **UVs inocentes**; a perda
     está depois do VS (aí o próximo passo é o fonte do PS fixo gerado
     para este draw, ou captura RenderDoc).
   - Se `oT0` recebe um default (`float4(0,0,0,1)`, constante, ou outro
     registrador que não é a UV) → **causa provada**: a tradução do VS
     do jogo perde a UV. O fix é na tradução (mapeamento
     declaração→registrador ou na escrita de `oT0`), não no draw.
2. **A atribuição de `oPos`**: o quad tem que cobrir a tela (o `movie:
   draw` já mostra `vp=0,0,640,480`, `verts=4`). Se `oPos` sair
   degenerado, o quad nem rasteriza — mas o par de texto com o mesmo
   viewport renderiza, então `oPos` é suspeito secundário.
3. **`oD0`**: o PS fixo modula (`ff0op=4`) a textura por `v0` (diffuse).
   Se `oD0` sair preto, o resultado é preto mesmo com a textura certa.
   Conferir o que o VS escreve em `oD0` (cor do vértice).
4. Conferir o `begin`: `vhash` tem que ser `6300B8470C9AB3AB` (o VS do
   filme), `regs=0007`, `prog=1`. Se for outro `vhash`, o dump pegou
   outro draw — avisar.

## 4. Verificação do APK (feita por mim, antes da entrega)

- **Build:** Gradle `BUILD SUCCESSFUL in 1m 4s` (incremental, 17 tasks
  executadas). Ambiente re-conferido antes de buildar: proxy-forward
  127.0.0.1:8888 OK; CA vivo `3E:3B:88:06…` conferido contra
  `/run/hatch/egress-tls/hatch-egress-ca.pem` e presente no truststore
  do Gradle como `hatch-egress-live-4` (`~/gradle-truststore-cacerts`,
  125 entradas; sem reimport); truststore Java com 122 entradas; JDK 17
  do sistema presente; `ANDROID_HOME=/home/hatch/Android/Sdk`, NDK
  `28.2.13676358`, `clang`/`ld.lld` do NDK no PATH,
  `JAVA_TOOL_OPTIONS='-Djava.net.preferIPv4Stack=true'`; `./gradlew
  --stop` antes (1 daemon parado). Gradle 8.7 resolvido do cache
  (`/root/.gradle/wrapper/dists/`), sem download.
- **Arquivo:** `app-release-signed.apk`, 53.024.534 bytes, mtime 16/11
  08:57 (UTC). O Gradle assinou `app-release.apk` direto com a chave do
  projeto (como na v8/v9/v10); o `-signed` é cópia byte-idêntica (SHA-256
  `be84dd6f…` nos dois arquivos).
- **Badging:** package `com.cowkillers.darkwatch`, versionCode
  `1794819340`, versionName `2.0` (também no `output-metadata.json`).
  versionCode maior que o da v10 (`1794817845`) — instala por cima, sem
  desinstalação limpa.
- **Assinatura:** `apksigner verify` (build-tools 36.1.0) exit 0 no
  arquivo `-signed`; certificado SHA-256
  `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8`
  (chave do MvC2 — a certa).
- **Ship gate: PASS** — `llvm-nm -D` no `libmain.so` do APK: 509
  indefinidos (mesma contagem da v6/v7/v8/v9/v10), **zero com prefixo de
  projeto** (`fps60_`, `settings_`, `rt_`, `larecomp`, `adrenotools`,
  `hook_`, `_ZN5touch`, `_ZN5input`, `_ZN4game`, `Darkwatch`, `_ZN3gpu`).
  Amostra dos indefinidos: só SDL/sistema.
- **Prova da v11 no artefato** (strings no `libmain.so` do APK):
  `movie: vs src` (3 — begin, end e o prefixo por linha),
  `movie: vs src begin` (1), `movie: vs src end` (1).
- **Preservado** (strings no `libmain.so` do APK): `movie: pair` (1),
  `movie: decoded` (1), `movie: guest raw` (1), `movie: draw pipe=`
  (1), `movie: present draws=` (1), `movie: bind` (2), `movie: guest
  upload` (1), `movie: target upload` (1), `movie: quad submitted` (1),
  `movie: draw skipped` (2), `uvreg=absent` (1), `uv=(` (1),
  `img=%016llX view=%016llX` (1), `HRTF spatial table installed` (1),
  `input: touch guest_port=` (1), `%.0f FPS` (1), `jump` (5). Look da
  v9: símbolos definidos `touch::LookActive`
  (`_ZN5touch10LookActiveEv`) e `touch::AddLook`
  (`_ZN5touch7AddLookEff`) no `.so`.
- Verificação em `~/workspace/darkwatch-android/build/verify/v11/`:
  `app-release-signed.apk`, `libmain.so` extraído, `undef.txt`,
  `v11-versioncode.txt` (`VERSIONCODE=1794819340`).

## 5. Teste pedido no S23

Instalar por cima da v10 (sem desinstalação limpa), assistir o intro
(ou ir ao menu — o dump dispara no primeiro draw do filme, ~11 s),
fechar limpo e mandar o novo `darkwatch_xbe-session_NNN.log`. O bloco
`movie: vs src begin … end` é o que decide o próximo passo (§3).
