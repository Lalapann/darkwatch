# Darkwatch — investigação da POEIRA/FUMAÇA DESLOCADA (v23)

**Data:** 16/11/2026 ~18:30 · **Método:** leitura do código do host + decompilação Ghidra do XBE (3 dumps) + logs das sessões 10/16/23
**Status:** READ-ONLY — nada foi modificado, nada foi buildado, nada entregue ao usuário.
**Relato do usuário ao vivo (16/11 ~15:51, jogando a v23):** "A poeira que deveria estar no trem, na lateral do trem, tá tudo na esquerda, a imagem tá torcida" / "A poeira que era pra estar onde o cavalo anda não tá, tá pro lado também" / "Ou seja, tá torcida a imagem também, então revisa aí esses efeitos aí que a poeira a fumaça". Ou seja: poeira e fumaça são desenhadas na POSIÇÃO ERRADA — deslocadas sistematicamente para o lado/esquerda, como se a camada de efeitos estivesse torcida em relação à cena.
**Fora de escopo desta investigação (não re-investigado):** a MANCHA BRANCA ao mirar (objeto 3D em primeiro plano, `v23-white-duplicate.md`) e o D955F (provado desligado na v22, `effect: attenuated 0` na sessão 23).

## Resumo executivo

1. **O sistema de partículas foi identificado por completo.** Poeira/fumaça são **billboards camera-facing** construídos por `sub_001C6AEE` (5 vértices por partícula — centro + 4 cantos, leque de 4 triângulos, até 0x200 partículas por chamada) e submetidos por `sub_001C7992`, despachados por `sub_001BA58D` (emissores, passo 0x400) e por `sub_001CB998` (lista de geometria do mundo, 2 passes). Existe ainda um segundo caminho, **volumétrico**: `sub_001EF4CC` varre uma GRADE 3D de pontos (3 loops aninhados), testa cada ponto contra o frustum (`sub_001EE965`) e desenha um por um com a transformada de câmera — esse é o candidato natural para nuvem de poeira/fumaça grande.
2. **ACHADO NOVO E PROVADO NO CÓDIGO — a projeção das partículas IGNORA o offset da janela de visão (ox/oy) que a projeção do mundo INCLUI.** `sub_001CD874` (setup de câmera das partículas) lê da struct da câmera só `+0x70` (projX), `+0x74` (projY), `+0x80` (near), `+0x84` (far). `sub_00128AB0` (RW BeginUpdate, o mundo) lê os mesmos campos **mais `+0x78` (ox) e `+0x7c` (oy)** e os embute na matriz de projeção (`[2][0]=ox·projX`, `[2][1]=oy·projY`, `[3][0]=−ox·projX`, `[3][1]=−oy·projY`). Se ox/oy forem diferentes de zero, **toda a camada de partículas translada em relação ao mundo** — exatamente o sintoma relatado. É a ÚNICA diferença provada entre as duas projeções. **Não foi provado que ox/oy são ≠ 0 no single-player** — numa vista fullscreen normal eles deveriam ser 0. Candidato nº 1, mas depende de um diagnóstico.
3. **ACHADO NOVO — são DOIS globais de câmera diferentes.** As partículas leem a câmera do global `0x4DF1A0` (setado pelo attach do plugin de câmera, `sub_00117570`, limpo por `sub_00117540`); o mundo lê de `0x4DF160` (setado pelo RW BeginUpdate, `sub_00128AB0`, limpo por `sub_00128C10`). Se em algum momento apontarem para câmeras diferentes (transição de câmera, câmera de veículo/cinemática), a camada de partículas usa outra view/projeção que o mundo — deslocamento sistemático, e se as orientações diferirem, a camada fica "torcida". Candidato nº 2.
4. **O alargamento widescreen por si só NÃO explica.** O host alarga o aspect da câmera do jogador para 2.1667 (provado no log: `Player 1 camera …: aspect 2.1667`). Tanto o mundo (128AB0) quanto as partículas (1CD874) leem as janelas recíprocas `+0x70/+0x74` da struct da câmera — ou seja, AMBOS recebem os valores alargados. Só haveria mismatch se a câmera das partículas fosse uma cuja config NÃO está na lista `kConfigurations` do host (ex.: câmera de veículo/cinemática) — aí ela ficaria 4:3 enquanto o mundo é 2.1667, e as partículas seriam comprimidas horizontalmente para o centro (poeira da direita puxada para a esquerda). Candidato nº 3 — mas prevê compressão, não um deslocamento puro para a esquerda, e encaixa mal no caso do cavalo (poeira perto do centro, que quase não se moveria).
5. **"IMAGEM TORCIDA":** a geometria do mundo está correta nas fotos dele, e nenhuma matriz de projeção tem termo de cisalhamento (os off-diagonais são zero nas duas). "Torcida" é quase certamente a palavra dele para **a camada de efeitos desalinhada em relação à cena** — a poeira fora do lugar faz a imagem inteira parecer torcida. Uma rotação real da camada de partículas (candidato nº 2, câmeras diferentes) também leria como "torcida".
6. **Os logs NÃO veem os draws de partícula — ponto cego confirmado.** Em nenhuma das 3 sessões aparece textura menor que 256×256 no ghost log (a menor é 128×72, cadeia do bloom). Partículas usam textura pequena + depth-write ligado → nunca entram no `ghost: draw`. O log da v23 ainda não chegou, e mesmo quando chegar ele não vai identificar os draws de poeira com os diagnósticos atuais.
7. **Mortos por esta investigação:** bloom como causa da poeira (é fullscreen — deslocaria o mundo junto, não só a poeira); viewport/scissor/render-scale (viewport é full `0,0,640,480` no log, escala 4.5 uniforme para todos os draws); o hook `DarkwatchPowerViewProjection` (só age quando o power view do MoEExplode está ativo; inerte na poeira normal); o D955F (desligado, exonerado).

---

## 1. O sistema de partículas — o que é e onde vive

### 1.1 O construtor de billboards: `sub_001C6AEE` (VA 0x1C6AEE = `FUN_001b6aee`, Ghidra 0x1B6AEE)

- **Primeiro passo:** `FUN_001b6a04(...)` (render states) e `FUN_001b6a29(iVar6, 0, ...)` → `sub_001CD874` com `iVar6 = _DAT_004df1a0` (a câmera ativa do global de partículas) — monta view+projeção para o draw.
- **Loop:** até `uVar8 = param_2[0x12]` partículas (limitado a `0x200`), cada uma com **5 vértices** (`local_1a4` avança 0x2d = 45 floats = 5 vértices × 9 floats) e **12 índices** (leque de 4 triângulos em torno do vértice 0, o centro: `(0,1,2) (0,2,3) (0,3,4) (0,4,1)`).
- **Centro:** `local_18c/188/184 = *local_16c + *local_fc (+ param_1+0x204 se flag 1)` — posição do array do emissor (`param_1+0x3cc`) + offset (`param_1+0x3d0`) — depois transformado pela matriz `param_3` (se ≠ 0) e pela **matriz da câmera** `local_158 = *(câmera+4) + 0x10` (se flag 0x100). Ou seja: as posições são mundo, convertidas para espaço de câmera no momento do draw.
- **Cantos:** tamanho × rotação — `FUN_001be87a(local_50, &local_a4, 1.0 - fVar5, fVar7)` monta uma matriz de rotação (eixo + ângulo) e os 4 cantos são rotacionados por ela e depois pela matriz da câmera (`local_158`) no ramo flag 0x1000. Billboard clássico, orientado à câmera, com rotação no plano.
- **Cor/UV:** cor empacotada de 4 bytes aleatórios (`FUN_001cdd48` = rand, 8 chamadas por partícula); UVs interpolados de dois valores por uma constante (`_DAT_0047a120`) — sub-retângulo de atlas de textura.
- **Submissão:** `FUN_001b6a5e(0, 0, &DAT_004b0960, uVar8*0xc, uVar8<<2, 0, 2)` → `FUN_001be325` → `FUN_001bef40` / `FUN_001bde43` (draw) → `FUN_001b6a95` (limpeza).

### 1.2 A entrada geral: `sub_001C7992` (VA 0x1C7992 = `FUN_001b7992`)

`FUN_001b6a04` (states) → `FUN_001bd874(_DAT_004df1a0, 0, 0)` (câmera) → `FUN_001b6a5e` (draw) → `FUN_001b6a95`. **7 callers:** `FUN_001cb998` (×2), `FUN_001e60ea`, `FUN_001e6b58`, `FUN_001e7662`, `FUN_001e7801`, `FUN_001ec7df` — é a entrada genérica de render de primitivas/partículas, usada por vários sistemas.

### 1.3 O despachante de emissores: `sub_001BA58D` (VA 0x1BA58D = `FUN_001ba58d`)

Itera `*param_1 + 0x20` emissores (passo **0x400** bytes), e por emissor chama `FUN_001b6aee` (se `*(byte*)(iVar1+2) & 2 == 0`) ou `FUN_001ba076` (o outro caminho de partícula). Callers: `FUN_001bb579` (×3) e `FUN_001d056d` — callbacks de render do mundo. É aqui que a poeira do trem/cavalo é despachada, uma vez por frame, dentro do render do mundo.

### 1.4 O caminho volumétrico: `sub_001EF4CC` (VA 0x1EF4CC = `FUN_001ef4cc`)

O mais relevante para "nuvem de poeira/fumaça grande": **3 loops aninhados** (e4/ec/e8, contagens de `FUN_001cdd48` = rand) varrendo uma **grade 3D** — posição `local_e0 = local_d0 * param_1[9] + *param_1` (passo × índice + origem) — cada ponto é testado contra o frustum (`FUN_001ee965(param_2, &ponto, raio)`) e, se dentro, desenha com `FUN_001bd874(*(param_2 + 0x34), local_50, 0)` — **a câmera vem de `*(param_2 + 0x34)`, um campo do contexto de render, NÃO do global 0x4DF1A0** — e `FUN_001bde43(param_1[99], 0, 0)` (draw com o material/textura `param_1[99]`). Caller: `FUN_001f0099`. Se essa câmera de contexto (`param_2+0x34`) não for a câmera do jogador alargada, **toda a nuvem volumétrica** desloca.

### 1.5 O helper genérico: `sub_001BE3FD` (VA 0x1BE3FD = `FUN_001be3fd`)

`FUN_001bd874(param_1, param_3, 0); FUN_001be38a(param_2, param_4, 0);` — "seta câmera + desenha". Caller: `FUN_001be428`.

---

## 2. ACHADO Nº 1 — a projeção das partículas ignora ox/oy (PROVADO)

### 2.1 Layout da struct da câmera (RW camera)

| Offset | Campo |
|---|---|
| +0x04 | orientação (quaternion, via `FUN_000fd1e0` / `FUN_000fbf30`) |
| +0x14 | modo (2 = usa constante `DAT_00418cc4` no lugar de far) |
| +0x70 | projX — janela recíproca X (1/viewWindowX) |
| +0x74 | projY — janela recíproca Y |
| +0x78 | **ox — offset X da janela de visão** |
| +0x7c | **oy — offset Y da janela de visão** |
| +0x80 | near |
| +0x84 | far |

### 2.2 `sub_001CD874` — setup de câmera das PARTÍCULAS (Ghidra `FUN_001bd874`)

Verificado por grep no decompilado — os únicos offsets lidos da câmera são:

```
param_1 + 0x70   (1×)   projX
param_1 + 0x74   (1×)   projY
param_1 + 0x80   (3×)   near
param_1 + 0x84   (3×)   far
```

**`+0x78` e `+0x7c` NUNCA são lidos.** A matriz de projeção montada é (a menos da ordem exata das linhas, que o decompilador embaralha):

```
[ projX, 0,     0,                0 ]
[ 0,     projY, 0,                0 ]
[ 0,     0,     far/(far-near),  −far·near/(far-near) ]
[ 0,     0,     1,                0 ]
```

Centro da projeção em (0,0) — **assume janela de visão centrada**.

### 2.3 `sub_00128AB0` — RW BeginUpdate, o MUNDO (Ghidra `FUN_00118ab0`)

Verificado por grep — lê `+0x14`, `+0x70` (3×), `+0x74` (3×), **`+0x78` (2×), `+0x7c` (2×)**, `+0x80` (2×), `+0x84` (2×), e monta:

```
PTR_FUN_00492d00 = *(cam+0x70)                    // projX
PTR_DAT_00492d14 = *(cam+0x74)                    // projY
PTR_PTR_00492d20 = *(cam+0x78) * *(cam+0x70)      // ox·projX
PTR_PTR_00492d24 = *(cam+0x7c) * *(cam+0x74)      // oy·projY
_DAT_00492d30    = -(ox·projX)
_DAT_00492d34    = -(oy·projY)
z = (modo==2 ? DAT_00418cc4 : far) / (far-near)
w = -(z * near)
```

e chama `FUN_00333a20(0, view)` e `FUN_00333a20(1, proj)` — `SetTransform(D3DTS_VIEW)` e `SetTransform(D3DTS_PROJECTION)`. A projeção do mundo **inclui o offset**: `[2][0]=ox·projX`, `[2][1]=oy·projY`, `[3][0]=−ox·projX`, `[3][1]=−oy·projY`. (O mesmo layout aparece no host em `DarkwatchWorldProjectionMatches`, `graphics_camera.cpp:1014-1024`, que lê 6 floats de `raster+0x70`: x, y, ox, oy, near, far.)

### 2.4 Consequência

Se `ox ≠ 0` (ou `oy ≠ 0`) na câmera ativa, **a camada de partículas inteira translada em relação ao mundo** por `(ox·projX, oy·projY)` em espaço de clip — um deslocamento puro, sistemático, igual para todas as partículas, maior em X se ox for o termo dominante. É exatamente "tudo na esquerda / tudo pro lado". Em NDC, um ox de 0.1 com projX ≈ 1 desloca ~5% da largura da tela (≈ 32 px guest, ≈ 144 px no S23); ox de 0.3–0.5 daria o deslocamento grande que ele descreve.

**O que NÃO foi provado:** que ox/oy são ≠ 0 no single-player, no trem/cavalo. Numa vista fullscreen normal, a janela de visão é centrada e ox=oy=0 — e aí este mecanismo **não dispara**. Ele só dispara se o jogo (ou o alargamento do host) deixar um offset na janela — ex.: câmera de veículo, câmera de transição, viewport sub-retângulo, ou o setter da câmera computando ox a partir do aspect alargado. **É o candidato nº 1 pelo mecanismo, mas a premissa (ox/oy ≠ 0) precisa de prova.**

**Como confirmar/matar:** um diagnóstico v24 que logue, 1×/s em gameplay, `cam+0x70/74/78/7c/80/84` da câmera ativa (0x4DF1A0) e da câmera do mundo (0x4DF160) — se ox/oy forem 0 nas duas, o candidato morre; se forem ≠ 0, está provado e o fix é incluir ox/oy na projeção de 1CD874 (ou zerar ox/oy na câmera das partículas).

---

## 3. ACHADO Nº 2 — dois globais de câmera (PROVADO)

- **`0x4DF1A0`** — lido pelo código de partículas (`FUN_001b6aee`, `FUN_001b7992` via `FUN_001bd874`). Escrito por `sub_00117570` (`mov [0x004DF1A0], esi` — attach do plugin de câmera, chama um callback de `[0x4DF1EC]`), limpo por `sub_00117540` (`mov [0x004DF1A0], 0`). É chamado indiretamente (ponteiro de função — arquitetura de plugin RW), não por call direto.
- **`0x4DF160`** — lido pelo render do mundo. Escrito por `sub_00128AB0` (RW BeginUpdate: `_DAT_004df160 = param_2`), limpo por `sub_00128C10` (RW EndUpdate).

Se em algum momento os dois apontarem para câmeras diferentes — transição de câmera ao entrar no trem/montar no cavalo, câmera cinemática, câmera de veículo — **as partículas usam outra view/projeção que o mundo**. Se só a posição diferir, é translação; se a orientação diferir, a camada de partículas fica **rotacionada** em relação ao mundo — que é literalmente "torcida".

**Como confirmar/matar:** o mesmo diagnóstico v24 — logar os dois ponteiros 1×/s; se forem sempre iguais, morre; se divergirem no trem/cavalo, provado.

---

## 4. Candidato Nº 3 — aspect 4:3 nas partículas vs 2.1667 no mundo

O host alarga a câmera do jogador: `DarkwatchConfigurePlayerCamera` (`graphics_camera.cpp:878-950`) intercepta o setter da câmera e escreve `aspect = output_aspect` (2.1667 no S23, provado no log: `Player 1 camera 02C29630: aspect 2.1667 (authored zoom retained)`, 6 linhas nas sessões 10/16/23) — **mas só para configs em `kConfigurations`** (0x491668 full + as de split). Tanto o mundo quanto as partículas leem `+0x70/+0x74` da struct — então, para a câmera do jogador, **ambos recebem os valores alargados e não há mismatch**.

O mismatch só existiria se a câmera das partículas fosse outra (config fora da lista — ex.: câmera de veículo/cinemática): ela ficaria com projX/projY 4:3 enquanto o mundo é 2.1667. Aí uma partícula que deveria aparecer em guest-x teria `x' = 320 + (x−320)/1.625` — **compressão para o centro**: poeira à direita vai para a esquerda (bate com "tudo na esquerda" no trem, onde a poeira está à direita), poeira à esquerda vai para a direita. **Encaixe parcial:** no cavalo a poeira está no centro-baixo (cascos), onde a compressão quase não move nada — mas ele diz que ela "tá pro lado também". Por isso fica em nº 3, atrás dos dois mecanismos de translação pura.

**Como confirmar/matar:** o diagnóstico v24 (logar `cam+0x70/+0x74` das duas câmeras) — se forem iguais, morre.

---

## 5. Candidato Nº 4 — posição do emissor defasada (update, NÃO verificado)

A poeira do trem e do cavalo é emitida por objetos **em movimento**. As posições das partículas vêm dos arrays do emissor (`param_1+0x3cc` etc.), atualizados pela **simulação de partículas** — código que NÃO foi decompilado aqui (só o render). Se o update transformar a posição do emissor pela matriz do veículo **do frame anterior** (ou pela matriz errada), a poeira fica atrás do veículo — em espaço de tela, "pro lado", conforme o ângulo da câmera. É plausível para os dois casos (trem e cavalo são os dois veículos do jogo) e explicaria por que o sintoma aparece justo neles. **Não há nenhuma evidência de código para isto — é hipótese, não achado.**

**Como confirmar/matar:** decompilar a função de update das partículas (quem escreve `param_1+0x3cc`) + um diagnóstico que logue a posição do emissor vs a posição do veículo no mesmo frame.

---

## 6. Candidatos mortos

### 6.1 Bloom (morto para a poeira — segue suspeito da tela duplicada)

O bloom é um efeito fullscreen: downsample 640×480→64×64 e composite. Um UV/escala errado no composite deslocaria **a imagem inteira** (mundo + partículas juntos), não só a poeira. O usuário reclama da poeira fora do lugar com o mundo certo. Além disso o composite do bloom é invisível ao ghost log — alvo/UVs/timing desconhecidos (`v23-white-duplicate.md`). **Morto como causa da poeira; vivo como causa da tela duplicada.**

### 6.2 Viewport / scissor / render-scale (morto)

- Viewport: o host honra o viewport do jogo — `FillTransformConstants` (`native/vulkan.cpp:1043-1056`) monta `world×view×proj×viewport-matrix` com `sx=v.w/size.w`, `ox=(2·v.x+v.w)/size.w−1` a partir de `s.viewport`; `Draw()` seta scissor de `s.viewport × sc`. O log prova viewport full em gameplay: `vp=0,0,640,480` em todas as linhas ghost.
- Render scale: 4.500 constante nas sessões 16/23, aplicado uniformemente a **todos** os draws no backbuffer — não há mapeamento diferente para efeitos.
- `surf`: `FillSurfaceConstants` (`native/vulkan.cpp:958-961`) põe `surf.xy = guest size` (640×480) — consistente para todos os draws no backbuffer.
- Não há nenhum caminho no host que desloque só os draws de partícula.

### 6.3 `DarkwatchPowerViewProjection` (morto)

O hook está **dentro** de `sub_001CD874` (`generated/game/x86_recomp.56.cpp:17711`, no endereço 0x1CDA80, logo após `mov [esp+0x74], eax` — a cópia da janela recíproca Y para a stack) e escala `[esp+0x60]`/`[esp+0x74]` por `g_power_view.scale` — **só quando um power view do MoEExplode está ativo** (`if (!g_power_view.frame …) return;`). Poeira/fumaça normal não passa por ele.

### 6.4 D955F (morto — já exonerado)

Desligado na v22, `effect: attenuated 0` disparou na sessão 23, mancha persiste. Não é o D955F.

---

## 7. "Imagem torcida" — o que a evidência sustenta

- **A geometria do mundo está correta** nas fotos dele (ele não reclama do mundo, só da poeira/fumaça). Nenhuma matriz de projeção tem cisalhamento: tanto 1CD874 quanto 128AB0 montam matrizes com off-diagonais zero.
- **"Torcida" = a camada de efeitos desalinhada.** Poeira que deveria estar no trem/cavalo e está toda para o lado faz a imagem inteira parecer torcida — o olho lê o desalinhamento entre as duas camadas como torção.
- Uma **rotação real** da camada de partículas em relação ao mundo só aconteceria pelo candidato nº 2 (câmeras diferentes, orientações diferentes) — possível, mas secundário.
- As observações anteriores da mesma família reforçam que é uma camada deslocada, não um frame torcido: **splats vermelho-marrom escuros flutuando no CÉU** (frame f_016, sessão 23) — decals de sangue no lugar errado; **uma nuvem grande de fumaça pendurada no céu** (8–16 s do vídeo da sessão 23). Poeira no chão que aparece no céu é deslocamento **vertical** também (oy ≠ 0, ou câmera errada, ou emissor defasado) — um offset só em X não põe fumaça no céu. Isso pesa a favor dos candidatos nº 1 (ox **e** oy) e nº 2 (câmera diferente), e contra o nº 3 (só comprime em X).

---

## 8. O que os logs mostram (e o ponto cego)

- **Ghost log não vê partícula nenhuma.** Em nenhuma das 3 sessões há textura < 256×256 no `ghost: draw` (a menor é 128×72, cadeia do bloom; 192×128, 9 linhas). A regra do ghost só loga draws 3D com textura ≥ 256×256 ou (depth-write off E zw=0) — partículas têm textura pequena e depth-write ligado. Nas sessões 16/23 o regex nem casou as linhas ghost (formato de timestamp), mas a contagem por `texwh` nas 3 sessões juntas confirma: **1195× 256×256, 174× 640×480, 88× 512×512, 18× 512×256, 9× 384×248, 9× 192×128, 4× 1024×1024, 3× 128×72 — zero texturas de partícula.**
- **O log da v23 ainda não chegou.** E mesmo quando chegar, os diagnósticos atuais (`fog:` 1×/s, `aim: on/off/draw`) não cobrem draws de partícula — o `aim: draw` só cobre draws pretransformed grandes + faixa do céu enquanto mira.
- **O trem é o nível de abertura** (M01, "The Wrong Train") — a poeira deslocada é visível desde o início do jogo, não é um caso raro de nível tardio.
- **Widescreen ativo e provado:** `aspect_ratio = 'auto'`, `Player 1 camera …: aspect 2.1667` (6 ocorrências nas sessões 10/16/23).

---

## 9. Ranking final

| # | Candidato | Mecanismo | Evidência | O que falta para provar/matar |
|---|---|---|---|---|
| 1 | **Projeção das partículas ignora ox/oy** | 1CD874 não lê `cam+0x78/+0x7c`; 128AB0 inclui — se ox/oy ≠ 0, a camada inteira translada (X e Y — explica poeira no céu também) | PROVADO no código (grep nos decompilados) | Logar `cam+0x70/74/78/7c/80/84` da câmera ativa no trem — se ox/oy = 0, morre |
| 2 | **Dois globais de câmera** | Partículas usam 0x4DF1A0 (attach do plugin), mundo usa 0x4DF160 (BeginUpdate) — se divergirem, view/projeção diferentes (translação e/ou rotação = "torcida") | PROVADO no código (escritas distintas) | Logar os dois ponteiros 1×/s — se sempre iguais, morre |
| 3 | **Aspect 4:3 nas partículas** | Câmera das partículas fora de `kConfigurations` → proj 4:3 vs mundo 2.1667 → compressão horizontal para o centro | Plausível; encaixe parcial (cavalo não encaixa bem) | Mesmo diagnóstico do nº 1 (comparar `+0x70/+0x74` das duas câmeras) |
| 4 | **Emissor defasado (update)** | Posição do emissor calculada com matriz do veículo defasada — poeira atrasa o trem/cavalo | Hipótese, sem evidência de código | Decompilar o update das partículas + logar emissor vs veículo |
| 5 | Bloom | UV/escala errados no composite | Deslocaria o mundo junto — morto para a poeira | — |
| 6 | Viewport/scissor/escala | Mapeamento guest→tela errado só para efeitos | Viewport full no log; escala uniforme — morto | — |

## 10. Próximo diagnóstico (o que pedir / o que buildar)

**Sem tocar no jogo, o que falta é UM diagnóstico (v24, a decidir pelo agente principal):** logar 1×/s em gameplay (e 1× ao trocar de nível), sem cap:

```
dustcam: world=0x%08X part=0x%08X ox=%.4f oy=%.4f projX=%.4f projY=%.4f near=%.2f far=%.2f
```

- `world` = `*(uint32_t*)0x4DF160`, `part` = `*(uint32_t*)0x4DF1A0`;
- `ox/oy/projX/projY/near/far` = `cam+0x78/+0x7c/+0x70/+0x74/+0x80/+0x84` da câmera das partículas (`part`).
- Uma sessão no trem (M01) com a poeira visível basta: se `world != part` → candidato nº 2 provado; se `ox` ou `oy ≠ 0` → candidato nº 1 provado; se `projX/projY` da câmera das partículas forem os de 4:3 enquanto o mundo é 2.1667 → candidato nº 3 provado; se os três forem limpos → sobra o nº 4 (update) e o próximo passo é decompilar o update das partículas.

**O que uma foto/vídeo do trem com a poeira à esquerda deve mostrar para confirmar:** a poeira visível na tela com o trem ao lado — para medir o deslocamento em pixels (guest) e a direção (só X? X+Y? compressão para o centro ou translação pura?). Uma foto do trem com a poeira **à esquerda do trem** + uma do cavalo com a poeira **ao lado dos cascos** permite distinguir translação (nº 1/2) de compressão (nº 3): na compressão, poeira dos dois lados do centro se aproxima do centro; na translação, tudo se move para o mesmo lado.

## 11. O que NÃO foi provado (declaração honesta)

- **O mecanismo do deslocamento não foi identificado com certeza a partir do código.** Os candidatos nº 1 e nº 2 são diferenças reais e provadas entre os dois caminhos de projeção/câmera, mas a premissa de cada um (ox/oy ≠ 0; câmeras divergentes) não foi observada em runtime — e em vista fullscreen normal ambas deveriam ser falsas. É perfeitamente possível que o culpado seja o nº 4 (update das partículas, que não foi decompilado) ou algo que só aparece no runtime do trem/cavalo.
- **A textura exata da poeira/fumaça não foi identificada** (nomes de textura estão nos .pck, não no XBE; e os draws não aparecem em nenhum log).
- **A nuvem de fumaça no céu e os splats no céu não foram ligados com certeza ao mesmo mecanismo** — é a leitura mais econômica (uma camada deslocada), mas podem ser efeitos distintos (ex.: uma nuvem de céu do jogo confundida com fumaça).
- **Não foi verificado se o trem/cavalo usam uma câmera diferente** (config fora de `kConfigurations`) — só o diagnóstico do item 10 responde.

## Apêndice — referências exatas

- `sub_001CD874` — VA 0x1CD874, Ghidra `FUN_001bd874` (0x1BD874). Setup de câmera das partículas. Hook `DarkwatchPowerViewProjection` dentro dele em 0x1CDA80 (`generated/game/x86_recomp.56.cpp:17711`).
- `sub_00128AB0` — VA 0x128AB0, Ghidra `FUN_00118ab0` (0x118AB0). RW BeginUpdate. Seta `0x4DF160`, `SetTransform(0)=view`, `SetTransform(1)=proj` (com ox/oy).
- `sub_00128C10` — RW EndUpdate, limpa `0x4DF160`.
- `sub_001C6AEE` — VA 0x1C6AEE, Ghidra `FUN_001b6aee`. Billboard builder (5 vértices/partícula, leque de 4 triângulos, máx 0x200).
- `sub_001C7992` — VA 0x1C7992, Ghidra `FUN_001b7992`. Entrada geral (7 callers).
- `sub_001BA58D` — VA 0x1BA58D, Ghidra `FUN_001ba58d`. Despachante de emissores (passo 0x400).
- `sub_001CB998` — VA 0x1CB998, Ghidra `FUN_001cb998`. Lista de geometria do mundo (chama 1C7992 2×).
- `sub_001EF4CC` — VA 0x1EF4CC, Ghidra `FUN_001ef4cc`. Efeito volumétrico em grade 3D (câmera de `*(param_2+0x34)`).
- `sub_001BE3FD` — VA 0x1BE3FD, Ghidra `FUN_001be3fd`. Helper "seta câmera + desenha".
- `sub_00117570` / `sub_00117540` — attach/detach do plugin de câmera; seta/limpa `0x4DF1A0`.
- Host: `DarkwatchConfigurePlayerCamera` (`android/src/common/graphics_camera.cpp:878-950`); `DarkwatchPowerViewProjection` (`:955-990`, inerte sem power view); `DarkwatchWorldProjectionMatches` (`:1014-1024`); `FillTransformConstants` (`android/native/vulkan.cpp:1043-1056`); `FillSurfaceConstants` (`:958-961`, `surf.xy` = guest 640×480).
- Dumps Ghidra: `/tmp/dw-dust.txt` (1046 linhas), `/tmp/dw-dust2.txt` (120), `/tmp/dw-dust3.txt` (687). Scripts: `/tmp/dw-scripts/DumpDust{,2,3}.java`. Projeto Ghidra: `/tmp/dw-ghidra/` (dw / default.xbe), Ghidra 12.2 headless, JDK Temurin 25.
- Nota de método: no DumpDust2, os endereços `001BE3FD/001EF4CC/001BDEC7/001BE325/001BDDBB/001BD6AE` foram passados como VA com −0x10000 e deram NOT FOUND — são endereços Ghidra já (nomes `FUN_001be3fd` etc. da lista de callers do DumpDust); o DumpDust3 corrigiu usando-os diretos.
