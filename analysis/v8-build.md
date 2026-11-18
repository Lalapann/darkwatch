# Darkwatch-Android v8 — caps de diagnóstico por-endereço + throttle (só log)

**Data:** 16/11/2026 ~05:00 -03
**Versão:** versionName `1.7`, versionCode `1794815829`
**APK:** `~/workspace/darkwatch-android/android/app/build/outputs/apk/release/app-release-signed.apk`
(53.019.430 bytes; o `app-release.apk` sem sufixo é byte-idêntico, mesmo SHA-256 —
o Gradle assinou direto com a chave do projeto; entregar SEMPRE o `-signed`.)
**Status:** build SÓ diagnóstica — nenhuma mudança de comportamento do jogo,
nenhum fix de vídeo, nada de input/cheats/HD UI/GTAO.

## 1. Por que a v8 existe (o log da v7)

Log `darkwatch_xbe-session_002_37_c43k.log`, 1.333 linhas, sessão de 556 s, lido
integralmente pelo agente principal. O que ele provou:

- **Bind OK:** `linear=0` — hipótese `rect` MORTA. O quad do intro é o único draw
  do frame (`draw=0`, `present draws=1`).
- **`DecodeLevel` inocente:** bytes crus do guest já pretos nos primeiros 0,12 s
  do intro (`guest raw mean=0/0/1/1`, `decoded meanR/G/B=0 black=1,00→0,97`).
  Caveat: pode ser fade-in — a fração preta CAI 1,00→0,97 e as sigs mudam a cada
  quadro, então isso não prova que o intro fica preto nem diz nada do menu.
- **O quad do fundo do menu FOI submetido** (`movie: quad submitted 640x480
  fullscreen=0` às 72.791 s, textura própria `data=82BA3080`, bind `linear=0
  pitch=4096`, upload sig `59639E3363301003`) — mas NENHUMA linha `movie: guest
  raw`, `movie: decoded`, `movie: draw` ou `movie: present draws=` do menu: os
  caps `LOG_FIRST(4)` se esgotaram nos primeiros 0,12 s do intro. A v7 só tinha
  corrigido o cap do bind/upload para por-endereço.

A v8 des-cega o menu: os mesmos 5 pontos passam a amostrar por endereço de
textura distinto, com throttle por tempo.

## 2. O que mudou nos caps (só `android/native/vulkan.cpp`)

### 2.1 O mecanismo: `SampleMovieAddr` (linhas 2739–2766)

Novo helper ao lado do `FirstMovieAddr` da v7 (que continua intacto para
bind/upload, slots 0–1, primeiro-por-endereço):

```cpp
static bool SampleMovieAddr(uint32_t addr, int slot) {
    static uint32_t seen[7][8] = {};
    static size_t n[7] = {};
    static std::chrono::steady_clock::time_point last[7][8] = {};
    ...
    // primeira amostra de um endereço sempre loga; depois, só após 2 s
}
```

- **Conjunto estático pequeno:** cap de 8 endereços distintos por slot
  (mesmo teto do bind da v7). Endereço novo além do 8º não loga.
- **Throttle:** no máximo 1 amostra a cada ~2 s por endereço por ponto de log.
  A primeira amostra por endereço sempre passa (o `last` inicial é a época).
- **Slots:** 2=`decoded`, 3=`guest raw`, 4=`draw pipe=`, 5=`draw skipped`
  (glow+shader compartilham), 6=`present` — enum `MovieSampleSlot` nas linhas
  2761–2766. Cada ponto tem seu próprio conjunto/throttle: uma amostra de
  `decoded` não suprime a de `draw` do mesmo endereço.
- **Volume:** teto de ~1 linha a cada 2 s por endereço por ponto. Na prática há
  1–2 endereços de filme (intro + menu) e 5 pontos → no pior caso ~2,5 linhas/s
  com o filme rodando sem parar; numa sessão típica (menu alguns minutos),
  algumas centenas de linhas a mais, na mesma ordem do log atual (1.333 linhas
  em 9 min). O cálculo das estatísticas (médias) já existia na v7 e não mudou —
  só o gate do log.

### 2.2 Os 5 pontos convertidos (todos eram `LOG_FIRST(4)`, agora `SampleMovieAddr` + `LOGI`)

| Ponto | Linha | Endereço usado | Slot |
|---|---|---|---|
| `movie: decoded` (`UploadTexture`) | 2816 | `d.data` | 2 |
| `movie: guest raw` (`BindGuestTexture`) | 2882 | `d.data` | 3 |
| `movie: draw skipped glow=1` (`Draw`) | 3044 | `stages.movie0_addr` | 5 |
| `movie: draw skipped shader=1` (`Draw`) | 3053 | `stages.movie0_addr` | 5 |
| `movie: draw pipe=...` (`Draw`) | 3071 | `stages.movie0_addr` | 4 |
| `movie: present draws=` (`Present`) | 3604–3605 | `g_last_movie_addr` | 6 |

### 2.3 Como o endereço chega ao `Draw()`/`Present()`

- `DrawTextures` ganhou o campo `movie0_addr` (linha 600). `BindTexture`
  (linha 2930) o preenche junto com o `movie0` da v7, no mesmo branch
  (`stage == 0 && !as_target`, textura 1024×512 como guest): `stages.movie0_addr
  = d.data`. O endereço é o da textura do stage 0 do filme — exatamente o que o
  `movie: draw` precisa; nenhuma nova chamada a `Describe` no `Draw()`.
- `Draw()` (linha 3067) grava `g_last_movie_addr = stages.movie0_addr` junto
  com o `g_movie_in_present = true` existente, no branch do `movie: draw`.
- `Present()` não conhece a textura — por isso usa o último endereço visto
  (`g_last_movie_addr`, global novo na linha 2784), só em presents que tiveram
  um draw do filme (`g_movie_in_present`, como na v7). A linha ganhou o endereço:
  `movie: present draws=%u addr=%08X` — o prefixo `movie: present draws=` é o
  mesmo, e o `addr=` amarra o present à sua textura.

### 2.4 Intencionalmente NÃO mexido

- `movie: bind` / `movie: guest upload` (v7, `FirstMovieAddr`, primeiro-por-
  endereço) — já estavam certos; o bind do menu (`82BA3080`) já aparecia.
- `movie: target upload` (2662), `movie: bind stage=%d describe failed` (2909),
  `vulkan: CopyRects` (3207) — fora do escopo da tarefa, mantidos como estavam.
- `native/touch.cpp`, `native/input.cpp`, `native/main.cpp` — intocados.
  Preservados: bind/upload da v4, `input: touch guest_port=` da v5, flush da
  sessão da v6, botão Jump + remap da v7 (melee X, use A, reload B, jump Y).

## 3. O que observar no próximo log do S23

Procedimento do teste (o mesmo da v7): jogar 1–2 min passando pelo intro E
pelo menu, fechar o jogo limpo, exportar o log da sessão.

1. **`movie: decoded` / `movie: guest raw` com `data=82BA3080`** (o endereço do
   menu) — o par que faltava. Amostras a cada ~2 s ao longo do menu, não só os
   primeiros 0,12 s: a média do menu decodificado vs a dos bytes crus decide
   entre decode e downstream, e a série no tempo mostra se há fade-in
   (fração preta caindo) ou preto permanente.
2. **`movie: draw pipe=...` do menu** — shader/sampler/viewport/scissor do quad
   do menu + posição no frame (`draw=`), para comparar com o do intro.
3. **`movie: present draws=... addr=82BA3080`** — total de draws do present com
   o quad do menu; fecha (ou reabre) a hipótese de cobertura por draw posterior
   no menu.
4. **Amostras tardias do intro** — os caps antigos morriam aos 0,12 s; agora o
   intro também é amostrado ao longo dos 70 s, o que testa o caveat do fade-in.
5. O resto continua valendo: pulo (Y, 2× = pulo duplo), remap (B/X/A), HRTF.

## 4. Tabela de decisão atualizada (§6.5 da v7)

A tabela da v7 continua valendo para o intro; a v8 acrescenta a coluna do menu
(agora observável) e o próximo passo se o menu voltar preto no cru.

| O que o log mostra | Conclusão | Próximo passo |
|---|---|---|
| `decoded` mean alto (>40) + `guest raw` alto (menu) | Pixels decodificados bons; perda no sample/draw/present do menu | Investigar shader/sampler/descritor do quad do menu (§4.3 da v7) ou captura RenderDoc |
| `decoded` mean ~0 + `guest raw` alto (menu) | `DecodeLevel` destrói o quadro do menu (mismatch linear×swizzled provado) | Fix direcionado: decodificar esta textura como linear (precedente de quirk por textura existe em `CreateTexture`, `kDwDecodeDxtOnCpuAlways`) |
| `decoded` mean ~0 + `guest raw` ~0 (menu) | **O CRI escreveu preto no menu** (ou escreveu noutro buffer) | **Investigar o Lock do CRI (`sub_001FE01C`) em runtime: ponteiro travado + pitch** — ver §5 |
| `decoded`/`raw` do menu com mean subindo no tempo (fração preta caindo) | Fade-in — o preto inicial era conteúdo legítimo, não bug | Reavaliar: o menu fica preto SÓ no início ou o tempo todo? Comparar com o relato dele |
| `bind linear=1` (qualquer endereço) | Hipótese `rect` viva: UVs divididas por (1024,512) → canto preto | Fix: tratar a amostragem desta textura como normalizada |
| Nenhum bind/quad do menu mesmo com a v8 | O filme do menu nunca liga (falha distinta do intro) | Investigar o player do menu (`sub_001EEB26`, flag `+0x28`) |
| Quad do menu é draw 1 de N com draws fullscreen depois | Cobertura por draw posterior no menu | Identificar o draw que cobre (logar o tipo/prim de cada draw do frame) |
| `draw skipped glow=1` / `shader=1` do menu | O quad do menu é descartado antes do draw | Investigar o `GlowComposite` / `EnsurePixelShader` para este PS |

## 5. Próximo passo se o menu voltar preto no cru — investigação do Lock do CRI (NÃO feita nesta v8)

Se o par `guest raw`/`decoded` do menu (`82BA3080`) voltar com média ~0,
o `DecodeLevel` está absolvido pela segunda vez e o problema está a montante:
o CRI (player de vídeo) não escreveu o quadro no buffer. A investigação vai
para o caminho do Lock: a função `sub_001FE01C` — verificar em runtime o
ponteiro travado (`Lock` devolvendo o buffer certo?) e o pitch (o `Lock` pode
travar com pitch diferente do esperado, e o CRI escreveria as linhas no lugar
errado — ou num buffer que nunca chega à textura). Isso é RE em runtime, fora
do escopo desta build diagnóstica.

## 6. Verificação do APK (feita por mim, antes da entrega)

- **Build:** Gradle `BUILD SUCCESSFUL` em 3m 14s (49 tasks: 17 executadas,
  32 up-to-date). Ambiente: proxy 8888 OK (relançado — estava fechado no início
  da sessão, restart do runtime), truststore do Gradle com o CA vivo reimportado
  (ver §7), Temurin JDK 17, `ANDROID_HOME=/home/hatch/Android/Sdk`, NDK
  28.2.13676358, `clang`/`ld.lld` do NDK no PATH.
- **Arquivo:** `app-release-signed.apk`, 53.019.430 bytes, mtime 16/11 08:00
  (UTC). `app-release.apk` byte-idêntico (SHA-256
  `7cc387803783efaf7dee62111946701f439193e0021929792ab4fe4b591a8636` nos dois).
- **Badging:** package `com.cowkillers.darkwatch`, versionCode `1794815829`,
  versionName `1.7`.
- **Assinatura:** `apksigner verify` exit 0; certificado SHA-256
  `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8`
  (chave do MvC2 — a certa).
- **Prova no artefato** (`lib/arm64-v8a/libmain.so` extraído do APK, em
  `~/workspace/darkwatch-android/build/verify/v8/`): strings presentes —
  `movie: decoded` (1), `movie: guest raw` (1), `movie: draw pipe=` (1),
  `movie: present draws=` (1), `movie: bind stage=` (2),
  `movie: guest upload` (1), `movie: draw skipped` (2: glow + shader),
  `movie: quad submitted` (1), `HRTF spatial table installed` (1),
  `input: touch guest_port=` (1), `%.0f FPS` (1). **Prova da v8:** a string
  `movie: present draws=%u addr=%08X` (1) — a v7 não tinha o `addr=`; os dois
  skips estão como strings separadas (`glow=1` e `shader=1`, 1 cada). Botão
  Jump preservado: `jump` (5 ocorrências, incl. `JUMP_VAMPIREASCENT` /
  `JUMP_ASCENT` / `Jump`); `suppressor` minúsculo (1) é só a entrada de tecla
  PC, como na v7.
- **Ship gate: PASS** — `llvm-nm -D`: 509 indefinidos, **zero com prefixo de
  projeto** (mesma contagem da v6/v7; todos sistema: LIBC 149, SDL3 67,
  Vulkan sem versão, LIBC_N 2). Glue symbols DEFINIDOS como antes
  (`game::Opt()`, etc. — sem alteração, só `vulkan.cpp` mudou).
- **Preservado:** diagnósticos da v4/v5/v6/v7 (strings acima); `touch.cpp`,
  `input.cpp`, `main.cpp` intocados.

## 7. Notas de ambiente desta build (para a próxima)

- **Restart entre a v7 e a v8:** o proxy-forward estava fechado e o
  `/root/.gradle` (distribuição Gradle 8.7 cacheada) sumiu — `/root` é efêmero.
  A primeira tentativa do wrapper falhou baixando o Gradle 8.7
  (`SSLException: Unsupported or unrecognized SSL message` — o JVM do wrapper
  não tinha proxy configurado e tentou conexão direta). Resolvido com
  `GRADLE_OPTS` carregando proxy + truststore para o JVM do wrapper; o Gradle
  8.7 baixou e agora está cacheado em `/home/hatch/.gradle/wrapper/dists/`
  (persistente). Se o wrapper pedir download de novo, é o mesmo sintoma.
- **CA vivo mudou de novo:** o `Hatch Sandbox Egress CA` no truststore do
  Gradle era `2E:8A:C1:38…` e o vivo é `3E:3B:88:06:7F:94:14:BE:89:B8:8A:F5:
  75:B8:EE:BA:C4:3E:DE:97:8A:5D:35:03:F8:64:E0:97:8E:D7:43:F9` — conferido via
  `openssl s_client` a `dl.google.com:443` pelo proxy (o 2º cert da cadeia é
  o CA). Reimportado como `hatch-egress-live-4` em
  `~/gradle-truststore-cacerts` (125 entradas agora). Conferir o fingerprint
  vivo contra o truststore antes de CADA build — ele muda a cada restart.
- **`/etc/ssl/certs/java/cacerts` não existe mais** (sumiu no restart) — não
  fez falta: o `gradle.properties` aponta o trustStore explícito para
  `~/gradle-truststore-cacerts`.

## 8. Não feito / follow-ups

- Nenhum fix do vídeo — não há fix pequeno provado; a v8 é diagnóstica (§2).
- Investigação do Lock do CRI (`sub_001FE01C`) — só registrada (§5), depende
  do veredito do próximo log.
- Analógico direito via touch (pedido dele 16/11 ~04:59) — é a v9, depois da
  v8, para o log do vídeo não sujar.
- D-pad de gameplay vs preset Default, "Preview unavailable" no CHOOSE
  CHARACTER, cheats, HD UI, GTAO — fora de escopo, não tocados.
- Teste no S20+ (Mali) segue pendente, com os toggles
  `kDwDecodeDxtOnCpuAlways`/`kDwMaliForceRenderPasses` OFF primeiro.
