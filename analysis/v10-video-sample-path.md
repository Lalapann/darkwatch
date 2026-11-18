# Darkwatch-Android v10 — investigação do caminho do sample do quad do filme

**Data:** 16/11/2026 ~05:40 -03 (investigação; sem build, sem mudança de código)
**Log-base:** `~/workspace/user/files/darkwatch_xbe-session_001_38_hqm0.log` (561 linhas, v9)
**Escopo:** `android/native/vulkan.cpp` (caminho `Draw` / `BindStageTextures` / `Set` / cache
de texturas) + `android/sdk/runtime/gpu/shaders.cpp` (geração de VS/PS) +
`android/src/game/graphics_cinematic.cpp` (o quad submetido).

## 0. Veredito em uma linha

**Conclusão (b): nenhuma causa exata com fix pequeno provado existe.** O caminho de
sample lido de verdade não tem defeito visível para o quad do filme — e o motivo
central é este: **o log da v9 não contém NENHUM quad que funciona**. Tudo o que se
sabe do draw do filme (`vhash`, `phash`, sampler, viewport, posição no frame) não
tem contraparte logada para nenhum draw de texto/HUD do mesmo present, então a
comparação filme × quad que funciona é hoje impossível por número. O §6 desenha o
diagnóstico que produz esse par — é o único próximo passo com prova.

## 1. Tabela filme × quad que funciona (o que o log + o código decidem)

O quad do filme é o draw 0 de todo present com filme (intro `present draws=1`;
menu `present draws=2→17→10→21→19`). Os draws 1..N do menu RENDERIZAM (o texto do
menu é visível) — mesmo render target, mesmo `BeginRender` (LOAD), mesmo blit de
`Present` (`DrawFrame`, `vulkan.cpp:3372`). A perda está, portanto, dentro do draw 0
ou nos seus inputs — não no present.

| Item | Quad do filme (draw 0) | Quad que funciona (texto/HUD, draws 1..N) | Status |
|---|---|---|---|
| Índice no present | `draw=0`, sempre | 1..N (menu: 10/17/21/19 draws) | provado no log |
| Pipeline | `pipe=1` (criado) | DESCONHECIDO (nunca logado) | falta log |
| Vertex shader | `vhash=6300B8470C9AB3AB` | DESCONHECIDO | falta log |
| Pixel shader | `phash=5CBDAFB7C11F34DF` | DESCONHECIDO | falta log |
| Fixo ou programável | DESCONHECIDO (`sh.prog` não é logado) | DESCONHECIDO | falta log |
| Sampler stage 0 | `min=2 mag=2 mip=0 addrU=3 addrV=3` | DESCONHECIDO | falta log (§2: o do filme é são) |
| Viewport / scissor | `vp=0,0,640,480 scissor=0` | DESCONHECIDO | falta log |
| Textura stage 0 | guest 1024×512 A8R8G8B8, `linear=0 levels=1` | DESCONHECIDO (atlas de fonte?) | falta log |
| Handles view / imagem / set | DESCONHECIDOS (nunca logados) | DESCONHECIDOS | falta log (§3, §6.3) |
| Blend / color mask / depth / stencil | DESCONHECIDOS (`PsoKey` não é logado) | DESCONHECIDOS | falta log (§5) |
| Vértices / topologia / regs / decode | DESCONHECIDOS (`Assembled` não é logado) | DESCONHECIDOS | falta log (§5) |
| UVs montadas (o que o VS recebe) | DESCONHECIDAS (só as UVs do jogo: 0..0,625 / 0..0,9375) | DESCONHECIDAS | falta log (§5, hipótese nº 1) |
| `FixedKey.tex[0]` / combiner `ff[0]` | DESCONHECIDOS | DESCONHECIDOS | falta log (§5) |
| Alpha test (ref/func) | DESCONHECIDO | DESCONHECIDO | falta log (§5) |
| Upload → draw no command buffer | cópia registrada ANTES do draw, mesmo CB (§4) | mesmo caminho, mesmas funções | provado no código |
| Descritor / view / imagem | sem mecanismo de troca no código (§3) | mesmo `Set()` | provado no código |

## 2. Sampler do filme, decodificado — inocente, com prova

Valores do log (`vulkan.cpp:3071-3079`, `t0[kTss…]`): `min=2 mag=2 mip=0 addrU=3 addrV=3`.

- `kTexfLinear = 2`, `kTexfAnisotropic = 3` (`vulkan.cpp:752-753`): `min=2` → LINEAR,
  `mag=2` → LINEAR. `mip=0` = `D3DTEXF_NONE` → sem mip.
- `kTaddressWrap = 1`, `kTaddressClamp = 3` (`vulkan.cpp:660-661`); `Address()`
  (`vulkan.cpp:300-308`): `3` → `VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE` (idem `5`;
  `4` seria `CLAMP_TO_BORDER`, `1` `REPEAT`). `addrU=3 addrV=3` → CLAMP nos dois eixos.
- `StageSampler` (`vulkan.cpp:2377-2416`): `minFilter = magFilter = VK_FILTER_LINEAR`
  (formato BGRA é filtrável); `mipmapMode = NEAREST` (`mip != kTexfLinear`);
  `minLod = min(MaxMipLevel, levels-1) = min(…, 0) = 0`; `maxLod = mip ? NONE : minLod = 0`
  — LOD travado em 0, só existe o nível 0 (`levels=1`).
- As UVs do jogo (0..0,625 / 0..0,9375, `v7-video-after-upload.md` §5) caem dentro de
  [0,1] de qualquer forma: nem WRAP nem CLAMP mudariam nada. **Sampler inocente.**
  É a mesma construção (`StageSampler`) de todos os draws; nada aqui é específico do filme.

## 3. Suspeito principal (view/imagem trocada) — SEM MECANISMO no código

Verificado item a item; a troca não tem caminho que dispare para esta textura:

- **Criação atômica:** `CreateImage` (`vulkan.cpp:1698-1745`) cria imagem E view juntas
  (`vi.image = im.image`, `:1731-1734`); a view é sempre derivada da sua imagem, nunca
  criada ou recriada separadamente. `CreateTexture` (`vulkan.cpp:2686-2713`) chama
  `Retire(tx.img)` (`:2687`) e recria o par inteiro — nunca só um lado.
- **Chave do cache:** `BindGuestTexture` (`vulkan.cpp:2847-2895`) usa
  `key = palette.va<<32 | d.data` (`:2852`) — o endereço guest ESTÁ na chave; duas
  texturas de endereços diferentes nunca colidem no `textures_`.
- **Recriação:** só quando `!SameTexture(tx, d)` (`:2854-2855`); `SameTexture`
  (`vulkan.cpp:730-734`) compara formato/dimensões/depth/levels/cube/pitch — todos
  estáveis para o filme (1024×512, fmt `0x06`, sempre os mesmos no log). Em regime,
  a textura é criada uma vez e só tem o conteúdo atualizado.
- **Sweep:** `ReleaseOldTextures` (`vulkan.cpp:3528-3542`) só apaga após 600 presents
  sem uso (`kIdleFrames = 600`) e só quando há mais de 1024 texturas. A do filme é
  usada em todo present (`t.frame = presents_+1` a cada upload) — nunca idle.
- **Aposentadoria segura:** `Retire` (`vulkan.cpp:1078-1081`) joga a imagem na lista do
  frame corrente; `ResetFrame` (`vulkan.cpp:1876-1886`) espera o fence (`WaitValue`) antes
  de destruir e limpa `f.sets` — nenhum set sobrevivente referencia view destruída.
- **Set reutilizado, mas correto por construção:** `Set()` (`vulkan.cpp:2102-2152`) usa
  como chave o hash dos 4 views + 4 samplers (`:2104`), por frame (`f.sets`, limpo em
  `ResetFrame`). O conteúdo do set É exatamente (views, samplers) + 2 UBOs dinâmicos
  ligados à parte (`BindSet`, `:2155-2158`, offsets por draw). Mesma chave → mesmo
  conteúdo; não há campo fora da chave que um set reutilizado pudesse carregar errado.
  (Colisão de hash 64-bit: desprezível; não é hipótese de trabalho.)
- **O único caminho que daria preto via view é o dummy:** `BindStageTextures`
  (`vulkan.cpp:2937-2947`) substitui view NULL pelo `dummy_[0].view` (`:2941-2945`), e o
  dummy é 1×1 limpo a preto (`CreateFixedImages`, `vulkan.cpp:1635-1661`, clear black
  `:1653-1657`). Mas view NULL só ocorre se `BindTexture` falhar (`Describe` / `CreateTexture`
  → `VK_NULL_HANDLE`); nesse caso o `UploadTexture` não rodaria e NÃO haveria as linhas
  `movie: decoded` — o log TEM `decoded` a cada amostra. Logo a view ligada é a do filme.
- **Ressalva honesta:** a identidade dos handles nunca foi logada — a refutação acima é
  por leitura de código, não por número. O §6.3 fecha isso com dois hexadecimais.

## 4. Ordem das operações no command buffer — provada no código

Em `Draw()` (`vulkan.cpp:3027+`), tudo no mesmo `Cb()`, mesma fila, ordem de programa:

1. `BindStageTextures` (`:3041`) → `BindTexture` → `BindGuestTexture` → `UploadTexture`
   (`:2786-2845`): `Transition(TRANSFER_DST_OPTIMAL)` (`:2788`), `vkCmdCopyBufferToImage`,
   `Transition(SHADER_READ_ONLY_OPTIMAL)` (`:2844`); `BindGuestTexture` transiciona de
   novo (`:2890`). Barreira dentro de `Transition` (`vulkan.cpp:1933-1953`, com
   `LayoutMasks`; `EndRender()` antes, se havia render pass aberta).
2. `GlowComposite` / `MakePixelKey` / `EnsurePixelShader` / `BuildPipelineKey` /
   `EnsurePipeline` (`:3042-3064`) — nada toca `stages.view` nesse intervalo.
3. Constantes + uploads de vértice/índice (`:3081-3114`).
4. `Set(stages.view, samplers)` (`:3116`) → `BeginRender` (LOAD, não clear:
   `vulkan.cpp:1954+`, `loadOp = LOAD`) → `vkCmdBindPipeline` → `BindSet` →
   `vkCmdDraw[Indexed]`.
5. `Submit(true, false)` no meio do `Draw` (ring quase cheio, `:3081-3083`) submeteria a
   cópia num CB e o draw no seguinte — mesma fila, execução em ordem; no intro
   (1 draw/present) nunca dispara.

**A cópia do upload é registrada antes do draw, com barreira, no mesmo command buffer.
Ordem inocente.** O log confirma a ordem temporal (upload precede o draw em ms).

## 5. Shader e estado por draw — o que falta, e as duas hipóteses vivas

### 5.1 O que se sabe do shader do filme

- `vhash=6300B8470C9AB3AB` = hash do fonte HLSL do VS (`Module`, `vulkan.cpp:2167-2180`);
  `phash=5CBDAFB7C11F34DF` = hash do fonte do PS (`EnsurePixelShader`, `:2640-2647`,
  via `Module(PixelHlsl(pk))`). **O phash/vhash do quad que funciona são DESCONHECIDOS:
  nenhum draw que não seja o do filme é logado.** Não dá para afirmar se são o mesmo
  shader — essa é a comparação que o §6 produz.
- O gerador é o mesmo para todos os draws (`PixelHlsl`, `shaders.cpp:846`;
  `FixedVertexHlsl`, `shaders.cpp:742`; `MakePixelKey`, `shaders.cpp:586`).
- `TexUv` (`shaders.cpp:384-392`): `if (t.rect) uv /= texsize` — `rect = d.linear`
  (`vulkan.cpp:2913-2914`, `info.rect = d.linear`); filme `linear=0` → sem divisão
  (hipótese `rect` já morta pela v7, `linear=0` no log). `+ texsize[i].zw` é zero para
  textura guest (`FillTexelConstants`, `vulkan.cpp:843-848`, retorna antes para não-target).
- `Hooks().Output()` / `Hooks().Fetched()` são os defaults (nenhum override do Darkwatch
  altera a saída para esta textura — `render_shaders.cpp:5` só define `Shaders` para
  preparação; o `Fetched` relevante é o default vazio). Nada aqui é específico do filme.

### 5.2 Hipótese viva nº 1 — UVs perdidas no VS (a mais precisa; SEM PROVA)

- Cadeia: `MakeFixedKey` (`shaders.cpp:714-739`) tira `set = tci & 3` de
  `TSS[kTssTexCoordIndex]` (`:727`); `FixedVertexHlsl` (`shaders.cpp:742+`) faz, para
  vértice pré-transformado, `oT0 = i.v[9+set]` (registrador da UV; `v()` com default
  `float4(0,0,0,1)` se o registrador não existe no `regs`); o PS amostra `tc0.xy`.
- **Mecanismo exato do preto:** se a declaração do quad do filme não traz o registrador
  de UV, ou se o `TEXCOORDINDEX` do stage 0 aponta para outro set, então `oT0 = (0,0,0,1)`
  em TODOS os vértices → o PS amostra o texel (0,0) em toda a tela → o canto superior
  esquerdo, cujos bytes decodificados são `00 00 00 FF` (preto opaco, `head=` do log) →
  **preto uniforme nos dois filmes, com `pipe=1`, sem erro, com o upload bom**.
- Por que não afeta o texto do menu: outra declaração/outro `TEXCOORDINDEX` — os draws
  de texto carregam as UVs no registrador que o `FixedKey` deles aponta.
- Por que é só hipótese: nenhum log traz `a.regs`, `a.decode`, `fk.tex[0]` nem as UVs
  montadas do draw do filme. O quad submetido é `{x,y,z,rhw; color; u,v} × 4`
  (`graphics_cinematic.cpp:106-190`, `Vertex` de 28 bytes) — as UVs EXISTEM nos vértices
  do jogo; o que não se sabe é se chegam ao `oT0`.
- **Morto nesta família:** no caminho fixed-function, stage com `ColorOp <= 1` (`shaders.cpp:890`,
  `if (f[0] <= 1) break;`) nem amostra a textura — `cur` fica `v0` = cor difusa
  `0xFFFFFFFF` (branca), não preta. No caminho programável, `mode 0` dá
  `t0 = float4(0,0,0,1)` (`shaders.cpp:415`) — preto, mas só vale se `sh.prog = 1`,
  que também não é logado. O §6 loga `prog` + `mode0` para separar os dois caminhos.

### 5.3 Hipótese viva nº 2 — estado por draw não logado (tudo em `PsoKey` / `Assembled`)

Cada um destes produziria exatamente "nada desenhado" com `pipe=1`:

- `wmask = 0` (`KeyBlend`, `vulkan.cpp:788-797`): color writes desligadas pelo jogo.
- Depth fail: `zen=1` + `zfunc` incompatível com o `z/rhw` do quad (`KeyDepthStencil`,
  `vulkan.cpp:2955-2975`; `oPos.z` pré-transformado = `rhw.z`, `shaders.cpp:748-756`).
- Stencil fail (`sten`, `sfunc`, `vulkan.cpp:2955-2975`).
- Alpha test `NEVER` (`alphatest`, `shaders.cpp:483-490`, via `misc.x/y` de
  `FillSurfaceConstants`, `vulkan.cpp:834-835`).
- `draw_count = 0` / topologia errada (`Assembled`, `vertex.h:36-50`).

Nenhum deles é logado hoje — nem para o filme, nem para o texto. O §6 loga todos.

### 5.4 Divergência Vulkan × D3D12 checada e DESCARTADA como causa

O backend D3D12 marca `sh.quad = count <= 6 && !ZEnable && !points` (`d3d12.cpp:2393`,
`kQuadVertices = 6`, `:2385`) e aplica `QuadHlsl` ao VS e ao PS (`:2432`, `:3259`); o
`ClassifyShaders` do Vulkan (`vulkan.cpp:757-762`) **não tem `quad` em lugar nenhum**
(grep `quad|Quad` no arquivo só acha comentários de diagnóstico). É uma divergência
real — mas ela afeta TODOS os quads igualmente (texto e HUD inclusos), e o texto
renderiza. Logo não explica filme-preto/texto-visível. É gap de fidelidade
(esticagem/filtragem em target upscalado), não causa de preto. Nenhum fix proposto aqui.

## 6. Diagnóstico v10 proposto (só log, sem mudança de comportamento)

Objetivo: produzir, no mesmo present, o par (filme, quad que funciona) com os MESMOS
campos, mais os handles que fecham a troca de view. Três linhas, todas em
`android/native/vulkan.cpp`, com amostragem por endereço como a v8 (novo slot 7 —
estender `seen[7]` para `seen[8]` em `SampleMovieAddr`, `:2739-2766`).

### 6.1 Estender a linha `movie: draw` (Draw, ~:3065-3079) com o estado do draw

Acrescentar, no branch `if (stages.movie0)` existente (antes do `Set`, exceto `view`/`set`
— ver 6.2): `prog=%d pretrans=%d topo=%u verts=%u idx=%u regs=%04X decode=%016llX
fktex0=%u ff0op=%u ff0a1=%u ff0a2=%u mode0=%u blend=%u/%u/%u/%u wmask=%x zen=%u zf=%u
zw=%u sten=%u at=%u ref=%u afunc=%u` — fontes, todas disponíveis ali:
`sh.prog`, `a.pretransformed`, `a.topology`, `a.draw_count`, `a.index_count`, `a.regs`,
`a.decode`, `sh.fk.tex[0]&3`, `pk.ff[0][0..2]`, `pk.tex_modes&0x1F`, `k.blend/k.src/k.dst/
k.op/k.wmask`, `k.zen/k.zfunc/k.zwrite`, `k.sten/k.sfunc`,
`SimpleState(s,kMAlphaTestEnable)`, `SimpleState(s,kMAlphaRef)&0xFF`,
`CmpIndex(SimpleState(s,kMAlphaFunc))`. (`k` é o `PsoKey` de `BuildPipelineKey`, `:2980`.)

### 6.2 Linha do par — o quad que funciona, no mesmo present

Após `VkDescriptorSet set = Set(stages.view, samplers);` (`:3116`), quando
`g_movie_in_present` for verdadeiro NESTE present, este draw NÃO for o do filme, e
ainda não houver amostra de par neste present: se `stages.info[0].kind != kTexNone`
(um texture real ligada no stage 0 — `kTexNone = 0`, `shaders.h:11`), logar
`movie: pair` com EXATAMENTE os mesmos campos do §6.1 + `draw=%u view=%016llX
set=%016llX` (`stages.view[0]`, `set`), e as UVs montadas do §6.4. Gate: primeira
ocorrência por present + `SampleMovieAddr(g_last_movie_addr, kMoviePair)` (slot 7
novo, throttle 2 s por endereço, como os demais). A linha `movie: draw` ganha também
`view=%016llX` (disponível ali) e, na mesma linha do par, o `set=` do filme sai numa
segunda amostragem após o `Set` — ou, mais simples, o `movie: draw` passa a ser
logado DEPOIS do `Set` (`:3116`), com `set=%016llX` junto. Volume: ~1 linha / 2 s
por endereço de filme, igual aos demais pontos da v8.

### 6.3 Handles no upload — fecha a troca de view com número

No branch `d.width == 1024 && d.height == 512` de `BindGuestTexture` (`:2866-2888`),
junto ao `movie: guest raw` existente (mesmo gate `SampleMovieAddr(d.data, kMovieRaw)`):
acrescentar `img=%016llX view=%016llX` de `t.img.image` / `t.img.view`. Comparação:
`view` do §6.1/§6.2 == `view` do upload → troca de view MORTA por número;
diferente → causa provada (reabrir a busca no cache — o §3 diz que não há caminho).

### 6.4 UVs montadas — o teste direto da hipótese nº 1

No mesmo ponto do §6.2 (filme E par), extrair as UVs do `Assembled` com o padrão já
existente em `UnitTexcoords` (`vulkan.cpp:640-660`): registrador `r = 9 + (fk.tex[0]&3)`;
se `(a.regs>>r)&1` e `a.elements[r].format == DXGI_FORMAT_R32G32_FLOAT`, ler até 4
vértices de `a.buffers[e.buffer].src + v*stride + offset` e logar
`uv=(%.4f,%.4f)x4`; senão logar `uvreg=absent`. Opcional, mesmo ponto: `z/rhw` do
vértice 0 a partir do elemento do registrador 0, se o formato for
`R32G32B32A32_FLOAT` (`z0=%.3f rhw0=%.3f`) — decide o depth-fail junto.
Se `a.vertices` não estiver vazio (caminho convertido), ler dele no layout
`vertex_count × nregs × 4` (`vertex.h:36`) em vez de `a.buffers[].src`.

### 6.5 Tabela de decisão do próximo log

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

### 6.6 Volume e procedimento

~3 linhas / 2 s por endereço de filme no pior caso (mesma ordem da v8). Procedimento
do teste: o mesmo da v7/v8 — intro + menu 1–2 min, fechar limpo, exportar o log.
Não mexer em `touch.cpp` / `input.cpp` / `main.cpp`; nenhuma mudança de comportamento.

## 7. Não feito / não propor

- Nenhum fix — não há causa provada; forçar `linear`, trocar sampler, recriar view ou
  reescrever o upload seria chute.
- O caminho `QuadHlsl` ausente no Vulkan (§5.4) NÃO é fix desta investigação: não
  explica o sintoma e mexeria em todos os quads.
- RenderDoc: só se a tabela do §6.5 cair na última linha (tudo igual e preto).
