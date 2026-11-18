# Darkwatch-Android v10 — diagnóstico filme × par (só log, sem fix)

**Data:** 16/11/2026 ~05:30 -03
**Versão:** versionName `1.9`, versionCode `1794817845`
**APK:** `~/workspace/darkwatch-android/android/app/build/outputs/apk/release/app-release-signed.apk`
(53.023.154 bytes; SHA-256 `2a010ffaf13ee8dfe4c1e69c9178fcf42406ad87f4c3bd53e0359c7d0104ded6` —
o `app-release.apk` é byte-idêntico; o Gradle assina direto com a chave do
projeto e o `-signed` é a cópia de entrega, como na v8/v9.)
**Status:** build SÓ diagnóstica, como concluiu o investigador (b): nenhuma causa
com fix provado — a v10 implementa o diagnóstico do §6 de
`analysis/v10-video-sample-path.md` e nada mais. Nenhuma mudança de
comportamento do jogo, nada de input/cheats/HD UI/GTAO. `touch.cpp`,
`input.cpp`, `main.cpp` intocados.

## 1. O que foi implementado (só `android/native/vulkan.cpp`)

### 1.1 Slot 7 novo em `SampleMovieAddr` — §6, intro

| Item | Linha |
|---|---|
| `seen[7]` → `seen[8]`, `n[7]` → `n[8]`, `last[7][8]` → `last[8][8]` | 2834–2836 |
| Enum `kMoviePair = 7` (`movie: pair` em `Draw()`) | 2861 |
| Comentário "slots 2-6" → "slots 2-7" | 2831 (texto do comentário v8) |

### 1.2 Helper `MovieUvText` — §6.4

| Item | Linha |
|---|---|
| `static void MovieUvText(const Assembled& a, uint32_t fktex0, char* out, size_t out_size)` | 673–750 |

Registrador `r = 9 + (fk.tex[0]&3)`; até 4 vértices → `uv=(%.4f,%.4f)x4`;
senão `uvreg=absent`; opcional `z0=%.3f rhw0=%.3f` do vértice 0 (registrador 0,
formato `R32G32B32A32_FLOAT`, componentes z/rhw). Dois layouts:

- **Caminho convertido** (`a.vertices` não vazio): `nregs = buffers[0].stride/16`,
  elemento k em `offset k*16`, UV = xy do float4 em
  `vertices[(v*nregs + k)*4]`.
- **Caminho cru:** `buffers[e.buffer].src + v*stride + e.offset`, formato
  `R32G32_FLOAT`.

Ver §2 para a correção de formato do caminho convertido (a principal divergência
do relatório do investigador).

### 1.3 `movie: draw` estendida + movida para depois do `Set` — §6.1/§6.2

| Item | Linha |
|---|---|
| Bloco `stages.movie0` virou só flags (`g_movie_in_present`, `g_last_movie_addr`) | 3109–3112 |
| `movie: draw` + `movie: pair` após `Set(stages.view, samplers)` | 3224–3259 |
| `movie: draw` (formato estendido) | 3233 |
| `movie: pair` (mesmos campos + `draw`/`view`/`set`) | 3252 |
| Flag `g_movie_pair_done` (declaração + reset por present) | 2882, 3120 |

Campos novos na linha (além dos da v7/v8, preservados): `prog pretrans topo
verts idx regs decode fktex0 ff0op ff0a1 ff0a2 mode0 blend/src/dst/op wmask zen
zf zw sten at ref afunc view set` + o texto de UVs do §1.2. A linha do par tem
EXATAMENTE os mesmos campos, com o prefixo `movie: pair`.

Gates do par: draw NÃO é o do filme + `g_movie_in_present` neste present +
ainda sem amostra de par neste present + `stages.info[0].kind != kTexNone` +
`SampleMovieAddr(g_last_movie_addr, kMoviePair)` (slot 7, throttle 2 s por
endereço). A flag `g_movie_pair_done` só é marcada quando a linha loga — um
present com throttle bloqueado tenta de novo no present seguinte (o throttle é
de 2 s e o present dura ~16 ms, então dentro de um present a retentativa nunca
loga duas vezes).

### 1.4 Handles no upload — §6.3

| Item | Linha |
|---|---|
| `movie: guest raw ... img=%016llX view=%016llX` de `t.img.image` / `t.img.view` | 2981–2984 |

Mesmo gate `SampleMovieAddr(d.data, kMovieRaw)` da linha existente.

## 2. Correções de nome/campo vs o relatório do investigador

Todos os nomes do §6.1 foram conferidos na definição real das structs antes de
escrever; quase todos bateram. As divergências:

1. **`verts` / `idx` (nunca nomeados no relatório):** o §6.1 lista as fontes
   como "`a.draw_count`, `a.index_count`" sem dizer qual campo do formato é
   qual. Implementado como `verts = a.draw_count`, `idx = a.index_count`
   (`vertex.h:35-50`: `draw_count` é o nº de vértices do draw não-indexado,
   `index_count` o nº de índices). `a.vertex_count` NÃO foi usado — é o nº de
   vértices do buffer montado, que pode diferir de `draw_count`.
2. **`topo`:** `a.topology` é `enum class Topology : uint8_t` — logado como
   `uint32_t(a.topology)` (0=Points, 1=Lines, 2=Triangles). `strip` não entra
   no campo (está no `PsoKey.topo`, bit 4, mas não no `Assembled`).
3. **`zen`/`zf`/`zw`:** `k.zen/k.zfunc/k.zwrite` só são preenchidos por
   `KeyDepthStencil` quando há depth target (`BuildPipelineKey` só a chama com
   `k.has_ds`); sem DS, os três saem 0 — o que é o valor real da chave do
   pipeline, não ausência de dado.
4. **`sten`:** o formato do §6.1 traz só `sten=%u` (= `k.sten`); `k.sfunc` não
   foi incluído (o relatório não o pede no formato; `sfunc`/`smask` seguem na
   `PsoKey`, fora do log).
5. **`mode0`:** `pk.tex_modes & 0x1F` como escrito no relatório (máscara dos
   5 bits baixos de `tex_modes`, `PixelKey` em `shaders.h:24-47`). Não é um
   campo por-stage — é o `tex_modes` inteiro mascarado.
6. **§6.4 — formato do caminho convertido (CORREÇÃO IMPORTANTE):** o relatório
   diz "se `(a.regs>>r)&1` e formato `R32G32_FLOAT`, ler até 4 vértices" e
   "se `a.vertices` não estiver vazio, ler dele no layout `vertex_count ×
   nregs × 4`". Mas no caminho convertido (`AssembleConverted`,
   `vertex.cpp:389-404`) TODOS os elementos viram float4:
   `elements[reg] = {DXGI_FORMAT_R32G32B32A32_FLOAT, 0, k*16}` — o check
   `R32G32_FLOAT` nunca bateria e a UV sairia sempre `uvreg=absent`. O helper
   aceita `R32G32B32A32_FLOAT` no caminho convertido (UV = xy do float4) e
   mantém `R32G32_FLOAT` só no caminho cru. `nregs` é derivado de
   `buffers[0].stride/16` (o stride convertido é `nregs*16`, `vertex.cpp:404`).
7. **`z0/rhw0`:** no caminho cru o registrador 0 também pode não ser float4
   (depende da declaração); o helper só emite `z0/rhw0` quando o formato é
   `R32G32B32A32_FLOAT` nos dois caminhos. Quando não for, a linha traz só as
   UVs — sem `z0/rhw0`.
8. **`uv=none` (adição):** quando `a.vertex_count == 0` o helper emite
   `uv=none` (o draw é vazio — `verts=0` já diz isso na mesma linha) em vez de
   `uvreg=absent`, para não confundir "sem vértices" com "registrador ausente".
9. **`movie: draw` depois do `Set` — consequência:** um draw com `pipe==0`
   retorna antes do `Set` e NÃO loga mais a linha `movie: draw` (antes logava
   `pipe=0`). É a variante que o §6.2 autoriza ("mais simples"). O caso
   `pipe==0` continua coberto indiretamente: as linhas `movie: draw skipped
   glow/shader=` cobrem os retornos anteriores, e um `pipe==0` sem filme
   nunca logava `movie: draw` de qualquer forma. Em compensação, todo
   `movie: draw` logado agora tem `pipe=1` e traz `view=` + `set=` — e o par
   só existe quando o filme passou pelo `Set` (ou quando o filme foi rejeitado
   por `pipe==0` mas `g_movie_in_present` foi marcado: nesse caso o par pode
   logar sozinho; ver §4).
10. **Ordem de avaliação do par:** o `MovieUvText` é calculado uma vez antes
    dos dois `if`s (filme e par usam o mesmo `a`/`sh.fk` do draw corrente) —
    sem custo extra por linha.

Nenhum outro nome do relatório estava errado: `sh.prog`, `a.pretransformed`,
`a.regs`, `a.decode`, `sh.fk.tex[0]`, `pk.ff[0][0..2]`, `k.blend/k.src/k.dst/
k.op/k.wmask`, `k.zen/k.zfunc/k.zwrite`, `k.sten`,
`SimpleState(s,kMAlphaTestEnable)`, `SimpleState(s,kMAlphaRef)&0xFF`,
`CmpIndex(SimpleState(s,kMAlphaFunc))`, `stages.view[0]`, `set`,
`t.img.image`/`t.img.view`, `stages.info[0].kind`/`kTexNone` — todos existem
exatamente como escritos (`PsoKey` em `vulkan.cpp:562-581`, `DrawShaders`
`:603-610`, `Assembled` em `vertex.h:35-50`, `PixelKey`/`FixedKey` em
`shaders.h:24-55`, `TexInfo`/`kTexNone` em `shaders.h:11-22`).

## 3. Verificação do APK (feita por mim, antes da entrega)

- **Build:** Gradle `BUILD SUCCESSFUL` em 33 s (incremental; a 1ª tentativa
  desta v10, antes do ajuste do literal `uv=(`, passou em 1m 3s). Ambiente
  re-conferido antes de buildar: proxy-forward 127.0.0.1:8888 OK, CA vivo
  `3E:3B:88:06…` presente no truststore (`hatch-egress-live`, 122 entradas em
  `/etc/ssl/certs/java/cacerts`; o truststore do Gradle,
  `~/gradle-truststore-cacerts`, tem 125), JDK 17 do sistema presente,
  `ANDROID_HOME=/home/hatch/Android/Sdk`, NDK 28.2.13676358, `clang`/`ld.lld`
  do NDK no PATH, `JAVA_TOOL_OPTIONS='-Djava.net.preferIPv4Stack=true'`.
  Nada precisou ser corrigido — o estado que o pai verificou estava intacto.
  `./gradlew --stop` antes (1 daemon não parou — "may have crashed", resto
  obsoleto da v9; o build passou sem incidente de lock).
- **Arquivo:** `app-release-signed.apk`, 53.023.154 bytes, mtime 16/11 08:31
  (UTC); `app-release.apk` byte-idêntico (SHA-256
  `2a010ffaf13ee8dfe4c1e69c9178fcf42406ad87f4c3bd53e0359c7d0104ded6` nos dois).
- **Badging:** package `com.cowkillers.darkwatch`, versionCode `1794817845`,
  versionName `1.9` (também no `output-metadata.json`).
- **Assinatura:** `apksigner verify` (build-tools 36.1.0) exit 0; certificado
  SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8`
  (chave do MvC2 — a certa).
- **Ship gate: PASS** — `llvm-nm -D` no `libmain.so` do APK: 509 indefinidos
  (mesma contagem da v6/v7/v8/v9), **zero com prefixo de projeto**
  (`fps60_`, `settings_`, `larecomp`, `adrenotools`, `hook_`,
  `_ZN5touch`, `_ZN5input`, `_ZN4game`, `Darkwatch`).
- **Prova da v10 no artefato** (strings no `libmain.so` do APK): `movie: pair`
  (1), `uvreg=absent` (1), `uv=(` (1), `img=%016llX view=%016llX` (1),
  `fktex0=` (2 — draw + pair), `ff0op=` (2), `mode0=` (2), `wmask=` (2),
  `afunc=` (2), `z0=` (1), `rhw0=` (1). Símbolo `MovieUvText`
  (`_ZN3gpu12_GLOBAL__N_111MovieUvTextERKNS_9AssembledEjPcm`, `0xcf3620`) no
  `.so` não-stripado do link desta build.
- **Preservado** (strings no `libmain.so` do APK): `movie: decoded` (1),
  `movie: guest raw` (1), `movie: draw pipe=` (1), `movie: present draws=`
  (1), `movie: bind` (2), `HRTF spatial table installed` (1),
  `input: touch guest_port=` (1), `%.0f FPS` (1), `jump` (5), `movie: draw
  skipped` (2). Look da v9: símbolos `touch::LookActive`, `touch::AddLook`,
  `UpdateLook`, `g_look_x`/`g_look_y` no `.so` do link.
- **Nota da 1ª build desta v10 (versionCode `1794817729`, descartada):** passou
  em tudo, exceto que o literal `uv=(` não aparecia nas strings — o helper
  montava `"uv="` + `"(%.4f,%.4f)"` em dois `snprintf`s. Ajustado para o 1º
  vértice formatar `"uv=(%.4f,%.4f)"` (só o literal muda; o valor logado é o
  mesmo) e rebuildado com versionCode novo (`1794817845`). A v10 entregue é a
  2ª build.
- Verificação em `~/workspace/darkwatch-android/build/verify/v10/`:
  `lib/arm64-v8a/libmain.so` extraído, `undef.txt`, `v10-build.log`,
  `v10-versioncode.txt`.

## 4. Tabela de decisão do §6.5 (a aplicar no próximo log)

| O que o log mostra | Conclusão | Próximo passo |
|---|---|---|
| `pair` tem `vhash/phash` diferentes do filme | Shaders diferentes — comparar os dois `PixelKey`s (`ff0op/mode0/prog`) | Reproduzir os dois fontes `PixelHlsl` a partir das chaves e diffar |
| `pair` tem `vhash/phash` iguais ao filme | Mesmo shader/pipeline; a diferença é só textura/UVs/estado | Olhar UVs + handles + `wmask`/depth |
| UVs do filme todas `(0,0)` ou `uvreg=absent`, e as do par variam | **CAUSA PROVADA: o VS não recebe as UVs do quad do filme** (declaração sem o registrador, ou `TEXCOORDINDEX` noutro set) | Fix desenhado com a prova: corrigir o mapeamento declaração→`FixedKey` para este draw (o lado exato depende de qual dos dois o log mostrar) |
| UVs do filme corretas (0..0,625 / 0..0,9375) | UVs chegam ao VS; perda é no PS/sample/estado | Ver `wmask`/depth/`at`/handles na mesma linha |
| `view` do draw ≠ `view` do upload | **CAUSA PROVADA: view trocada** | Investigar o cache a partir do handle divergente |
| `wmask=0` no filme, `!=0` no par | O jogo desliga color writes neste draw | Quirk específico do jogo — não é fix pequeno de backend; avaliar |
| `zen=1` + `zfunc` incompatível com `z0/rhw0` | Depth descarta o quad | Comparar com o `z0` do par; quirk de estado |
| `at=1` + `afunc=NEVER` (0) | Alpha test descarta tudo | Comparar com o par; quirk de estado |
| Tudo igual (UVs, handles, `wmask`, depth, shaders) e a tela segue preta | A perda é dentro do sample na GPU, invisível por log | Captura RenderDoc do frame do filme |
| `draw_count=0` ou `verts=0` no filme | O draw é montado vazio | Investigar o `Assemble` para esta declaração |

Notas de leitura para o próximo log (específicas desta implementação):

- O `view=` da linha `movie: draw`/`movie: pair` deve ser comparado com o
  `view=` da linha `movie: guest raw` **do mesmo endereço de textura**
  (`data=`). Handles diferentes entre draws do mesmo present com a mesma
  textura também valem — o `set=` muda por draw (UBOs dinâmicos), o `view=`
  não deveria.
- `pipe=1` em TODAS as linhas `movie: draw`/`movie: pair` desta v10 (o log
  moved para depois do `Set`; ver §2 item 9). Um `pipe=0` não gera linha.
- Se o par logar sem nenhuma linha `movie: draw` no mesmo present, o filme
  foi rejeitado por `pipe==0` — olhar as linhas `movie: draw skipped`.
- `uvreg=absent` no filme E no par, com `regs` sem o bit `r`, diz que nenhum
  dos dois draws carrega aquele registrador — nesse caso a hipótese nº 1
  precisa do `fktex0` dos dois (o `set` apontado pode diferir).
- `mode0` é `pk.tex_modes & 0x1F`, não um modo por-stage.

## 5. O que testar no S23

Instalar por cima da v9 (mesma assinatura — sem desinstalação limpa).

1. **Procedimento (o mesmo da v7/v8):** intro + menu 1–2 min, fechar limpo,
   exportar o log. O filme do menu é o alvo: o par só existe no menu
   (no intro há 1 draw/present, então não há par).
2. **O que conferir no log:** para cada endereço de filme, um trio por amostra
   — `movie: guest raw ... img=... view=...`, `movie: draw ... view=... set=...
   uv=(...)...` e `movie: pair ... view=... set=... uv=(...)...` no mesmo
   present. Aplicar a tabela do §4.
3. **Regressão:** o jogo continua igual à v9 (Look do analógico direito,
   Jump/remap da v7, diagnósticos `movie:` v4–v8) — a v10 só acrescenta linhas
   de log. Volume esperado: ~3 linhas / 2 s por endereço de filme no pior
   caso, mesma ordem da v8.
