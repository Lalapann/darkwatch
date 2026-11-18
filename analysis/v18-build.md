# Darkwatch: Darker Edition — v18 (build)

**Data:** 16/11/2026 ~13:15 (-03)
**versionName:** 2.6 — **versionCode:** 1794834861 (timestamp Unix, em `build-v18-versioncode.txt`)
**Pacote:** `com.cowkillers.darkwatch`
**APK:** `android/app/build/outputs/apk/release/app-release-signed.apk`
**Cópia de verificação:** `build/verify/v18/app-release-signed.apk` (mesmo SHA-256)

## A mudança (só isso — nenhum outro arquivo tocado)

**Bug:** o áudio tocava lento / grave demais — vozes de 22050 Hz soavam ~2,25 oitavas abaixo
("slow"). Causa: o passo de renderização multiplicava `applied_step` por `(freq||rate)/48000`,
mas o `SetVoiceFrequency` **já** dobra `rate/48000` dentro de `base_pitch` → `applied_step`
(`mixer.cpp:150`, `applied_step = exp2(applied_pitch / 4096.0)`). O fator extra **elevava a
razão ao quadrado**: 22050/48000 = 0,4594 → 0,4594² = **0,211x**. O upstream (`dsound.cpp:879`)
usa só `step = applied_step`.

### `android/src/sound/mixer.cpp` — `MixVoice`, ~:743-750

Antes (fator extra que quadrava a razão):

```cpp
double step = v.applied_step * (double)(v.freq ? v.freq : v.rate) / 48000.0;
```

> Nota: a linha antiga exata não está mais no tree (a troca já veio feita e `android/` não
> tem histórico git); a forma acima é a reconstrução fiel da descrição da tarefa +
> do comentário no código. O que o código atual prova é o depois.

Depois (código atual, verificado no tree antes do build):

```cpp
    // v18: upstream dsound.cpp:879 uses step = applied_step — SetVoiceFrequency already
    // folds rate/48000 into base_pitch, so the extra factor here squared the ratio
    // (22050 Hz voices played at 0.211x: pitch ~2.25 octaves down, "slow").
    double step = v.applied_step;
    if (!v.diag_logged) {
        v.diag_logged = true;
        LOGI("audio: voice rate=%u freq=%u pitch=%d step=%.6g", v.rate, v.freq, v.applied_pitch, step);
    }
```

### `android/src/sound/sound.h:106` — campo novo no `struct Voice`

```cpp
bool diag_logged = false;  // v18: one "audio: voice ..." line at the voice's first render
```

## O diagnóstico

- **Ponto:** `MixVoice`, na primeira renderização de cada voz (`v.diag_logged` guarda — uma
  linha por voz, depois nunca mais).
- **Formato:** `audio: voice rate=%u freq=%u pitch=%d step=%.6g`
  (`v.rate`, `v.freq`, `v.applied_pitch`, `step`).
- **O que esperar no log:** uma voz de 22050 Hz tem que aparecer com `step=0.459375`
  (e `pitch` ≈ −4594); antes do fix era `step≈0.211`. Voz de 48000 Hz: `step=1`.
  Se alguma voz aparecer com `step` ≈ quadrado da razão (`rate/48000`)², o fix não pegou.

## Como testar no S23

1. Instalar por cima da v17 (mesma assinatura — sem desinstalação limpa).
2. Jogar até a fase a cavalo / onde o áudio ficava lento e confirmar de ouvido que música
   e efeitos estão no pitch certo (antes: tudo grave/lento).
3. Mandar o log novo — conferir as linhas `audio: voice` (uma por voz) e os valores de
   `step` acima. Sem o log não dá pra confirmar o fix por número, só de ouvido.

## Verificação do APK (tudo no arquivo `-signed`)

| Item | Resultado |
|---|---|
| Tamanho | **53.036.669 B** (50,6 MB) |
| SHA-256 | `cc04e1cee6f11875fdc9c9beb9bc03753c6d3233b32f3302c73da16d228cfc47` |
| `apksigner verify --print-certs` | **exit 0**, cert SHA-256 `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` (a chave do projeto) |
| `aapt2 dump badging` | pacote `com.cowkillers.darkwatch`, versionCode `1794834861`, versionName `2.6` |
| Ship gate (`llvm-nm -D`, caminho completo do NDK 28.2) | **509 indefinidos, 0 com prefixo de projeto** (mesmo total da v17). Os 249 fora das libs do APK são só sistema: libc/libm (`memcpy`, `pthread_*`, `socket`, `sin`, `pow`…), liblog (`__android_log_print`), libvulkan (96 `vk*`). O resto resolve em `libSDL3.so` / `libc++_shared.so` do APK |
| Strings de prova no `libmain.so` (46.013.088 B, SHA-256 `68f0fd1bc7f83a0c7bd0a892bd8e641cf3d5680faf55893c08cf48e016d962cc`) | `audio: voice rate=%u freq=%u pitch=%d step=%.6g` **×1** (diagnóstico novo); `EDIT CONTROLS POSITION` **×1** (editor HUD v17); `movie: dev96C=` **×1**, `movie: quad submitted` **×1** (diagnósticos do vídeo preservados) |
| Look v9 | `touch::LookActive` (`_ZN5touch10LookActiveEv`) e `touch::AddLook` (`_ZN5touch7AddLookEff`) definidos (`T`) no `libmain.so` |
| Manifest (`aapt2 dump xmltree`, APK primeiro) | LauncherActivity `configChanges=0x2274`, DarkwatchActivity `0x2ff4` |
| Launcher no tree (hashes pré-v11, inalterados) | portrait `2db603cdac4c638abf1186d5445f37718d2e6c6a317d7077853615be4f0a089d`, land `38621818ff170c11eb74f5a5d64e58435f8079bcf0a71d16ca581dd58914e959`, LauncherActivity.java `96083b3d0df46a7278351d38b73d5162708fadca8100a42cee6e2dc0acd6a75a` |
| `android/src/d3d/d3d8.cpp` (fix do vídeo v16) | **não editado** — bloco BackBufferScale presente (`:387-392`, escreve 1.0/1.0 em `dev+0x96C/+0x970`) |

## Build

- Comando: `./gradlew assembleRelease -PversionCode=1794834861 -PversionName=2.6`
  (de `android/`), Gradle 8.7 do cache, AGP 8.5.2. **BUILD SUCCESSFUL em 1m10s** (17 tasks
  executadas, 32 up-to-date). Nenhum erro de compilação nas linhas da v18.
- Assinatura: `apksigner` 36.1.0, keystore do projeto
  `~/workspace/user/keystores/mvc2-debug.keystore` (alias `androiddebugkey`), flags com
  espaço (`--ks-pass pass:android --key-pass pass:android`). Arquivo `-signed` entregue.

## Incidentes de build (nenhum tocou código)

- **Java do sistema sumiu** (restart) — usado o Temurin persistente
  `~/jdk-dl/jdk-17.0.20.1+1/bin` no PATH (validado antes do build).
- **proxy-forward OK** em 127.0.0.1:8888 (não precisou relançar).
- **CA de egresso não girou**: `hatch-egress-live-5` (`9C:94:B5:42…`) continua no truststore
  `~/gradle-truststore-cacerts`; `dl.google.com` e `repo.maven.apache.org` respondem com
  certificados reais (pass-through) e o Gradle não falhou em TLS.
- `./gradlew --stop` antes do build; `GRADLE_USER_HOME=/home/hatch/.gradle`,
  `GRADLE_OPTS="-Djava.net.preferIPv4Stack=true"`, `ANDROID_HOME`/`ANDROID_SDK_ROOT` =
  `/home/hatch/Android/Sdk`.
- Sem estouro de quota (o `df` mostra 40 GB livres; nada precisou ser apagado).

## Pendente

- Teste no S23 (pitch do áudio na fase a cavalo + log com as linhas `audio: voice`).
