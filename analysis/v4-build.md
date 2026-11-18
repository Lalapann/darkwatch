# Darkwatch-Android v4 — investigação do render do filme (intro + fundo do menu)

**Data:** 15/11/2026 ~21:30 -03 (investigação) · **Atualizado 16/11/2026 ~00:57 -03:
ramo B confirmado pelo usuário, build DIAGNÓSTICA v4 entregue (ver §7).**
Nenhum fix pequeno e provado existe; a v4 não corrige o vídeo — ela loga o bind da
textura do filme para o próximo log provar onde o quadro some.

## Resumo executivo

- O fundo do menu É um vídeo (`movies/mainmenu.sfd`) e o intro é outro (`movies/intro.sfd`).
  Um fix no caminho da textura do filme cobre os dois — provado no código.
- O caminho da textura foi rastreado de ponta a ponta no código. Não há gap óbvio no
  backend: YUV é suportado, o upload é dirigido por conteúdo, CopyRects é idêntico ao do
  PC, não há overlay, não há rejeição de pipeline no log.
- Restam dois ramos, e só o log da v3 decide entre eles:
  - **Ramo A — o quad nunca é submetido** (o player nem começa): decide a AUSÊNCIA de
    `movie: quad submitted` no log da v3 (confiável para o intro; condicional para o menu).
  - **Ramo B — o quad é submetido com textura preta** (falha no bind/upload): decide a
    PRESENÇA de `movie: quad submitted` no log da v3.
- Recomendação: aguardar o log fresco da v3 (exportado depois de fechar o jogo) antes de
  qualquer build. Não construir decoder nem reescrever o upload de texturas no escuro.

## 1. O caminho da textura do filme (provado no código)

### 1.1 O player

- Filmes são **CRI Sofdec (`.sfd`)**, decodificados pelo código do próprio XBE (seções
  PSFD recompiladas). Os hooks CRI (`android/src/game/cri_lifetime.cpp`,
  `cri_diagnostic.cpp`) são só travas de thread e diagnóstico — chamam os originais.
- **Intro:** `sub_000C7B36` (x86_recomp.23.cpp) é o startup do intro: chama o gate
  `sub_001EB324` (x86_recomp.60.cpp:21382 — máquina de estado do intro: flags
  `[0x4B4D08]/[0x4B4D09]`, checagem `sub_00202F51`, init CRI `sub_002EDED0/0x2EDF10/
  0x2EDE60`, start `sub_002FDB30`) e, se o gate aprovar, empilha `"movies/intro.sfd"`
  (string em VA `0x4250B0`, confirmada no XBE) e abre o filme via `sub_000138FA` +
  `sub_001EB479`.
- **Fundo do menu:** `sub_001EEB26` (x86_recomp.61.cpp:7710) desenha o fundo **só se**
  `[ecx+0x28] != 0` (flag "filme ativo" do manager); se for 0, retorna sem desenhar.
- **O quad:** `sub_001FE063` (x86_recomp.63.cpp:9936) monta 4 vértices XYZRHW
  (28 bytes: x, y, z, rhw, color, u, v) e desenha via chamada indireta por
  `[0x4DF1D0]`. `DarkwatchFitMovie` (graphics_cinematic.cpp:106) roda antes do draw
  e só ajusta vértices/UVs (aspect fit + barras); não decodifica nem sobe textura.
  **CORREÇÃO (§7.2):** a identidade "[0x4DF1D0] = `sub_0011B650`" NÃO está confirmada
  (assumia base 0; os slots 0x4DF1xx são manipulados como flags 0/1 e nenhum write
  absoluto para eles foi encontrado) — e `sub_0011B650` não emite nenhuma chamada
  D3D. O draw real estaria em `sub_0024E800` (não lido).

### 1.2 A textura no host

- O jogo constrói o `D3DPixelContainer` da textura do filme na memória do guest
  (criação de recurso fica recompilada; não há `CreateTexture` por nome no código
  gerado). O host só a vê quando ela é ligada no stage 0.
- `BindTexture` (native/vulkan.cpp:2771): `Describe(header, d)` falha → retorna
  `VK_NULL_HANDLE` → o stage lê a **textura dummy preta** ("a stage without a texture
  reads a black one of its kind", BindStageTextures).
- Se `Describe` passa: procura `targets_` por `TargetMapKey(d.data, fi.depth)`
  (**só endereço + depth, SEM dimensões**) e, se achar, liga como
  render target (`BindTargetTexture`, que tem o latch de escrita da CPU via
  `LatchCpuWrite` → `UploadTarget`).
  **CORREÇÃO (§7.3):** o D3D12 usa `SizedTargetKey` com dimensões SÓ para depth
  pequeno (d3d12.cpp:1199-1205); para textura de cor o PC usa a MESMA chave
  só-endereço (d3d12.cpp:2290). A divergência da chave NÃO explica o caso de
  textura de cor — ver §3.4 corrigido no §7.
- Senão, `BindGuestTexture`: recria se o descritor mudou; re-upload **uma vez por
  present se a assinatura mudou**: `sig = MemSig(d.data, TotalSize(d)) ^
  DirtyEpoch(d.data) ^ palette.hash`. Ou seja, o upload é dirigido pelo conteúdo —
  se o decoder escrever dados novos na memória da textura, o próximo bind re-sobe.
  `MarkDirty` é chamado por `D3D_BlockOnResource` / `D3DResource_BlockUntilNotBusy`
  / `D3D_BlockOnNonSurfaceResource` (src/d3d/d3d8.cpp:459/476/484).
- `DecodeLevel` (SDK runtime/gpu/texture.cpp) converte **YUY2 (0x24) e UYVY (0x25)
  para BGRA8 na CPU** (BT.601, studio range). A tabela `kFormats` mapeia ambos para
  `Host::BGRA8`.

### 1.3 CopyRects

- `D3DDevice_CopyRects` (src/d3d/d3d8.cpp:690) chama `Backend::Copy`. O caminho de
  CPU é **idêntico** no Vulkan (vulkan.cpp:3022) e no D3D12 (d3d12.cpp:3507): ambos
  chamam `CopySurfaceMemory` e logam `CopyRects ... skipped` se falhar.
- `CopySurfaceMemory` recusa cópias com `fa.bits != fb.bits` (ex.: YUY2 16 bits →
  X8R8G8B8 32 bits). Como o PC usa o mesmo código, o jogo NÃO depende de CopyRects
  cross-format para o filme — senão o PC falharia igual. O patch do PC não altera
  CopyRects (o hunk citado é só contexto; a mudança vizinha é `Walk()` no
  SetViewport).

## 2. Descartado, com prova

| Hipótese | Por que está fora |
|---|---|
| Bink sem decoder | O jogo nunca referencia Bink (`BinkDoFrame = 0` é irrelevante; `HAS_BinkDoFrame 0`). Filmes são `.sfd`. |
| Overlay de vídeo do Xbox | `D3DDevice_EnableOverlay = 0` no game.toml (`HAS_... 0`); zero referências no código gerado. O stub em d3d8.cpp:538 nunca é chamado. |
| Formato YUV sem suporte | `DecodeLevel` trata 0x24/0x25 → BGRA8; `kFormats` mapeia ambos para `Host::BGRA8`. |
| CopyRects divergente PC × Android | Implementações de CPU idênticas nos dois backends; patch do PC não toca CopyRects. |
| Pipeline do quad rejeitado | O log_27 não tem nenhuma linha `vulkan: ... pipeline creation failed ... draw skipped` (o log registra erros — a linha `error: HD UI...` aparece). Rejeição é reportada, não silenciada (vulkan.cpp:1325, 2243-2251, 2351, 2899). |
| Arquivo do filme inacessível | Os filmes vivem em Movies1-4.pck, abertos pela mesma API de arquivos que todo o resto do jogo (o jogo roda, carrega texturas/áudio/níveis dos .pck). Nenhuma evidência de falha de open; o gate do intro é estado, não path. |

## 3. Os dois ramos restantes

### Ramo A — o quad nunca é submetido (o player nem começa)

- O que seria: o gate do intro (`sub_001EB324`) retorna falso, ou o worker CRI nunca
  produz o primeiro quadro, ou a flag `+0x28` do manager do menu nunca liga.
- O que decide: **ausência** de `movie: quad submitted 640x480 fullscreen=1` no log
  fresco da v3 (intro). Para o intro o log é confiável: fullscreen passa direto
  pelos guards do `DarkwatchFitMovie`.
- **Nuance do fundo do menu:** o log do quad do menu só aparece se `MenuBackground()`
  identificar o quad (retorno `0x1EEB44` em `[ebp+4]`, manager em `0x4AD664`,
  `manager+8` entre 1 e 20). Se esses checks falharem, o hook retorna cedo SEM
  logar — mas o quad ainda é desenhado. Ou seja: **ausência do log NÃO prova que o
  quad do menu não foi submetido**; só o log do intro é decisivo.

### Ramo B — o quad é submetido com textura preta

- O que seria: `Describe` falha (header inválido) → dummy preta; ou a textura é
  ligada como render target obsoleto (a chave `TargetMapKey` do Vulkan não tem
  dimensões, ao contrário do `SizedTargetKey` do D3D12 — colisão de endereço com
  um target antigo é possível); ou o decoder escreve num buffer diferente do
  `d.data` da textura (upload copia zeros).
- O que decide: **presença** de `movie: quad submitted` no log fresco da v3.
- Candidato a fix pequeno (NÃO provado): alinhar a chave de target do Vulkan com a
  do D3D12 (incluir largura/altura). É uma divergência real e o fix é de poucas
  linhas — mas não há prova de que a textura do filme colida com um target.
  **Não buildar no chute.**

## 4. Custo estimado e recomendação

1. **Passo 0 — custo zero, já disponível:** testar a v3 no S23 e mandar o log fresco
   (exportado depois de fechar o jogo) + um print da tela de menu. O log decide o ramo.
2. **Ramo A:** investigação do start do player (gate `sub_001EB324`, worker CRI,
   abertura do `.sfd`) — custo **médio/grande**: 1 rodada de investigação + 1 build
   diagnóstica (log no gate + nos eventos CRI de decoder) + 1 build de fix.
3. **Ramo B:** diagnóstico de bind — `LOG_FIRST` em `BindTexture` quando `Describe`
   falha e quando liga como target, com formato/dimensões/endereço — custo **médio**:
   1 build diagnóstica + 1 build de fix. Se for o stale-target, o fix é o alinhamento
   da chave (§3, Ramo B), pequeno.
4. **Recomendação:** aguardar o log da v3 antes de qualquer build. Não construir
   decoder, não reescrever o upload de texturas, não aplicar o alinhamento da chave
   sem a prova de colisão.

## 5. O que observar no próximo log do S23

- `movie: quad submitted 640x480 fullscreen=1` → intro roda (Ramo B se o vídeo
  continuar preto).
- `movie: quad submitted ... fullscreen=0` → fundo do menu submetido (Ramo B).
- Ausência de ambas as linhas → Ramo A (player nem começa).
- Junto: linha HRTF na primeira voz, FPS visível, D-pad/Enter/Back nos menus.

## 6. Arquivos tocados nesta fase

- **Investigação (15/11):** nenhum arquivo de código foi alterado. Só este relatório foi criado.
- **Build diagnóstica v4 (16/11, ver §7):** `android/native/vulkan.cpp` — 3 pontos de
  log diagnóstico (`BindTexture`, `BindGuestTexture`, `BindTargetTexture`). Nenhuma
  mudança de comportamento do jogo.
- Leitura: `android/src/game/graphics_cinematic.cpp` (inteiro),
  `android/src/game/cri_lifetime.cpp`, `android/src/game/cri_diagnostic.cpp`,
  `android/src/d3d/d3d8.cpp` (§§ CopyRects/SetTexture/BlockOnResource),
  `android/native/vulkan.cpp` (§§ BindTexture/BindGuestTexture/BindTargetTexture/
  Copy/Sync), `third_party/XboxXBERecomp/runtime/gpu/texture.{h,cpp}`,
  `third_party/XboxXBERecomp/runtime/gpu/d3d12.cpp` (§§ BindTexture/Copy),
  `patches/xbexbe.patch` (§ d3d8.cpp), código gerado (`sub_001FE063`,
  `sub_001EEB26`, `sub_000C7B36`, `sub_001EB324`, `sub_0011B650`), XBE
  (seções + string `movies/intro.sfd` em VA `0x4250B0`), log_27.
- Trace do decoder (§7.2, 16/11): código gerado `x86_recomp.60.cpp` (`sub_001EB479`,
  `sub_001EEB26`), `x86_recomp.61.cpp` (`sub_001EEA1E`, `sub_001EEBAF`),
  `x86_recomp.63.cpp` (`sub_001FE01C`, `sub_001FE063`), `x86_recomp.34.cpp`
  (`sub_001222C0`, `sub_00122350`, `sub_00122120`, `sub_0011CD70`),
  `x86_recomp.97.cpp` (`sub_00300A70`, `sub_00300CD0`, `sub_00301100`, `sub_0030C810`).

## 7. Ramo B confirmado + build diagnóstica v4 (16/11/2026 ~00:57 -03)

### 7.1 Evidência decisiva do usuário

15/11/2026 ~21:36 -03: "O vídeo roda eu ouço ele mais não vejo ele veja o decoder".
O áudio do vídeo TOCA mas a imagem NÃO aparece → o player roda (o decoder CRI
funciona), o quadro chega com textura preta/inválida ou não é desenhado.
**Ramo A DESCARTADO** (o player começa); foco no decoder → textura.

### 7.2 O que o decoder faz com o quadro (trace no código gerado, 16/11)

- O CRI decodifica o `.sfd` para buffers internos dele (work area/frame buffers
  alocados em `sub_001EEA1E`; manager: `+0x1C` player, `+0x20` buffer A, `+0x24`
  info, `+0x28` textura, `+0x2C` buffer B).
- Por quadro novo, `sub_001FE01C` (x86_recomp.63.cpp) faz: Lock da textura
  (`sub_00122350` via `[0x4DF224]`) → configura pitch (`sub_00301100`, width*4) →
  validação (`sub_00300CD0`) → cópia/conversão CRI (`sub_00300A70` →
  `sub_0030C810`, stride de fonte 2*width = 16-bit/px) → Unlock (`sub_00122120`
  via `[0x4DF228]`).
- **O decoder nunca recebe o ponteiro da textura diretamente** — a rotina CRI
  copia/converte o quadro para a memória travada da textura. Frame **640×480**;
  textura POT **1024×512** (criada uma única vez por `sub_001EEBAF`, via
  `sub_001222C0(POT-w, POT-h, 0x20, 0x504)`). Pitch width*4 (destino 32-bit) ×
  stride de fonte 2*width (16-bit) ⇒ **conversão YUV 16-bit → BGRA 32-bit provada
  pelos strides**. Constante exata de formato (significado de `0x504`) NÃO provada.
- O draw `sub_001FE063` **não chama `D3DDevice_SetTexture`, `CopyRects`,
  `UpdateTexture` nem `GetSurfaceLevel`** — a textura é ligada pelo mecanismo
  próprio de lista de estados do jogo: `sub_001E80B8` (init), `sub_001E81CF` 3×
  inserindo (chave 3, valor 3), (chave 4, valor 3), (chave 1, valor = textura),
  `sub_001E80CF` aplica chamando `[0x4DF1C4](chave, 0)` e
  `[0x4DF1C0](chave, valor)`. O host só vê a textura se essa lista chegar ao
  stage 0 — a identidade de `[0x4DF1C0]` NÃO foi provada.
- **CORREÇÃO ao §1.1:** a afirmação "[0x4DF1D0] = `sub_0011B650`" assumia base 0 e
  NÃO está confirmada — os slots 0x4DF1xx são manipulados como flags 0/1 pelos
  acessores e nenhum write absoluto para eles foi encontrado; e `sub_0011B650`
  não emite nenhuma chamada D3D (monta uma chave e chama `[0x4DF2A0]` =
  `sub_0024E800`). O draw real estaria em `sub_0024E800` (não lido).

### 7.3 Onde o quadro pode sumir (host, provado)

Dois pontos de falha restantes — e o diagnóstico da v4 distingue os dois num único log:

1. **Bind:** a textura chega ao stage 0 do host SÓ se a lista de estados do jogo
   eventualmente chamar o HLE `D3DDevice_SetTexture` (que escreve
   `g_state.textures[stage]`) ou escrever a memória do device que o host lê. Se
   `[0x4DF1C0]` apontar para uma função interna que não faz nenhum dos dois, o
   stage lê o dummy preto. NÃO provado.
2. **Target obsoleto:** `BindTexture` procura `targets_` só por (data, depth), sem
   dimensões. Se um target antigo estiver no endereço da textura do filme, o
   quadro é ligado como target; `LatchCpuWrite` só deixa `UploadTarget` rodar se
   `DirtyEpoch` avançou — e o epoch NUNCA avança com escrita crua do decoder (só
   `MarkDirty`, chamado só por `CopySurfaceMemory` e `BlockOn*`) → a imagem do
   target fica preta. **CORREÇÃO ao §1.2/§3:** o `SizedTargetKey` do D3D12 só
   acrescenta dimensões para depth pequeno (d3d12.cpp:1199-1205); para textura de
   cor o PC usa a MESMA chave só-endereço (d3d12.cpp:2290). A divergência da chave
   NÃO explica o caso de textura de cor. E a colisão em si NÃO foi provada (o
   allocator de dados da textura — slots `[0x4DF2E4]/[0x4DF2E8]` — não foi
   rastreado até o heap).
- O caminho guest está correto SE a textura for ligada: `MemSig` (hash de conteúdo)
  detecta o quadro novo e re-sobe via `DecodeLevel` YUY2→BGRA8 — a cópia CRI escreve
  no `d.data` (provado pelo trace), então o upload veria o quadro.
- Validade do check de dimensões (para um futuro fix, se o log provar a colisão):
  `SurfaceSize` (SDK texture.cpp:417) devolve os MESMOS `d.width/d.height` do
  `Describe` — a comparação é apples-to-apples; `FindTarget` (vulkan.cpp:2422) já
  faz esse check, mas só é chamado no caminho CopyRects (3024/3029/3035), nunca no
  draw. O `BindTexture` é o único lookup de target sem check no caminho do draw.

### 7.4 A build v4 (diagnóstica — NÃO é fix)

- **O que mudou (só `android/native/vulkan.cpp`, 3 pontos, sem mudança de
  comportamento):**
  - `BindTexture`: `LOG_FIRST(4, "movie: bind stage=%d describe failed header=%08X")`
    quando `Describe` falha; e para texturas 1024×512:
    `LOG_FIRST(16, "movie: bind stage=%d data=%08X fmt=0x%02X %ux%u depth=%d cube=%d target=%d target_gw=%u target_gh=%u as_target=%d")`
    — registra se achou target, as dimensões do target e qual caminho foi tomado.
  - `BindGuestTexture`: `LOG_FIRST(4, "movie: guest upload data=%08X sig=%016llX")`
    nos primeiros uploads da textura 1024×512 — prova se quadros frescos chegam
    na memória da textura.
  - `BindTargetTexture`: `LOG_FIRST(4, "movie: target upload data=%08X target_gw=%u target_gh=%u")`
    quando o `LatchCpuWrite` deixa o upload de CPU rodar para a textura 1024×512.
- **Build:** Gradle `./gradlew assembleRelease -PversionCode=1794790489
  -PversionName=1.3`, NDK 28.2.13676358, `BUILD SUCCESSFUL in 1m 4s`. Incidente: a
  1ª tentativa travou no lock do journal do Gradle (daemon 8.7 ocioso PID 15422,
  resto de build anterior) — `./gradlew --stop` encerrou 2 daemons e a 2ª tentativa
  passou (mesmo incidente da v2).
- **APK:** `android/app/build/outputs/apk/release/app-release-signed.apk` —
  **53.015.746 bytes**, versionName `1.3`, versionCode `1794790489`.
  **Assinatura:** `apksigner verify` exit 0, cert SHA-256 `f2863c0f…54553fd8`
  (chave do MvC2). Nota: desta vez o Gradle assinou o `app-release.apk` direto com
  a chave do projeto (o `--stop` limpou o daemon antigo, que não tinha as vars
  `DARKWATCH_KEYSTORE*` no env — nas v1–v3 o daemon velho caía no debug e o
  `-signed` era feito à mão com apksigner); o `-signed` é cópia byte-idêntica do
  `app-release.apk` desta build.
- **Ship gate — PASS:** `llvm-nm -D` no `libmain.so`: 508 indefinidos, **zero com
  prefixo de projeto**.
- **Prova do diagnóstico no artefato (no `libmain.so`):** `movie: bind` ×2 (bind +
  describe-fail), `movie: guest upload` ×1, `movie: target upload` ×1,
  `movie: quad submitted` ×1, `HRTF spatial table installed` ×1.

### 7.5 O que o próximo log tem que mostrar (jogar 1–2 min, passar pelo intro e pelo menu, fechar o jogo, exportar)

- **Nenhuma linha `movie: bind`** → a textura do filme NUNCA chega ao stage 0
  (falha no bind, ponto 1): o próximo passo é instrumentar `sub_001E80CF` (o que
  `[0x4DF1C0]` contém em runtime) e `sub_001FE01C` (ponteiro travado + primeiro
  pixel após a cópia).
- **`movie: bind ... target=1 target_gw=... target_gh=... as_target=1` com
  `target_gw/gh != 1024/512`** → colisão PROVADA: o fix é o check de dimensões no
  `BindTexture` (v4.1, pequeno).
- **`movie: bind ... as_target=1` e nenhuma `movie: target upload`** → target tomado
  mas o upload de CPU nunca roda (o epoch nunca avança): o fix é forçar o upload
  no bind de target da textura do filme ou marcar o epoch na escrita do decoder.
- **`movie: bind ... as_target=0` + `movie: guest upload` com sigs diferentes** →
  o caminho guest recebe quadros frescos e sobe — então a perda está depois do
  upload (sampler/UV/pipeline do quad).
- **`movie: bind ... as_target=0` e só UMA `movie: guest upload`** → o conteúdo
  parou de mudar (o decoder não escreve mais, ou o `MemSig` não vê a mudança).
- **`movie: bind ... describe failed`** → o header da textura do filme é inválido
  no host.

### 7.6 Não feito nesta fase (por decisão, com a evidência acima)

- O alinhamento da chave de target (`TargetMapKey` → com dimensões): a colisão não
  foi provada e a divergência D3D12×Vulkan não explica textura de cor — aplicar
  agora seria chute.
- Nenhuma mudança no decoder, na cópia CRI, no upload de texturas, no
  `DarkwatchFitMovie`, nem no input do menu (v5, outro trabalho).
