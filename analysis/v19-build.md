# v19 — diagnóstico da mancha fantasma (`ghost: draw`)

- **Data:** 16/11/2026 ~11:05–11:15 -03
- **APK:** `android/app/build/outputs/apk/release/app-release-signed.apk` — **53.036.669 bytes**, SHA-256 `79bf043397a0500332d96f4d6527176a591c18dc18922107ca8ba41deaf712f2`, **versionCode 1794837928, versionName 2.7**, pacote `com.cowkillers.darkwatch`. Instala por cima da v18. Cópia byte-idêntica em `build/verify/v19/app-release-signed.apk`.
- **Escopo fechado:** só logging, em `android/native/vulkan.cpp`. Nenhuma mudança de comportamento de render, nenhum arquivo do launcher, do áudio ou do d3d tocado.

## O problema (o que já estava provado antes da v19)

- Mancha fantasma no céu, à esquerda: massa escura com pontinho claro (vídeo da fase a cavalo, S23), manchas vermelhas escuras + pontinhos claros (fotos no Poco X3 Pro), um trem translúcido no céu (fase do trem, sem vídeo). Sempre na região superior-esquerda da tela, translúcida, parecendo conteúdo de outra cena.
- Já descartado com prova: MSAA (desligado — `msaa_samples = 1`, `VK_SAMPLE_COUNT_1_BIT` em todo o backend); inimigo (o usuário mirou e atirou: sem trava de mira, sem reação — a hipótese Banshee/névoa de sangue está morta); quirk de GPU (reproduz igual no S23 Adreno 740 e no Poco X3 Pro Adreno 640).
- Suspeitos no código (não provados): efeitos de tela cheia que amostram o frame anterior ("Effects sample the previous guest front buffer", `src/game/graphics_presentation.cpp:42`, dispatch D955F); render targets abertos sempre com LOAD (`vulkan.cpp` ~:2068/:2088, depth sempre LOAD) e dependentes do Clear do jogo.

## A mudança (só `android/native/vulkan.cpp`)

1. **Identidade da textura do estágio 0** — novos campos em `DrawTextures` (:601-603): `tex_addr[4]`, `tex_w[4]`, `tex_h[4]`; preenchidos em `BindTexture` (:3340-3345) a partir do `TextureDesc d` (`d.data` = endereço guest, `d.width`/`d.height`). `Draw()` só via `stages.info`/`view` antes — o `TextureDesc` vive só em `BindTexture`.
2. **Helpers** (:2867-2950):
   - `GhostPretransBbox(a, x0,y0,x1,y1)` — bbox em pixels do guest a partir de v0 dos vértices, nos dois caminhos (convertido: `a.vertices` float4; raw: buffer guest, formatos FLOAT4/FLOAT3/FLOAT2H/FLOAT2 — só x,y são lidos), mesmas leituras que o `DumpMovieVerts` da v12, cap de 256 vértices. Retorna falso se não for pré-transformado, sem vértices ou registro 0 ilegível.
   - `SampleGhost(tex, vh)` — throttle copiado do padrão `SampleMovieAddr`: 1 linha por combinação distinta (endereço de textura + hash do VS) por segundo, 32 entradas, **cap de 200 linhas por sessão**.
3. **Ponto de log em `Draw()`** (:3612-3654), logo após o bloco do `movie: draw`, depois de `Set()` (pipe/view/set finais; draws com pipe==0 já retornaram antes e não desenham nada):
   - Região de interesse (coords do guest/render target): **x < 45% da largura, y < 50% da altura** (no backbuffer 640x480: x < 288, y < 240).
   - **Draws pré-transformados:** loga se o bbox (intersectado com o viewport) cruzar a região; linha carrega `bbox=x0,y0,x1,y1`.
   - **Draws 3D:** sem bbox (exigiria rodar o VS); loga quando for candidato a fundo/céu (**sem depth write, `zw=0`**) **ou** quando amostrar textura grande (**>= 256x256**) — o céu, um quad de efeito em tela cheia amostrando o frame anterior e um render target velho caem num desses dois. Linha carrega `3d=1`. Critério documentado aqui porque é o ponto em que a v19 mais pode deixar passar alguma coisa: um draw 3D com depth write ligado e textura pequena NÃO loga.
   - **Draws de overlay (HUD/menus) são pulados** via `s.presentation_overlay` — a barra de vida fica dentro da região e inundaria o log sem isso. O fantasma está no céu da cena 3D, desenhada fora do escopo do overlay.
   - Formato exato da linha:
     `ghost: draw tex=%016llX view=%016llX texwh=%ux%u rt=%u vhash=%016llX phash=%016llX blend=%u/%u/%u/%u wmask=%x zen=%u zf=%u zw=%u vp=%d,%d,%d,%d scissor=%d draw=%u pretrans=%d bbox=%d,%d,%d,%d|3d=1`
     - `tex` = endereço guest da textura do estágio 0 (0 = sem textura); `texwh` = tamanho dela; **`rt=1` = a textura É um render target** (a fonte do efeito de frame anterior — o suspeito nº 1); `vhash`/`phash` = hashes dos shaders; `blend`/`wmask`/`zen`/`zf`/`zw` = estado do draw; `vp`/`scissor` = viewport/scissor do guest; `draw` = índice do draw no present (correlaciona com o log `movie:`).

## Como testar (S23 ou Poco)

1. Instalar por cima da v18 (sem desinstalar).
2. Jogar até a mancha aparecer à esquerda (fase a cavalo ou as fases noturnas a pé) e **deixá-la visível na tela por vários segundos** (o throttle é de 1 linha por textura+shader por segundo).
3. Mandar o log novo. As linhas `ghost: draw` vão mostrar, para cada draw daquela região: qual textura (endereço + tamanho + se é render target), qual shader e qual blend. Com isso dá para nomear o culpado:
   - `rt=1` + textura grande = o draw está amostrando um render target (efeito de frame anterior / alvo velho) — aponta para o efeito D955F ou para um target não limpo.
   - textura de céu/nuvem com shader de fundo = o céu em si está desenhando o conteúdo errado.
   - textura pequena de partícula/sangue com `3d=1` = partícula presa no espaço de tela/câmera.
4. O áudio da v18 segue valendo: as linhas `audio: voice` continuam no log (voz 22050 Hz com `step=0.459375`, voz 48000 Hz com `step=1`).

## Verificação do APK (feita por mim no artefato assinado)

- `apksigner verify --print-certs`: exit 0, cert `f2863c0f…54553fd8` (chave do projeto).
- `aapt2 dump badging`: pacote `com.cowkillers.darkwatch`, versionCode `1794837928`, versionName `2.7`.
- Ship gate (llvm-nm de caminho completo no `libmain.so` extraído): **509 indefinidos, 0 com prefixo de projeto**.
- Strings de prova no `libmain.so`: **`ghost: draw` ×1** (formato exato acima); `audio: voice rate=` ×1 (v18 preservada); `EDIT CONTROLS POSITION` ×1; `movie: dev96C=` ×1, `quad submitted` ×1, `vs src begin` ×1, `verts` ×7, `consts` ×1, `vscwrite` ×1, `decoded` ×1, `guest raw` ×1; `HRTF spatial table installed` ×1; `input: touch guest_port=` ×1; `%.0f FPS` ×1; Look v9 (`touch::LookActive`/`AddLook` definidos, T).
- Manifest: LauncherActivity `configChanges=0x2274`, DarkwatchActivity `0x2ff4`.
- Preservado: `d3d8.cpp` não editado (bloco BackBufferScale da v16 intacto, `BackBufferScale` ×6 no arquivo); `mixer.cpp` não editado (fix do pitch `:746` `double step = v.applied_step;` + diagnóstico `:749` intactos); hashes do launcher iguais aos pré-v11 (portrait `2db603cd…`, land `38621818…`, LauncherActivity.java `96083b3d…`).
- Única mudança de fonte nesta build: `android/native/vulkan.cpp` (4 pontos: campos `tex_*`, `BindTexture`, helpers, ponto de log em `Draw()`).

## Incidentes de build (resolvidos, sem tocar código)

- **CA de egresso girou desde a v18:** o CA vivo no proxy era `71:8D:3D:41…`, mas o truststore `~/gradle-truststore-cacerts` só tinha até `hatch-egress-live-5` (`9C:94:B5:42…`). Importado como `hatch-egress-live-6` (fingerprint conferido, 127 entradas agora). Sem isso o Gradle falharia o TLS.
- Java do sistema existe, mas o build usou o Temurin persistente `~/jdk-dl/jdk-17.0.20.1+1/bin` no PATH (o do sistema some a cada restart).
- proxy-forward OK em 8888 (sem relançar); `./gradlew --stop` antes; `GRADLE_USER_HOME=/home/hatch/.gradle` + `GRADLE_OPTS="-Djava.net.preferIPv4Stack=true"`; `BUILD SUCCESSFUL in 1m 15s`; sem estouro de quota.
- Detalhe: o `app-release.apk` que o Gradle gerou veio assinado com OUTRA chave (cert `9e9f8f10…`, não a do projeto) — o `-signed` foi gerado com o keystore do projeto via `apksigner sign --out`, e é SÓ ele que vale: `apksigner verify` exit 0, cert `f2863c0f…54553fd8`. O arquivo sem sufixo NÃO deve ser entregue.
