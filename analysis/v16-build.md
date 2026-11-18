# Darkwatch v16 — build (fix + diagnóstico do vídeo, numa só build)

Entregue 16/11/2026 ~11:51 -03. Verificado por mim no artefato antes da entrega.
Aval do usuário: "Sim, faz a v16 (fix + diagnóstico)".

## APK

- `android/app/build/outputs/apk/release/app-release-signed.apk` — **53.030.358 bytes**
- SHA-256 `356b7d2913d0db22c8231d4145baee60977fba8bec83ba592b3c853c5e2703d9`
  (byte-idêntico ao `app-release.apk`; o `-signed` é cópia)
- Package `com.cowkillers.darkwatch`, **versionCode 1794829717** (timestamp novo,
  maior que o da v14, 1794825340), **versionName 2.4**
- `apksigner verify` exit 0, cert SHA-256
  `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` (chave do MvC2)
- Ship gate PASS: `llvm-nm -D` no `libmain.so` — 509 indefinidos (mesma contagem
  da v6–v14), **zero com prefixo de projeto**
- Gradle `BUILD SUCCESSFUL in 1m 39s` (49 tasks). Verificação em
  `build/verify/v16/` (`app-release-signed.apk`, `libmain.so`, `nm-full.txt`,
  `manifest-v16.txt`, `VERIFY-v16.md`)

## O que mudou — só `android/src/d3d/d3d8.cpp` (o do host)

Nada no launcher, nada em `touch.cpp`/`input.cpp`/`main.cpp`/`vulkan.cpp`.
Todos os diagnósticos v4–v15, o Look (v9), o pulo Y + remap (v7), o flush do
log (v6) e o fix do launcher (v12) preservados — conferidos no `libmain.so`
(ver § "Strings de prova").

### Fix 1 — `ApplyDeviceTargets` (`:376-399`): o bloco do upstream, verbatim

O `CreateDevice` HLE do host Android não escrevia `BackBufferScale`
(`dev+0x96C/+0x970`); o único escritor guest morreu junto com o
`Direct3D_CreateDevice` original (HLE). O setup 2D do jogo (`sub_00138C10`)
lia os campos zerados e computava `c96.x=c96.y=0`, `c97=0` — o VS do filme
colapsava o quad para `oPos=(0,0,0)` (causa raiz da v15).

Adicionado o bloco do upstream (`third_party/XboxXBERecomp/runtime/xdk/d3d8.cpp:350-356`),
adaptado ao estilo do arquivo (`float one = 1.0f` já existia na função):

```cpp
// fields the library's init sets that inlined library code and the default states read
if (XDK_CDevice_AutoDepth != xdk::kUnknown) SetDev(XDK_CDevice_AutoDepth, g_depth);
if (XDK_CDevice_BackBufferScale != xdk::kUnknown) {
    std::memcpy(HostPtr(kDevice + XDK_CDevice_BackBufferScale), &one, 4);
    std::memcpy(HostPtr(kDevice + XDK_CDevice_BackBufferScale + 4), &one, 4);
}
// 60 Hz, widescreen
if (XDK_CDevice_DisplayFlags != xdk::kUnknown) SetDev(XDK_CDevice_DisplayFlags, 0x400000 | (app::Widescreen() ? 0x10000 : 0));
```

**Os símbolos existem no host compilado** — não foi preciso usar offset cru:
`android/generated/game/image_symbols.h:535-567` define
`XDK_CDevice_BackBufferScale 0x96C`, `XDK_CDevice_AutoDepth 0x1A20`,
`XDK_CDevice_DisplayFlags 0x1DDC` e `XDK_CDevice_ScreenSpaceOffset 0xEF8`
(gerados de `third_party/XboxXBERecomp/xdk/5849/layout.toml`), e
`app::Widescreen()` existe em `android/sdk/runtime/app/app.h:55` (o arquivo
já inclui `app/app.h`). Por isso o `DisplayFlags` **entrou** — o campo
existe no host e `app::Widescreen()` existe. Nada ficou fora por esse motivo.

### Fix 2 — `D3DDevice_SetScreenSpaceOffset` (`:723-738`): espelhar o store do XDK

Além de guardar no host (mantido), escreve `x + 0.53125f` em `dev+0xEF8` e
`y + 0.53125f` em `dev+0xEFC` (`layout.toml:29`), com guarda `!= xdk::kUnknown`.
O jogo chama a função 5×; antes esses campos ficavam `0.0` desde o `memset`.

### Diagnóstico — `movie: dev96C=` (`:1144-1172`, em `D3DDevice_SetVertexShaderConstant1Fast`)

Quando o jogo escreve c96/c97 (`reg==96 || reg==97`), despeja os 11 dwords do
device que o cálculo do jogo lê — **uma vez por sessão** (`static bool
dev_dumped`), antes de qualquer poluição do log. Lido do device com `GF`/`R32`
(o mesmo padrão dos outros diagnósticos; viewport com fallback para
`g_state.viewport` se o offset fosse desconhecido — não é o caso aqui):

```
movie: dev96C=%f dev970=%f vp=%d,%d,%d,%d minz=%f maxz=%f zscale=%f ssx=%f ssy=%f sso=%f,%f
```

Valores previstos **com** o fix:
`1.0, 1.0, 0,0,640,480, 0.0, 1.0, 16777215.0, 1.0, 1.0, <não-zero>, <não-zero>`.
Sem o fix seriam `0.0, 0.0, …, 0.0, 0.0` em `dev96C`/`dev970`/`sso`.

### Opcional incluído — cap `vsdef_absent` 16 → 1024 (`:1051`, comentário `:1026-1031`)

O log da sessão 45 atingiu o cap de 16 exatamente aos 8,804 s e escondeu loads
posteriores — é o que deixava em aberto se o B0102FC1 sumia por `Select` ou por
cap esgotado. Agora os primeiros 1024 loads sem defs 96/97 são logados.

### O que ficou fora e por quê

- **Nada do fix ficou fora.** `DisplayFlags` entrou (campo + `app::Widescreen()`
  existem no host). `AutoDepth` entrou junto, como no upstream.
- Não foi usado offset cru em nenhum ponto — todos os campos usam as macros
  `XDK_CDevice_*` geradas do layout.
- Não foi portado o `quad` do D3D12 para o Vulkan (higiene da v15, no máximo
  1 texel de borda — não é o vídeo).

## Strings de prova no `libmain.so` (conferidas por mim)

- NOVA: `movie: dev96C=` ×1.
- Preservadas (contagens idênticas à v14): `movie: vsdef` ×4, `movie: vscwrite` ×1,
  `movie: verts` ×7, `movie: consts` ×1, `movie: vsc` ×4 (o 4º é a linha
  `movie: vscwrite`, que casa com o prefixo no grep por substring),
  `movie: vs src begin` ×1, `movie: vs src end` ×1, `movie: pair` ×1,
  `movie: decoded` ×1, `movie: guest raw` ×1, `movie: draw pipe=` ×1,
  `movie: present draws=` ×1, `movie: bind` ×2, `movie: guest upload` ×1,
  `movie: quad submitted` ×1, `HRTF spatial table installed` ×1,
  `input: touch guest_port=` ×1, `%.0f FPS` ×1, `jump` ×5.
- Look v9 presente (`touch::LookActive` / `touch::AddLook` definidos no .so
  não stripado do intermediário — o .so do APK é stripado, igual na v12–v14).
- Código novo compilado: string `movie: dev96C=` no intermediário e o estático
  `dev_dumped` dentro do wrapper HLE de `SetVertexShaderConstant1Fast`.

### Confirmação no APK final (conferida por mim)

- `aapt2 dump xmltree` no APK: LauncherActivity `configChanges=0x2274`
  (correção da v12 presente); DarkwatchActivity `configChanges=0x2ff4`.
- Layouts byte-idênticos aos de antes (SHA-256): retrato
  `2db603cd…0a089d`, paisagem `38621818…14e959`;
  LauncherActivity.java `96083b3d…6a75a`.

## Ambiente da build (incidentes desta sessão, para a próxima)

- **Quota de disco estourada no início:** a primeira edição falhou com
  `Disk quota exceeded` (o home estava com 167 GB). Liberei espaço apagando
  só o regenerável: `android/app/build` (1,5 GB, saída do Gradle — seria
  regenerada pela build) e `~/.cache/*` (~0,9 GB). Depois disso a escrita
  voltou. A lixeira (`~/.local/share/Trash`, 1,9 GB) **não** foi tocada.
- **CA de egresso rodou de novo:** o CA vivo agora é `9C:94:B5:42…` (antes
  `3E:3B:88:06…` na v11). Importei como `hatch-egress-live-5` no truststore
  do Gradle (`~/gradle-truststore-cacerts`, agora 126 entradas).
  O truststore Java do sistema (`/etc/ssl/certs/java/cacerts`) **não existe
  mais** (nem o diretório, nem `/usr/lib/jvm/`) — nada a reconstruir ali;
  a build usou o Temurin `~/jdk-dl/jdk-17.0.20.1+1` (cacerts com 118 entradas).
- **Wrapper do Gradle tentou baixar o Gradle 8.7 e falhou em TLS:**
  o processo roda como root, então o `user.home` do Java é `/root` e o
  wrapper procurou o dist em `/root/.gradle` (vazio) em vez de
  `/home/hatch/.gradle` (dist 8.7 em cache, 143 MB). Correção: exportar
  `GRADLE_USER_HOME=/home/hatch/.gradle` — aí o dist em cache é usado e o
  `gradle.properties` (proxy 127.0.0.1:8888 + truststore) é lido. O proxy
  estava vivo; `./gradlew --stop` antes (1 daemon parado).
- Comando: `./gradlew assembleRelease -PversionCode=1794829717 -PversionName=2.4`
  com `ANDROID_HOME=/home/hatch/Android/Sdk`, NDK `28.2.13676358` (bin no PATH
  para `clang`/`ld.lld`), `JAVA_TOOL_OPTIONS='-Djava.net.preferIPv4Stack=true'`,
  keystore do projeto via `DARKWATCH_KEYSTORE*` (`androiddebugkey`/`android`).

## Como ler o próximo log

Instalar por cima da v14 (mesma chave, sem desinstalação limpa). Intro + menu,
1–2 min (o filme roda por volta dos 11 s, como na v13/v14). Procurar a linha
`movie: dev96C=` — ela sai **uma vez**, no primeiro write de c96/c97 do jogo.

| O que o log mostrar | Leitura |
|---|---|
| `movie: dev96C=1.0 dev970=1.0 … sso=<não-zero>,<não-zero>` + vídeo visível | **Fix provado por número e o vídeo voltou.** O mecanismo da v15 está confirmado: os campos estavam zerados e agora estão populados. |
| `movie: dev96C=1.0 …` mas o vídeo continua preto | Os campos estão certos e o colapso não era (só) eles — o próximo passo é olhar o `movie: vscwrite` da mesma sessão: se `c96` chegar como `(0.003125, −0.0041667, 16777215, 1.0)` e `c97` como `(−1, 1, 0, 0)`, o cálculo do jogo está certo e o problema está depois (backend/draw); se `c96`/`c97` continuarem `(0,0,16777215,1)`/`(0,0,0,0)`, o cálculo lê outra fonte além desses campos. |
| `movie: dev96C=0.0 dev970=0.0 … sso=0.0,0.0` | O fix **não pegou** no artefato (ou o `CreateDevice` não passou por `ApplyDeviceTargets`) — voltar com o log e o `versionCode` para conferir se a v16 instalada é mesmo esta (1794829717). |
| `movie: vsdef` agora mostra loads depois dos 8,804 s | O cap de 1024 resolveu a questão em aberto do B0102FC1: se ele aparecer com `ndefs=0`, era cap esgotado; se continuar ausente, é o caminho `SelectVertexShader`. |

Aceite do teste: **`movie: dev96C=1.0` (e `sso` não-zero) + vídeo visível**,
com `c96` próximo de `(0.003125, −0.0041667, 16777215, 1.0)` no `vscwrite`.
A forma fechada exata do §4.3 da v15 continua pendente de releitura no Ghidra —
o aceite é o vídeo visível e os campos populados, não a casa decimal.

## Como testar

1. Instalar por cima da v14 (mesma chave, sem desinstalação limpa).
2. Intro + menu, 1–2 min.
3. Mandar o log e procurar `movie: dev96C=` e se o vídeo do menu/intro aparece.
