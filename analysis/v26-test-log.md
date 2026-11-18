# Darkwatch v26 — teste do usuário (log session_003_23 + vídeo), 18/11/2026 ~08:55

**Log:** `darkwatch_xbe-session_003_23_gpf6.log`, 5.553 linhas, 0,080→178,930 s, S23, início 08:49:01.
**Vídeo:** 20,04 s, 1560×720, pistola ("SILVER BULLET") na mina, frames em `analysis/v26-test-frames/`.
**Veredicto do usuário:** "Mesma coisa não mudou nada e quando mira fica branco".

## 1. O tiro — o fix da v26 foi NO-OP nesta sessão (não é bug do fix)

- 11 linhas `shot: fp`, e em TODAS `native == cam == new` (3 dígitos), ex.:
  `[125.305] shot: fp native=(-0.622,0,-0.783) cam=(-0.622,0,-0.783) new=(-0.622,0,-0.783) tgt=(-89.3,3.1,6.08)`
- O hook roda e loga (o fix ESTÁ no binário), mas a direção nativa do jogo já era igual ao
  forward da câmera — não havia nada para redirecionar.
- Por quê: ele testou PARADO na mina. Parado, corpo e câmera apontam pro mesmo lugar.
  O desvio de 25° do vídeo original (besta, cemitério, andando) só aparece quando o corpo
  atrasa em relação à câmera (mecanismo B, corpo-vs-câmera). O teste dele não exercitou o bug.
- **Teste decisivo pendente:** atirar ANDANDO/VIRANDO (como no vídeo original). Se aí
  `native != cam` e `new == cam`, o fix funciona; se `native == cam` mesmo andando, o
  mecanismo A/B precisa ser revisto.
- Aim holds: 10 pares, TODOS toques (0,127–0,201 s) — de novo sem hold longo.

## 2. A mancha branca — aparece ao mirar; o bbox NÃO a identifica (ponto cego)

- Vídeo frame g_024 (t≈11,5 s): mancha branca enorme com veios escuros ramificados
  (mármore rachado), borda diagonal de guest (0,133) a (640,480), cobre o fundo da tela;
  retícula EM CIMA dela; tela vermelha (sangue) mas a mancha fica branca (desenhada depois
  da camada de sangue). Persiste ~7 s entre os toques de mira.
- Fog no período: branco (1,1,1,1) rs_fog=0 ou azul-cinza rs_fog=1 — NUNCA vermelho.
  O vermelho é o efeito de sangue (multiply), não fog.
- `Ghost3dBbox` confirmado no código: projeta world×view×projection e mapeia NDC para o
  viewport 640×480, SEM clamp. 166 `aim: draw` com bbox= na janela 133–142 s, mas NENHUM
  cobre a região da mancha (guest x 0–390, y 133–480):
  - `82F7E300` bbox=211,392,2669,590 (faixa inferior, provável piso — sobrepõe só o fundo)
  - `82F68D80` bbox=839,65,3107,314 (fora da tela à direita)
  - cluster 83xx (phash D97874…) bbox x 690–1030, y 65–414 (centro-direita)
  - `83D98000` (RT D955F) bbox=-5,284,62,394 (faixa fina na borda esquerda)
- 18 `aim: draw` SEM bbox na janela (a projeção falha = objeto muito perto da câmera,
  vértices atrás do near plane): 82E63080 (6×), 83EC4000 (3×, RT D955F), 82DA1080 (3×),
  82B3D980 (3×), 82AAD980 (3×).
- Textura mais frequente na mira: **82E63080** (512×512, phash 5CBDAFB7C11F34DF; 10× na
  janela 133–142 s e 10× na 166–175 s), quase sempre sem bbox; quando tem, é um filete
  minúsculo (129,264,148,325) DENTRO da região da mancha. Candidata, NÃO provada.
- Bboxes degenerados em 166–175 s (ex.: -5045,-16448,61150,19034) confirmam o ponto cego:
  vértices perto do plano da câmera explodem a projeção.
- **Conclusão honesta:** a mancha é um objeto 3D muito perto da câmera (o near plane da
  câmera de mira entra nele), textura de mármore branco com veios, desenhado após o sangue.
  A identidade exata (qual mesh/textura) NÃO foi provada por este log. Direção do fix:
  ajustar a câmera de mira (afastar / subir o near plane) para o near plane não entrar no
  objeto — precisa de aval dele antes de buildar (regra explicar-antes-de-executar).
- Re-verificado: v22 skip ativo (`effect: attenuated` 1×), v16 intacto, áudio v18,
  sem crash/FATAL/SIGSEGV, 2 erros conhecidos (HD UI pack, Character fallback 25,687 s).

## 3. Poeira (emit:) — probe rodou, mas o teste do trem NÃO aconteceu

- 173 linhas `emit:` (1×/s). Em gameplay (100–179 s): 61/67 com ep=(0,0,0) — a primeira
  partícula lê na origem do mundo, com a câmera a ~89 unidades e o transform do emissor
  (mt) perto da câmera em x (-84 a -87). n≈840–1113 builds/s.
- Ele estava na MINA, não no trem. O teste do trem (candidato 4, emissor) continua pendente.
- O ep=(0,0,0) pode ser deslocamento real (partículas na origem) ou o offset +0x3CC não
  bater com esses emissores — não dá para cravar sem o teste do trem, onde a poeira é visível.
- Builder confirmado: `sub_001C6AEE` lê floats em +0x3C8/+0x3CC/+0x3D0/+0x3D4/+0x3D8/… — o
  array de posições; o probe lê o float3 em +0x3CC.
