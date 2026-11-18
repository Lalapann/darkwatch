# Darkwatch-Android v7 — investigação do vídeo: perda DEPOIS do upload

**Data:** 16/11/2026 ~00:30 -03 (investigação; sem build, sem mudança de código)
**Escopo:** só o render do filme (`movies/intro.sfd` + `movies/mainmenu.sfd`, mesmo caminho).
**Log:** `~/workspace/user/files/darkwatch_xbe-session_001_35_ojnw.log` (522 linhas, lido integralmente).

## Resumo executivo

- **Nenhuma causa PROVADA no código com fix pequeno existe.** Não há fix para o engenheiro
  aplicar nesta fase — e há duas hipóteses que pareciam fortes e MORRERAM com prova
  (colisão com target, §1; conversão YUV errada, §2).
- O que está provado: bind OK, upload OK (quadros frescos), quad submetido, UVs dentro
  do frame, layout do descritor OK, sem falha de pipeline no log. A perda está depois
  do upload — no conteúdo dos pixels decodificados OU no sample/draw do quad.
- **Achado novo e importante:** o log da v4 é cego depois de 11,288 s — os caps
  `LOG_FIRST` (bind 16, upload 4, quad 1×) se esgotam no intro. O fundo do menu
  (`mainmenu.sfd`, a partir de ~41,7 s) é **inobservável** neste log. O diagnóstico
  da v7 (§6) remove essa cegueira e mede os pixels decodificados, que é o número
  que separa as duas causas restantes.

## 0. O log, relido integralmente — e os caps que cegam a v4

- `movie: bind` — 16 linhas, todas entre 11,039 e 11,288 s. É EXATAMENTE o cap do
  `LOG_FIRST(16, ...)` (`android/native/vulkan.cpp:2806`). Nenhuma linha de bind depois
  disso existe — não porque o bind parou, mas porque o cap esgotou no intro.
- `movie: guest upload` — 4 linhas (11,039–11,155 s), cap `LOG_FIRST(4, ...)`
  (`vulkan.cpp:2770`). Sigs mudando a cada quadro: `3471BC55D9D87C33 → 118CCCDE3727B0CE
  → 40C71EB02368C79A → 1B2907D0A334F962`.
- `movie: quad submitted 640x480 fullscreen=1` — 1 linha, 11,039 s. O log é
  `static bool logged_movie_quad` (`android/src/game/graphics_cinematic.cpp:128-135`):
  só o PRIMEIRO quad da sessão loga. O quad do fundo do menu nunca logaria, mesmo
  que fosse submetido.
- Consequência: **nada neste log prova ou refuta o caminho do `mainmenu.sfd`**
  (threads do filme reabrem `movies2.pck` às 41,702 s e `movies3.pck` às 55,452 s, mas
  não há nenhuma linha `movie:` depois de 11,288 s). O intro e o menu continuam
  sendo o mesmo caminho no código — mas só o intro tem evidência de log.
- Sem nenhuma linha `movie: target upload` → `BindTargetTexture` nunca rodou para a
  textura 1024×512 (consistente com `as_target=0`).
- Sem nenhuma linha de falha de pipeline / draw skipped no log inteiro.
- Sessão termina às 150,720 s com `vulkan: new surface (lost)` (app em background/fechado).

## 1. Bind e target — hipótese da v4 MORTA (confirmado)

- Bind (`vulkan.cpp:2781-2813`): `stage=0 data=82EA3080 fmt=0x06 1024x512 depth=1
  cube=0 target=0 target_gw=0 target_gh=0 as_target=0` em todas as 16 linhas.
  Nenhum target no endereço, `as_target=0` sempre. A colisão com target obsoleto
  NÃO existe; o check de dimensões NÃO deve ser aplicado (a divergência D3D12×Vulkan
  na chave nem se aplica a textura de cor — `d3d12.cpp:2290` usa a mesma chave
  só-endereço que o Vulkan para cor).
- O `Describe` passa: a textura chega ao stage 0 como textura guest. O mecanismo de
  lista de estados do jogo (`sub_001E80CF` → `[0x4DF1C0]/[0x4DF1C4]`) funciona — o
  host vê a textura, logo o `D3DDevice_SetTexture` (ou equivalente) acontece.

## 2. `DecodeLevel` e o formato 0x06 — conversão YUV errada MORTA

- `fmt=0x06` é **`A8R8G8B8`** (32-bit), NÃO YUY2 (`third_party/XboxXBERecomp/runtime/gpu/
  texture.cpp:24-58`, tabela `kFormats`: `{0x06, {"A8R8G8B8", 32, true, ...}}`).
  YUY2 é `0x24`, UYVY é `0x25`. **Nenhuma conversão YUV acontece para a textura do
  filme** — o CRI já converte YUV→BGRA32 na CPU antes (`sub_001FE01C`, ver §3).
- `DecodeLevel` (`texture.cpp:323-410`) para `0x06` faz `memcpy` de 4 bytes por texel
  (`Texel`, case `0x06: std::memcpy(o, p, 4)`). Não há conversão que possa produzir
  preto a partir de dados coloridos — salvo o branch linear × swizzled (§4).
- O caminho D3D12 do PC (`d3d12.cpp:2148-2171`, `UploadTexture`) chama o **mesmo**
  `DecodeLevel` com os mesmos argumentos. Não há divergência PC×Android na decodificação.
  (Premissa adotada da tarefa: o PC mostra o filme. Não achei evidência direta de
  teste visual do filme no PC nos docs do workspace — só o hook `DarkwatchFitMovie`,
  que prova que o quad é submetido no PC, não que a textura aparece. Se a premissa
  estiver errada, o §4 ganha força.)

## 3. O que o CRI escreve — provado no código gerado

- `sub_001EE948` (`x86_recomp.61.cpp:7285`) é next-power-of-two: `f(640)=1024`,
  `f(480)=512`. A textura é criada uma vez por `sub_001EEBAF` via `sub_001222C0`
  (1024, 512, `0x20`, `0x504`); o struct guarda POT-width em `+0x0C` (1024) e
  POT-height em `+0x10` (512).
- `sub_001FE01C` (`x86_recomp.63.cpp:9871-9934`): Lock → `sub_00301100` com pitch
  `[esi+0x0C]*4` = **4096** (largura POT × 4 bytes) → cópia/conversão CRI
  (`sub_00300A70` → `sub_0030C810`, stride de fonte `2*width` = 16-bit/px) → Unlock.
  O CRI escreve **linearmente, 640 px por linha, pitch 4096**, BGRA 32-bit, no buffer
  travado — que é a própria memória `d.data` (o `Lock2DSurface` original do XDK,
  `sub_0034B7E0`, devolve ponteiro para os dados da textura com pitch linear;
  não há `Unlock` HLE que converta nada — o Unlock roda o código original do XDK).
- Ou seja: **a memória guest contém dados LINEARES** (a menos que a rotina interna de
  cópia do CRI faça swizzle no destino — as rotinas lidas, `sub_0030CBC0/CBE0/CD00/
  CD20`, são só setters de campos de struct; o loop de pixel não foi isolado, mas
  nada nele indica endereçamento Morton).

## 4. Linear × swizzled — a hipótese que SOBRA, mas NÃO explica tela preta

- `Describe` (`texture.cpp:272-300`): para `fmt=0x06` (`swizzled=true`), `d.linear`
  só é `true` se o campo `Size` (header+16) for diferente de zero. Texturas criadas
  por `CreateTexture` têm `Size=0` (o campo `Size` com pitch é de *surface*,
  tipo `0x50000`); a textura do filme é tipo textura (`0x40000`). Logo o caminho
  quase certo é **`d.linear=false` → `DecodeLevel` lê com unswizzle Morton**
  (`Deposit(x,mx)|Deposit(y,my)`), enquanto o CRI escreveu linear.
- **Mas a simulação matemática prova que isso NÃO dá tela preta.** Simulei o
  `DecodeLevel` swizzled exato (mesmos `SwizzleMasks`/`Deposit`, textura 1024×512,
  pitch linear 4096, frame 640×480) — `/tmp/morton_sim.py`:
  - frame todo branco (255): região visível decodificada tem **média 159,4/255,
    só 37,5% de pixels pretos**;
  - frame escuro realista (barras pretas 64/66 + cena cinza 60 + bloco claro 220):
    **média 39,5/255, 53,3% pretos** — imagem escura e embaralhada, mas com estrutura
    visível, não preto uniforme.
  - O unswizzle de dados lineares embaralha em blocos (preserva localidade em
    múltiplas escalas); não apaga a imagem.
- Conclusão: **o mismatch linear×swizzled, se existir, produziria imagem embaralhada
  e visível — não o preto uniforme relatado** (tela preta no intro + fundos pretos
  nos prints de menu). Ele NÃO é a causa primária do preto. (E, sendo código
  compartilhado com o D3D12, também existiria no PC.)
- Restrição: o `Size` da textura não foi provado a partir da construção do header
  (o criador `[0x4DF1F8]` não foi identificado — é um slot da tabela de funções do
  device, zerado em `sub_001179E0` e preenchido em outro lugar). O diagnóstico da
  v7 (§6.1) loga `d.linear` e fecha isso com uma linha.

## 5. Sampler / descritor / layout / shader / UVs — lidos, sem defeito visível

- **Layout** (`vulkan.cpp:2714-2748` `UploadTexture`, `2750-2779` `BindGuestTexture`):
  upload termina com `Transition(..., SHADER_READ_ONLY_OPTIMAL)`; o bind também
  transiciona para `SHADER_READ_ONLY_OPTIMAL` antes de devolver a view; o descritor
  é escrito com `VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL` (`Set`, `vulkan.cpp:2100`).
  Tudo no mesmo command buffer, em ordem — cópia antes do draw. Sem defeito.
- **Descritor** (`Set`, `vulkan.cpp:2100-2151`): cache por frame pelo hash de
  (views, samplers). A view da textura do filme é estável entre frames (o `Tex` é
  cacheado por chave em `textures_`), então o mesmo set é reutilizado — mas ele
  referencia a IMAGEM, cujo conteúdo a cópia atualiza antes do draw. Não há
  mecanismo de stale-view aqui. (Recriação de imagem geraria view nova → hash novo.)
- **Sampler** (`StageSampler`, `vulkan.cpp:2375-2420`): construído dos estados TSS do
  jogo (mag/min/mip/address); `minLod = min(MaxMipLevel, levels-1)`,
  `maxLod = mip ? NONE : minLod`. Nada específico do filme; nada que force preto.
  `stages.levels` vem de `d.levels` (1 se `Size!=0`, senão bits 16-19 do Format).
  Em magnificação (quad 640×480 → tela 2340×1080) o LOD é 0 de qualquer forma.
- **UVs** (`sub_001FE063`, `x86_recomp.63.cpp:9936-10193`): vértices XYZRHW
  (0,0)-(W,H), cor `0xFFFFFFFF`, `u = 640/1024 = 0,625`, `v = 480/512 = 0,9375`
  (frame/POT, provado: `[arg3+8]/POT([esi+0x0C])`, `[arg3+0x0C]/POT([esi+0x10])`,
  com `arg3` = info (640×480) e `esi` = struct da textura (1024×512)).
  `DarkwatchFitMovie` (`graphics_cinematic.cpp:106-190`) só ajusta dentro de [0,1]
  (fullscreen: escala x/y; com `movie_aspect_fit` e barras 64/66 do intro, v fica
  em [0,125, 0,809]). **UVs caem dentro da área 640×480 do frame. Descartado.**
- **Shader do quad**: pixel shader gerado por `PixelHlsl`/`TexUv`
  (`shaders.cpp:386-392`): `if (t.rect) uv /= texsize` — `t.rect = d.linear`
  (`vulkan.cpp:2798`). Como `d.linear` é quase certamente `false` (§4), não há
  divisão; as UVs normalizadas são amostradas como estão. O `TexUv` divide por
  `texsize=(1024,512)` SÓ se `rect` — se `rect` fosse `true`, as UVs virariam
  (0,0006, 0,0018) e o quad mostraria só o texel do canto superior esquerdo (preto,
  pelas barras do intro) — **é o único mecanismo lido que prevê preto uniforme**,
  mas ele exige `d.linear=true`, que contradiz o formato `0x06`, a criação como
  textura e as UVs normalizadas do jogo. Fica como hipótese secundária, a ser
  morta pelo log de `d.linear` (§6.1).
- **Pipeline**: `Draw()` (`vulkan.cpp:2891-2985`) retorna cedo só em `Assemble` /
  `pipe==NULL` / `GlowComposite`; nenhuma dessas linhas aparece no log e não há
  `pipeline creation failed`. O `GlowComposite` não dispara para o quad do filme
  (`stages.gw[0]==0` para textura guest → `continue`). O vértice pré-transformado
  (`FixedVertexHlsl`, `shaders.cpp:750-752`: `oPos=(x, y, z/surf.z, 1/rhw)`) é o
  mesmo caminho dos menus/HUD, que renderizam — provado por uso.
- **Draw posterior cobrindo o quad (item 4)**: não há log por draw, então a ordem
  dentro do frame não é observável neste log. No código, nada indica um clear ou
  quad fullscreen preto depois do quad do filme no mesmo frame: o fade do intro
  duraria ~1-2 s, não os ~27 s do intro (11,039–38,235 s); o fundo do menu é
  contínuo. As bordas cinemáticas (`DarkwatchHideCinematicBorder`) cobrem só as
  barras superior/inferior, não a tela toda. O `DrawFrame` (present,
  `vulkan.cpp:3230+`) faz blit da backbuffer para a swapchain com letterbox sobre
  preto — é o mesmo caminho dos menus/3D, que funcionam. Item 4 improvável, mas
  só o log de ordem de draws (§6.3) o fecha.

## 6. Decisão: item 5 + o diagnóstico do próximo nível (v7, só log)

### 5. O `movie: bind ... describe failed header=00000000` às 0,822 s — RUÍDO DE BOOT

- `header=00000000` significa `s.textures[stage]==0` — **nenhuma textura ligada**,
  não um header inválido do filme (`BindTexture`, `vulkan.cpp:2791-2795`: o log
  dispara no branch `!s.textures[stage] || !Describe(...)`).
- Às 0,822 s o jogo ainda está em init (CreateDevice 0,653 s; .pck abertos 0,786–
  0,801 s; vertex shaders 0,772–0,778 s) — os primeiros draws acontecem com os
  stages vazios e cada draw chama `BindTexture` nos 4 stages. São 4 linhas = cap
  `LOG_FIRST(4)`, uma por stage, uma vez.
- Às 11,039 s os MESMOS stages ligam a textura do filme com sucesso. **Sem relação
  com o filme. Não investigar.**

### 6. Diagnóstico v7 (build diagnóstica, sem mudança de comportamento)

Três pontos, todos em `android/native/vulkan.cpp` (salvo o 6.4). O número que
decide tudo é a **média/luminância do frame decodificado** (§6.2).

#### 6.1 Bind: logar `linear/pitch/levels` e des-cegar o menu

- Em `BindTexture` (`vulkan.cpp:2806-2810`), estender a linha `movie: bind` com
  `linear=%d pitch=%u levels=%u` (campos de `d`: `d.linear`, `d.pitch`, `d.levels`).
  Mata a hipótese `rect` (§5) com uma linha: `linear=0` → `rect=false` → sem divisão
  de UV; `linear=1` → a hipótese volta a valer e o fix é outro.
- Trocar o `LOG_FIRST(16)` por **primeiro bind por endereço `d.data` distinto**
  (conjunto estático pequeno, cap 8 endereços): o intro usa `82EA3080`; o menu pode
  usar outro endereço — hoje ele é invisível. Logar também o primeiro
  `guest upload` por endereço (hoje o cap de 4 morre no intro).

#### 6.2 Upload: estatísticas do frame decodificado E dos bytes crus

- Em `UploadTexture` (`vulkan.cpp:2714-2748`), dentro do loop de níveis, quando
  `d.width==1024 && d.height==512 && l==0 && f==0`, após o `DecodeLevel`:
  calcular sobre `px` (BGRA decodificado, `row_pitch`): **média de R, G, B; fração
  de pixels com luma < 8; primeiros 16 bytes em hex**. Logar com `LOG_FIRST(4)`
  (um por upload, para ver a evolução quadro a quadro):
  `movie: decoded data=%08X meanR=%.0f meanG=%.0f meanB=%.0f black=%.2f head=...`
- Em `BindGuestTexture` (`vulkan.cpp:2750-2779`), antes do `UploadTexture`, sobre
  os bytes crus do guest (`p`, `TotalSize(d)` bytes): **média dos bytes + primeiros
  16 bytes em hex**, mesmo gate e mesmo cap:
  `movie: guest raw data=%08X mean=%.0f head=...`
- Estes dois números separam as causas restantes sem ambiguidade (ver §6.5).

#### 6.3 Draw: estado do draw do quad + ordem no frame

- Em `Draw()` (`vulkan.cpp:2891-2985`), após o `BindStageTextures`, quando o stage 0
  ligou a textura 1024×512 como guest, logar com `LOG_FIRST(4)`:
  `movie: draw pipe=%d vhash=%016llX phash=%016llX min=%u mag=%u mip=%u addrU=%u addrV=%u vp=%d,%d,%d,%d scissor=%d draw=%u/%u`
  onde: `pipe` = pipeline criado (0/1); `vhash/phash` = `sh.vh/sh.ph`; min/mag/mip/
  addrU/addrV = estados TSS do stage 0 (`s.tss[0]`); `vp` = `s.viewport`;
  `scissor` = `s.scissor_count`; `draw=%u/%u` = índice deste draw no present e total
  de draws do present (contador por present, zerado no `Submit`/present — o contador
  é o que fecha o item 4: se o quad é o draw 1 de 40 e há draws fullscreen depois,
  a cobertura volta a valer).
- Logar também os early-returns do `Draw()` para este caso (pipe nulo,
  `GlowComposite`, `!draw_rt_ && !draw_ds_`) — hoje um draw descartado é silencioso.

#### 6.4 Quad do menu: logar o segundo quad

- Em `DarkwatchFitMovie` (`android/src/game/graphics_cinematic.cpp:128-135`),
  trocar o `static bool logged_movie_quad` (só o primeiro quad da sessão) por
  log do primeiro quad de cada valor de `fullscreen` (intro `fullscreen=1` e menu
  `fullscreen=0`): prova se o quad do fundo do menu é submetido.

#### 6.5 Tabela de decisão do próximo log

| O que o log mostra | Conclusão | Próximo passo |
|---|---|---|
| `decoded` mean alto (>40) + `guest raw` alto | Pixels decodificados bons; perda no sample/draw/present | Investigar shader/sampler/descritor do quad (§6.3) ou captura RenderDoc |
| `decoded` mean ~0 + `guest raw` alto | `DecodeLevel` destrói o quadro (mismatch linear×swizzled provado) | Fix direcionado: decodificar esta textura como linear (desenhar com a prova em mãos; precedente de quirk por textura existe em `CreateTexture`, `kDwDecodeDxtOnCpuAlways`) |
| `decoded` mean ~0 + `guest raw` ~0 | O CRI escreveu preto (ou escreveu noutro buffer) | Investigar `sub_001FE01C` em runtime: ponteiro travado + pitch retornado pelo Lock |
| `bind linear=1` | Hipótese `rect` viva: UVs divididas por (1024,512) → canto preto | Fix: tratar a amostragem desta textura como normalizada (ou confirmar por que o jogo a trata assim) |
| Nenhum bind/quad do menu mesmo após 6.1/6.4 | O filme do menu nunca liga (falha distinta do intro) | Investigar o player do menu (`sub_001EEB26`, flag `+0x28`) |
| Quad é draw 1 de N com draws fullscreen depois | Cobertura por draw posterior | Identificar o draw que cobre (logar o tipo/prim de cada draw do frame) |

## 7. O que observar no próximo log do S23

1. `movie: bind ... linear=0/1 pitch=... levels=...` — fecha `rect` (§6.1); e binds
   com outro `data=` além de `82EA3080` (menu).
2. `movie: decoded ... meanR/G/B + black=` e `movie: guest raw ... mean=` — o par
   que decide entre decode e downstream (§6.2).
3. `movie: draw ...` — shader/sampler/viewport/scissor do quad + posição no frame.
4. `movie: quad submitted ... fullscreen=0` — prova que o fundo do menu é submetido.
5. Procedimento do teste: jogar 1–2 min passando pelo intro E pelo menu, fechar o
   jogo, exportar o log (os caps antigos cegavam o menu; a v7 remove isso).

## 8. Não feito / não propor

- O check de dimensões no `BindTexture` (candidato da v4): morto (§1). Não aplicar.
- Reescrever o upload de texturas ou o `DecodeLevel`: sem prova, não.
- Fix pela metade no `DecodeLevel` (ex.: forçar linear para `0x06`): quebraria as
  demais texturas `A8R8G8B8` do jogo, que decodificam certas hoje. Só após o §6.2
  provar que o decodificado é preto com o cru claro.
- Nada de input, cheats, HD UI, GTAO ou outros limites (fora de escopo, não tocado).
