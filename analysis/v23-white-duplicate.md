# Darkwatch — investigação da MANCHA BRANCA ao mirar e da TELA DUPLICADA (v23)

**Data:** 16/11/2026 ~18:15 · **Método:** leitura do código do host + logs das sessões 10/16/23 + análise de pixels das fotos/vídeo
**Status:** READ-ONLY — nada foi modificado, nada foi buildado, nada entregue ao usuário.
**Correção do usuário que rege esta investigação (16/11 ~15:06):** o VERMELHO é normal (efeito de sangue do jogo, não é bug). Os problemas reais são DOIS: (A) a mancha BRANCA ao mirar — parte da imagem fica branca e impede mirar no inimigo; (B) a tela DUPLICADA — 2 imagens rolando uma por cima da outra. O D955F está provado desligado na v22 e a mancha persiste — não é o D955F. O bit da mira é 0x0080 (RightThumb / SIGHT MODE), não LT 0x4000 (que é granada).

## Resumo executivo

1. **A tela duplicada tem UM único mecanismo restante no log: o bloom.** Em TODAS as sessões (10, 16, 23), só existem DOIS consumidores de render target (rt=1): o A55F (D955F, desligado na v22) e o downsample do bloom (vhash `6300B8470C9AB3AB` / phash `431CEBE096577A6C`, 9–12 linhas por sessão). O bloom continua ATIVO na v22/v23 (o skip da v22 cobre só o par A55F). O composite final do bloom NÃO aparece em nenhum log (invisível para a regra do ghost: textura pequena + depth write ligado, provavelmente) — alvo, UVs e timing dele são desconhecidos. É o candidato nº 1 para as "2 imagens".
2. **O present pass está LIMPO.** `DrawFrame` desenha o backbuffer UMA vez (triângulo fullscreen, 3 vértices). Nenhum segundo draw, nenhum target velho apresentado junto. O shader de blit/filtro não duplica nada.
3. **O `Feedback()` está LIMPO.** Copia `t.img` → `t.fb` a CADA chamada (snapshot fresco). Só é usado quando um draw amostra o PRÓPRIO target que está desenhando — o bloom e o A55F amostram targets DIFERENTES, então o Feedback não está no caminho deles.
4. **A mancha branca é um OBJETO 3D em primeiro plano — PROVADO por pixel.** Ela OCLUI a cerca (os postes param na borda dela); a borda inferior-esquerda é uma ESCADA de pixels (aresta de triângulo rasterizada na resolução do guest 640×480); a textura tem veios cinza ramificados (mármore/pedra rachada); o centro é branco saturado (255,255,255). NÃO é um efeito fullscreen nem overlay 2D.
5. **A mancha branca NÃO passa pelo efeito vermelho — PROVADO por pixel.** Branco (255,242,241) sob o multiply vermelho (1, ~0.2, ~0.2) seria rosa (255,51,51). A arma (viewmodel) também é bem menos vermelha que a cena (G/R ≈ 0.64 vs 0.22 da cerca). Ou seja: a mancha e a arma são desenhadas num passo TARDIO (depois do efeito de sangue), ou com um shader que ignora o efeito.
6. **NOVO — a mira MOVE a câmera sim (refina o v23-rea).** O v23-rea provou que o ZOOM (FOV) não move a câmera. Mas a câmera em terceira pessoa é outra coisa: ao mirar, ela vai para o ombro (`ReadThirdPersonPose`: 2.5 unidades atrás do olho, 0.2 para cima, deslocada para o lado por `ShoulderSide` ±0.7, via `UpdateShoulderBlend`, ativo exatamente quando mira). O `SweepThirdPersonPose` varre a câmera contra paredes com a função do próprio jogo (0xBF198), mas só varre o CENTRO (esfera) — o near plane ainda pode entrar num objeto, e a varredura pode deixar a câmera colada numa superfície.
7. **A mancha branca NÃO foi identificada (qual textura/objeto).** Os nomes de textura não estão no XBE (estão nos .pck). O level é `M03_Cemetery`. O log da v23 (`aim: draw` + `fog:`) é o que identifica — e se não identificar, o passo seguinte é extrair a textura pelo endereço guest e olhar a imagem.

---

## 1. A tela duplicada — o que existe no log (PROVADO)

### 1.1 Só dois consumidores de render target em todas as sessões

Contagem de linhas `rt=1` por par de shader (vhash/phash):

| Sessão | A55F/CBAC (D955F) | 6300B847/431CEBE0 (bloom) |
|---|---|---|
| 10 (v20) | 54 | 12 |
| 16 (v21) | 58 | 9 |
| 23 (v22) | 53 | 9 |

Por textura (sessão 10): A55F amostra `83EC4000` (27×) e `83D98000` (27×) — os dois front buffers ping-pong; o bloom amostra `83569000` (3×), `8353A000` (3×), `8352E000` (3×), `83529000` (3×). **Nenhum outro draw amostra render target em nenhuma sessão.** Se a imagem duplicada é um composite de render target, ela SÓ pode ser o bloom (o A55F está desligado na v22 e a mancha persiste).

### 1.2 O bloom — o que o log mostra e o que ele esconde

A cadeia de downsample (sessão 10, ~101.3 s, um sample por segundo por throttle):

| draw | amostra (tex) | tamanho | viewport do draw | blend | depth |
|---|---|---|---|---|---|
| 265 | `83569000` | 640×480 | 0,0,384,248 | 1/1/1/32774 (ADD, src ONE, dst ONE) | off (zen=0 zw=0) |
| 266 | `8353A000` | 384×248 | 0,0,192,128 | 1/1/1/32774 | off |
| 267 | `8352E000` | 192×128 | 0,0,128,72 | 1/1/1/32774 | off |
| 268 | `83529000` | 128×72 | 0,0,64,64 | 1/1/1/32774 | off |

Tudo com o VS 2D genérico (`6300B8470C9AB3AB`, o mesmo do quad do filme) e o PS `431CEBE096577A6C`. São 3D draws (`pretrans=0`), no FIM do present (draws 265–268; nenhum `ghost: draw` com draw ≥ 269 em toda a sessão 10 — o downsample é a última coisa do present).

**O composite final NÃO está em nenhum log.** A regra do ghost só loga draws 3D quando (depth write off E zw=0) OU (textura ≥ 256×256). O composite amostra um target pequeno (≤ 320 de largura — ver `GlowComposite` abaixo) e, se tiver depth write ligado, é invisível para o ghost. O host SABE que ele existe: `GlowComposite()` (`native/vulkan.cpp:3598-3620`) detecta "um render target de no máximo metade da largura do frame somado (blend ONE) sobre um target de tamanho cheio" — e só loga/pula quando o bloom está OFF. Com o bloom ON (padrão; **zero** linhas `vulkan: bloom off skips` na sessão 23), o composite roda em silêncio.

**O que não se sabe do composite (não está em nenhum log):** qual nível da cadeia ele amostra (64, 128 ou 192 de largura), quais UVs ele usa, e QUANDO ele roda em relação ao downsample. O downsample é no fim do present; se o composite roda no INÍCIO do present seguinte, ele amostra o blur do present anterior (1 frame de atraso — por construção, um blur de 1 frame é macio e imperceptível). Se o composite amostra o target ERRADO (ex.: o `83569000` full-res em vez do 64×64) ou com UVs erradas, ele soma uma cópia NÍTIDA e deslocada do frame — exatamente "2 imagens rolando uma por cima da outra".

**O que é o `83569000` (a fonte do bloom)?** Não é preenchido por `CopyRects` — **zero** linhas `CopyRects` nas sessões 10, 16 e 23 (o jogo nunca chama, ou nunca falha a ponto de logar). Logo, o `83569000` é preenchido por DRAWS (o jogo renderiza a cena nele, ou ele É o backbuffer daquele present). Não dá para afirmar pelo log se ele contém o frame atual ou um frame velho — o log não registra o target de escrita dos draws. O `effect: target` da v21 só lê os targets do A55F, não o do bloom.

### 1.3 O present pass — limpo (PROVADO no código)

`DrawFrame` (`native/vulkan.cpp:4189-4288`): desenha o backbuffer **uma única vez** como triângulo fullscreen (`vkCmdDraw(cb, 3, 1, 0, 0)`) com o shader de blit/filtro, depois `RenderUi()`. `Present()` (`:4389-4400`): apresenta UM único front target. O VS do triângulo (`kBlitHlsl`/`kFilterHlsl`) é o triângulo fullscreen padrão (`float2 t = float2((id << 1) & 2, id & 2)`); o `psmain` amostra a imagem n×n vezes para média de SSAA (sem offset, sem duplicata); o `kFilterHlsl` tem CRT/FXAA/HDR mas nenhum caminho que desenhe a imagem duas vezes. **Nenhuma duplicação no present.**

### 1.4 O `Feedback()` — limpo (PROVADO no código)

`Feedback()` (`native/vulkan.cpp:2675-2689`): copia `t.img` → `t.fb` a **cada chamada** (snapshot fresco do target como desenhado até aqui no frame), não uma cópia velha. `BindTargetTexture()` (`:2791-2835`): só chama `Feedback()` quando o target amostrado **é** o target atual de desenho (`&t == draw_rt_`). O bloom amostra `83569000` enquanto desenha em `8353A000` (target diferente); o A55F amostra o front buffer enquanto desenha no backbuffer (diferente). **O Feedback não está no caminho da duplicação** — ele não pode entregar um frame velho para o bloom ou para o A55F.

### 1.5 MSAA — mismatch real, mas NÃO é a causa (PROVADO por data)

O jogo pede `msaa_samples = 4` nas sessões 16 (v21) e 23 (v22); pedia `1` nas sessões 10 (v20) e 55 (v17). O host Vulkan fixa `VK_SAMPLE_COUNT_1_BIT` em TUDO (`vulkan.cpp:1825, :1855, :2168, :2176, :2346, :2443`) — não há equivalente ao `SelectSamples` do backend D3D12 (`sdk/runtime/gpu/d3d12.cpp:999, :1015-1017`). **Mas a mancha já existia com msaa=1** (vídeo do cavalo e do cemitério, era v19/v20), então MSAA não é a causa (única). Fica registrado como mismatch não investigado: com msaa=4 o jogo pode emitir operações de resolve/MSAA que o host ignora.

### 1.6 Troca de render scale — transitória, não é a causa

Sessão 10: `vulkan: render scale 4.500` aos 78.801 s (era 2.250 no boot; swapchain recriado). Na troca, os targets são recriados PRETOS (vazios) — um vetor de stale de UM frame, não uma duplicação persistente.

---

## 2. A mancha branca ao mirar — PROVADO por pixel

Foto: `~/workspace/user/files/1002221726_21_ibgu.jpg` (2048×945, 49 FPS). Foto normal para comparação: `~/workspace/user/files/1002221724_22_5eiv.jpg` (58 FPS, sem mancha branca).

### 2.1 Ela OCLUI a cerca — é um objeto 3D em primeiro plano

Varredura vertical por pixel (x = fração da largura, y = fração da altura):

| x | y=0.50 | y=0.55 | y=0.60 | y=0.65 |
|---|---|---|---|---|
| 0.30 | (37,3,2) vermelho | (214,208,208) branco | (255,255,255) | (254,253,251) |
| 0.335 | (13,1,1) vermelho | (14,2,2) vermelho | (255,255,255) | (255,255,255) |
| 0.47 | (23,2,1) vermelho | (22,1,0) vermelho | (8,2,2) vermelho | (255,255,255) |

Os postes da cerca param NA borda da mancha — não continuam por cima dela. **A mancha está MAIS PERTO da câmera que a cerca.** A borda superior dela é uma diagonal longa, de (x≈0, y≈0.42) até (x≈0.65, y≈0.75).

### 2.2 A borda é aresta de TRIÂNGULO rasterizada (não é efeito fullscreen nem overlay 2D)

Crop 6× com NEAREST da borda inferior-esquerda (`/tmp/dw_stair.png`): a borda mostra uma ESCADA de pixels regular — degraus de ~1 pixel do guest (640×480), magnificados. Um efeito fullscreen não teria borda nenhuma ali; um overlay 2D teria borda lisa na resolução da tela. **É um triângulo/quad 3D.**

### 2.3 A textura tem veios (mármore/pedra rachada)

Crop 2× do centro (`/tmp/dw_veins.png`): veios cinza ramificados e suaves sobre branco. O centro é branco saturado (255,255,255); as bordas caem para cinza-rosado (174,162,162). Não é céu (nuvens são suaves, não veios nítidos) nem a lua (a lua do vídeo é um disco azul-acinzentado suave, no céu — e a mancha está embaixo, à esquerda).

### 2.4 Ela NÃO passa pelo efeito vermelho

- Mancha: (255,242,241) — G/R ≈ 0.95, B/R ≈ 0.94.
- Cerca (cena): (18,4,3) — G/R ≈ 0.22. Céu: (34,5,7) — G/R ≈ 0.15.
- Arma (viewmodel): (25,16,17) — G/R ≈ 0.64; (35,25,26) — G/R ≈ 0.71.

O multiply vermelho (1, ~0.2, ~0.2) faria um branco virar rosa (255,51,51). A mancha é (255,242,241) — **não passa pelo multiply**. A arma também é bem menos vermelha que a cena. **Conclusão: a mancha E a arma são desenhadas num passo TARDIO (depois do efeito de sangue), ou com um shader que ignora o efeito.** O passo da arma/viewmodel é tardio por construção; a mancha estar no mesmo regime aponta para o passo tardio (corpo/mãos em primeira pessoa) OU para um objeto desenhado depois do quad de sangue.

---

## 3. NOVO — a mira MOVE a câmera (refina o v23-rea)

O v23-rea provou que o **zoom** (211D6 → BD091 → 216B7C → 117830) só recalcula a projeção (`tan(FOV/2)`) e não move a câmera. **Isso continua verdade para o zoom. Mas a câmera em terceira pessoa é outro sistema, e ela SE MOVE ao mirar:**

`ReadThirdPersonPose` (`android/src/game/graphics_camera.cpp:397-460`): a posição desejada da câmera é
`position - forward * (shoulder ? 2.5f : 3.5f) + up * (shoulder ? .2f : .35f) + right * (shoulder ? side : 0.f)`
— em modo ombro (mira), a câmera fica **2.5 unidades atrás do olho**, 0.2 para cima, e deslocada para o lado por `side` = `ShoulderSide()` (±0.7, `UpdateShoulderBlend` :213-240, com blend suave `dt / .08f`). O `UpdateShoulderBlend` só é elegível quando `ThirdPersonZoom()` é verdadeiro (:263-276 — FOV atual menor que o normal e arma sem mira telescópica) — ou seja, **exatamente quando mira**.

`SweepThirdPersonPose` (:462-489): varre a câmera da posição do ator até a desejada com a função do próprio jogo (`0xBF198`, sphere sweep), para não atravessar paredes. Mas o comentário no código diz: *"Keep the sphere-swept position even when the boom collapses at a wall. A minimum boom or a first-person fallback would clip or change modes."* — a varredura só testa o CENTRO da câmera (esfera); o near plane ainda pode entrar num objeto, e a varredura pode deixar a câmera COLADA numa superfície.

`DarkwatchBeginThirdPersonRender` (:737+): chama `DarkwatchPrepareThirdPersonHands` (:744) e `SweepThirdPersonPose`, e `DarkwatchUpdateCameraView` (:690+) chama `DarkwatchThirdPersonBodyAim` (pose dos braços/corpo para mirar, `src/game/third_person_body.cpp:789` — só mexe na pose de mira, não renderiza nada por si).

**Consequência:** ao mirar, a câmera desloca até 0.7 para o lado E dá zoom. Se o Jericho está com as costas perto de uma lápide/pedra/penhasco/muro, a câmera vai parar colada nesse objeto — e o zoom o magnifica até encher a tela. Isso explica a mancha aparecer SÓ ao mirar, ser um objeto 3D em primeiro plano, e ter textura de pedra/mármore.

---

## 4. Ranking dos candidatos

### (A) Mancha branca

| # | Candidato | Confiança | Prova que confirma/mata (log v23) |
|---|---|---|---|
| 1 | **Lápide/pedra/penhasco próximo, magnificado pelo zoom + deslocamento lateral da câmera de ombro** | Média-alta | `aim: draw` durante a mira: tex/vhash/phash + bbox do draw grande em primeiro plano. Se o tex for uma textura de pedra e o draw for 3D com depth, é este. |
| 2 | **Corpo/mãos em primeira pessoa (passo tardio, depois do efeito de sangue)** — `DarkwatchPrepareThirdPersonHands` / `DarkwatchThirdPersonBodyAim` | Média-baixa | Mesmo `aim: draw`, mas o draw seria do passo tardio (viewmodel). Contra: a textura parece pedra/mármore, não pele/tecido; a superfície é enorme (60% da tela) para um braço. |
| 3 | **Superfície distante levada a branco pela névoa (cor da névoa = branca 1,1,1,1)** | Baixa | `fog:` durante a mira (cor/start/end/density). Contra: ela OCLUI a cerca — uma superfície distante não oclui uma cerca mais próxima; névoa é por profundidade, um objeto em primeiro plano teria fogamt≈1 (sem névoa). Só se o fog estiver calculado com profundidade errada. |
| 4 | **Composite do bloom (região brilhante do céu)** | Rejeitado p/ a mancha | O composite é um blur 64×64 ampliado 10× — não produz veios nítidos nem aresta diagonal nítida. (Segue candidato para a sensação de "segunda imagem" suave — seção 5.) |

### (B) Tela duplicada (2 imagens rolando)

| # | Candidato | Confiança | Prova que confirma/mata |
|---|---|---|---|
| 1 | **Composite do bloom somando o blur do frame anterior** — o downsample é no fim do present (draws 265–268); se o composite roda no início do present seguinte, ele soma o blur de 1 frame atrás; com a câmera andando, a cópia desloca em relação ao frame atual | Média | O composite é invisível no log atual. Precisa de um log que o capture (sem o filtro de depth/tamanho durante a mira, ou um `bloom: composite` no host com tex/UVs). Se o composite amostra o 64×64 com UVs 0..1, é blur normal (descarta); se amostra o `83569000` full-res ou com UVs erradas, é a duplicata. |
| 2 | **Present pass / swapchain apresentando target velho** | Baixa | Código lido: `DrawFrame` desenha o backbuffer 1×; `Present` apresenta 1 front. Nenhum caminho de duplicata. Só reabrir se o log mostrar 2 presents por frame. |
| 3 | **MSAA 4× sem resolve no host** | Baixa | A mancha existe com msaa=1. Só reabrir se o log mostrar o jogo fazendo resolve de MSAA. |
| 4 | **D955F / A55F** | **Exonerado** | `effect: attenuated 0` na sessão 23 + skip só do par A55F; a mancha persiste na v22. |

---

## 5. O que o log da v23 precisa mostrar (e o que ele NÃO vai mostrar)

A v23 já entregue tem: caps rearmados a cada 60 s, `fog:` 1×/s + quando muda, `aim: on/off` (bit 0x0080), `aim: draw` durante a mira (draws pré-transformados grandes ≥ 25% da tela + faixa do céu y<50% + candidatos 3D pela regra do ghost).

**Para a mancha branca:**
- O `aim: draw` durante o hold da mira deve trazer o draw da superfície: `tex` (endereço), `texwh`, `vhash`/`phash`, `blend`, `zen`/`zf`/`zw`, `vp` e `bbox`. Se for um draw 3D com depth write LIGADO e textura pequena (< 256×256), a regra do ghost/aim **não o captura** — limitação conhecida e documentada.
- O `fog:` durante a mira mata ou sustenta o candidato 3 (névoa branca).

**Para a duplicata:**
- O `ghost: draw` depois dos 105 s (caps rearmados) mostra se o bloom se comporta diferente durante a mancha.
- O composite final continua invisível — nenhum log atual o captura.

**Se o log da v23 não identificar a mancha branca, o próximo diagnóstico é:**
1. Um log de draws SEM o filtro de depth/tamanho durante a mira (logar TODOS os draws enquanto mira, ou ao menos os draws 3D com depth ligado) — para capturar o draw da superfície e o composite do bloom com tex/UVs.
2. Extrair a textura pelo endereço guest (`tex`) do data pack e OLHAR a imagem — isso nomeia o objeto (lápide? pedra? céu?).
3. (Opcional, barato) Um teste no aparelho: mirar com o bloom OFF (opção `bloom` no painel) — se a duplicata sumir, é o bloom; se a mancha branca sumir, ela era o composite. Se nada mudar, os dois candidatos morrem e o problema é geometria/câmera.

---

## 6. O que NÃO foi provado (declaração honesta)

- A identidade da superfície branca (qual textura/objeto/shader). Os nomes de textura não estão no XBE (estão nos .pck); o level é `M03_Cemetery`, mas não há strings de mármore/lápide/pedra no XBE. Precisa do log de draws da v23 durante a mira, ou da extração da textura pelo endereço guest.
- O alvo e as UVs do composite final do bloom, e quando ele roda em relação ao downsample. Nenhum log atual o captura.
- O mecanismo exato do efeito de sangue (quad fullscreen vs mudança de luz/névoa) — só se provou por pixel que ele é um multiply uniforme sobre o passo do mundo, e que a mancha e a arma escapam dele.
- Se a câmera de ombro realmente encosta num objeto quando ele mira (a varredura `SweepThirdPersonPose` existe e usa a função do jogo; se ela falha ou o near plane entra no objeto, é o mecanismo — mas não foi observado no log).
- Se o `83569000` (fonte do bloom) contém o frame atual ou um frame velho — o log não registra o target de escrita dos draws, e o jogo nunca chama `CopyRects` (0 linhas nas 3 sessões).

## 7. Artefatos desta investigação

- Foto da mira: `~/workspace/user/files/1002221726_21_ibgu.jpg` (análise de pixels feita aqui).
- Crop da borda em escada: `/tmp/dw_stair.png` (efêmero).
- Crop dos veios: `/tmp/dw_veins.png` (efêmero).
- Frames do vídeo: `/tmp/dwvid2/f_001.png`…`f_045.png` (efêmero; f_009 limpo, f_016 com a lua enorme e a fumaça).
- Relatórios anteriores lidos: `analysis/v21-build.md` (front-buffer, Feedback, D955F), `analysis/v23-rea.md` (zoom = só projeção; vermelho = multiply, não névoa; FullBloodEffect/Blood Glow reais; mancha pálida não identificada).
