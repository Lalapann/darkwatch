# Darkwatch v12 — build (diagnóstico de vídeo + correção do launcher)

Entregue 16/11/2026 ~06:36 -03. Verificado por mim no artefato antes da entrega.

## APK

- `android/app/build/outputs/apk/release/app-release-signed.apk` — **53.027.974 bytes**
- SHA-256 `bab1622364cc8d47ffec77372449ae946165fdf8163e1ea8ea0568357ae9bf0b` (byte-idêntico ao `app-release.apk`)
- Package `com.cowkillers.darkwatch`, **versionCode 1794821409** (timestamp novo, maior que o da v11), **versionName 2.1**
- `apksigner verify` exit 0, cert SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` (chave do MvC2)
- Ship gate PASS: `llvm-nm -D` no `libmain.so` — 509 indefinidos (mesma contagem da v6–v11), **zero com prefixo de projeto**
- Gradle `BUILD SUCCESSFUL in 3m 13s` (49 tasks). Verificação em `android/app/build/verify/v12/` (`libmain.so`, `undef.txt`, `manifest-v12.txt`, `VERIFY-v12.md`)

## Tarefa 1 — diagnóstico de vídeo (só `android/native/vulkan.cpp`)

### O que mudou

- Helper novo `DumpMovieVerts` (linhas 2916–3077), assinatura `static void DumpMovieVerts(const State& s, const Assembled& a, const DrawConstants& c)`, `static bool dumped` once-por-sessão (mesmo padrão do `DumpMovieVsSrc` da v11). Nenhum outro estado novo.
- Chamada na linha 3451, dentro do mesmo `if (stages.movie0)` da chamada `DumpMovieVsSrc(s, a, sh)`, logo depois dela. O `DrawConstants c` já estava no escopo.
- Só diagnóstico, zero mudança de comportamento. Todos os diagnósticos v4–v11 intactos.

### Tags exatas

- Header: `movie: verts path=<raw|conv> regs=%04X verts=%u draw=%u idx=%u topo=%u decode=%016llX`
- Um LOGI por vértice (até 4): `movie: verts [<i>] path=<raw|conv> v0=(%.4f,%.4f,%.4f,%.4f) v1=(%.4f,%.4f,%.4f,%.4f) v1hex=%s v2=(%.4f,%.4f)` — v1 é float4 **pós-decode** nos dois ramos; no cru, `v1hex` traz o DWORD D3DCOLOR original (`--------` no convertido).
- Constantes (sempre logadas, mesmo com vértices ilegíveis): `movie: consts c96=(...) c97=(...) fogp=(...) fogcolor=(...) misc=(...)`
- Falhas explícitas: `movie: verts unavailable reason=no-vertices|conv-layout|conv-reg-missing|raw-reg`.

### Qual caminho o draw do filme usa — CRU (`a.vertices` vazio)

Três provas convergentes (verificadas em `sdk/runtime/gpu/vertex.cpp`):
1. `XBE_RAW_VERTICES` default é 1 e o `CMakeLists.txt` não define override — `Assemble()` usa o cru sempre que `RawReadable()` passa.
2. Log da v10: o draw do filme roda desde t=11,036 s, mas a primeira linha `vertex: converted on the CPU` só aparece em t=191,782 s (gameplay) — nenhuma do filme.
3. Log da v11: zero linhas `vertex: converted` nos 54 s com o draw do filme rodando.

Os dois ramos estão implementados (padrão do `MovieUvText`).

### Strings de prova no `libmain.so` (conferidas por mim)

- Novas: `movie: verts` ×7, `movie: consts` ×1.
- Preservadas: `movie: vs src begin` ×1, `movie: pair` ×1, `movie: decoded` ×1, `movie: guest raw` ×1, `movie: draw pipe=` ×1, `HRTF spatial table installed` ×1, `input: touch guest_port=` ×1, `%.0f FPS` ×1, `jump` ×5. Look v9 presente (`touch::LookActive`, `touch::AddLook` definidos).

### Como ler o próximo log

- **`v1` (cor, float4 RGBA pós-decode): o veredito principal.** O PS fixo faz saída = difuso × textura. `v1=(0,0,0,·)` nos 4 vértices = causa provada (qualquer textura × 0 = preto). `v1=(1,1,1,1)` = difuso inocente; sobram sampler/descritor ou fog. `v1hex` confere o DWORD original (ex.: `FF000000` = preto opaco; bytes são B G R A).
- **`v0` + `c96`/`c97`:** `oPos.xyz = v0.xyz*c[96] + c[97]`, `oPos.w = 1/rhw`. `c96` deveria ser escala e `c97` o centro; `v0.w` (rhw) ≈ 0 ou negativo também joga o quad fora.
- **`v2`:** UVs do filme (esperado: cantos (0,0)–(1,1)); confirma pela terceira vez que as UVs chegam.
- **`fogp` = `c.fog` [start, end, density, mode]** (1=EXP, 2=EXP2, 3=LINEAR); tudo zero = fog desligado. **`fogcolor`** = RGBA. **`misc`** = [alpha ref 0–255, alpha func (7=ALWAYS), shadow func, specular 0/1]. Fog só é suspeito se `fogp` não-zero e `fogcolor` escura.
- **Resumo:** v1 preta = causa provada; v1 branca + c96/c97 sãos + fog off = o problema está depois do VS (sampler/descritor da textura do filme, ou o próprio `view` no `Set()`).

## Tarefa 2 — correção do launcher (só `AndroidManifest.xml`)

### Causa (confirmada)

Nenhum arquivo do launcher foi tocado na v11. A causa é o manifesto: a LauncherActivity tinha `android:screenOrientation="sensor"` + `configChanges` com `orientation|screenLayout|screenSize|smallestScreenSize`, e o `setContentView(R.layout.activity_launcher)` só roda no `onCreate` (LauncherActivity.java:42). A activity NÃO era recriada na rotação e o layout inflado na abertura ficava — se nasceu em paisagem e o celular virou para retrato, o layout de paisagem continuava, espremido na largura de retrato. É exatamente o print do usuário (título quebrando em DARK/WATC/H, "IMPORTAR JOGO" cortado, texto de status cortado).

### Fix (mínimo, sem redesenho)

- `app/src/main/AndroidManifest.xml` linha 41 (só a LauncherActivity): `configChanges` passou a `layoutDirection|locale|uiMode|keyboard|keyboardHidden|navigation` — removidos só `orientation|screenLayout|screenSize|smallestScreenSize`.
- A DarkwatchActivity (linha 55) mantém o configChanges antigo completo — o jogo não pode ser recriado.
- Nenhum layout XML, string, cor, drawable ou LauncherActivity.java foi mexido.

### Recriação segura (verificado na LauncherActivity inteira)

- `onCreate`: setContentView + listeners + `TouchLayout.ensureDefault` (nunca sobrescreve um layout já editado) + check de update assíncrono (guardado por `resumed`/`isFinishing`/diálogo em `tellOfUpdate`).
- Estado transitório (`dialog`, `resumed`, `update`, `importing`, `checking`, `storageAsked`): nada persistente se perde — todas as opções são gravadas imediatamente (LauncherSettings/TouchLayout) e `refreshStatus()` roda no `onResume` reconstruindo status/versão do disco. Pior caso de girar no meio de um import/check: a flag reseta e o callback completa do mesmo jeito.

### Confirmação no APK final (conferida por mim)

- `aapt2 dump xmltree` no APK: LauncherActivity `configChanges=0x2274` (novo); DarkwatchActivity `configChanges=0x2ff4` (antigo). Diferença `0x0D80` = exatamente os 4 flags removidos.
- Layouts byte-idênticos aos de antes (SHA-256): retrato `2db603cd…0a089d`, paisagem `38621818…14e959`; LauncherActivity.java `96083b3d…6a75a`.

### Como testar o launcher

Abrir o launcher em retrato, girar para paisagem, voltar para retrato — o layout tem que acompanhar a orientação em cada giro (o título inteiro, os três botões e o texto de status legíveis, sem corte). Instala por cima da v11, sem desinstalação limpa.

## Teste da v12 (vídeo)

Instalar por cima da v11, intro + menu 1–2 min, fechar e mandar o `darkwatch_xbe-session_NNN.log`. No log, procurar `movie: verts` e `movie: consts` (~11 s, primeiro draw do filme) e ler pela tabela acima.
