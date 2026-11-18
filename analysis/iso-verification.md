# Verificação da ISO — Darkwatch (USA), do Drive do usuário

- **Data:** 15/11/2026
- **Arquivo no Drive:** `Darkwatch (USA).iso` — file id `13fC0mecSf1rfja95cvcXP97OAlSEjsT5`
- **Metadata (Drive):** mimeType `application/x-iso9660-image`, tamanho **7.825.162.240 bytes**, dono Maicon Aurelio de souza rezende (mtech3dlab@gmail.com)
- **Destino local:** `~/workspace/darkwatch-android/iso/Darkwatch_USA.iso`

## Download (concluído — 4ª tentativa)

- **Tentativa 1:** iniciada 12:33, morta por SIGTERM aos ~61 min com 7.298.032.161 bytes (93,3%). Causa provável: restart da célula/runtime às 13:34 (daemon reiniciado, `os-intent replay` rodando).
- **Tentativa 2:** reiniciada detached (~13:35), morreu às 15:01 com 7.259.873.353 bytes (92,8%). Erro do CLI no log: `500 Failed to read response chunk: error decoding response body: error reading a body from connection: stream error received: stream no longer needed` (erro interno do Google, transitório). Faltavam 565.288.887 bytes.
- **Tentativa 3:** iniciada ~15:22, detached via `setsid nohup`. Restart do runtime às ~15:23 matou o download com 520.443.273 bytes (6,6%) e interrompeu o vigia.
- **Tentativa 4 (SUCESSO):** iniciada ~15:24, detached via `setsid nohup`, concluída às 16:01 com **7.825.162.240 bytes — exato, igual ao metadata do Drive**.
- Sem suporte a resume no `hatch_gws_cli` (`drive files get --help` não oferece Range); cada tentativa recomeça do zero. Restarts do runtime mataram as tentativas 1 e 3; a 2 morreu por erro 500 do Google aos 92,8%.

## Verificação da revisão — CONFIRMADA, é a revisão pinada

- `default.xbe` extraído com o `android/tools/xdvdfs.py` do próprio projeto (partição do jogo em `0x18300000`): **5.021.696 bytes** e SHA-256 **`72fc8033e01df4f22c703121cfd160969c642b18e841248224fc97a8f32050d7`** — bate exatamente com o pinado (title ID 0x43430016, disco USA). Cópia em `iso/default.xbe`.
- Disco inteiro conferido contra `launcher/supported-disc.json` (hash SHA-256 de cada arquivo lido direto da ISO, sem extrair tudo): **23/23 arquivos OK** (tamanho + SHA), 0 divergentes, 0 faltando — inclui `Movies1-4.pck`, `singlstr.pck` (623 MB) e `dashupdate.xbe`/`update.xbe`.

## Recompile — SUCESSO, C++ gerado no Linux (não precisou de Windows)

- **SDK:** XboxXBERecomp clonado em `third_party/XboxXBERecomp` no pin decidido **`99078b1`** (o do Black); `config/xbexbe-toolchain.json` atualizado (`40e9c35` → `99078b1`). `android/sdk` é um symlink para `../third_party/XboxXBERecomp` (descoberta do SDK pelo `android/tools/CMakeLists.txt`).
- **Patch:** `patches/xbexbe.patch` aplicou **308/317 hunks limpos**; os **9 rejeitados foram rebasados à mão** (nenhum `.rej` restante):
  - `shaders.h`/`shaders.cpp`: `hostscale[4]` inserido DEPOIS de `rtshift[4]` nos dois lados (struct e HLSL `kCommonTail`, mesma ordem) — DrawConstants 2096 → 2112 bytes (< 3072, `kUboRange` do host).
  - `dsound.cpp`: `SpeakerGain()` adicionado + merge `SpeakerGain(v, b) * StereoFold(b)` (o `applied_gain` já embute `Db(bin_mb)*volume*headroom`; o fold estéreo do pin é ortogonal); `n` com `default_bins`, `speakers || v.output`, early-return com `applied_voice_data`.
  - `xaudio2.cpp`: rewrite do patch (surround 2/6/8 canais, `LogOutputDevice`, diagnósticos) fundido com a **fila adaptativa do pin** (`kMinQueued=3` → `kMaxQueued=10`, starve aumenta a fila).
  - `d3d12.cpp`: `TargetScale()` do pin **mantido** (o `RenderTargetShift()` dele depende dele) + `FillPointConstants()` do patch adicionado ao lado; glow box com `nx`/`ny` (`wide_y`, já existia no pin); call `FillSurfaceConstants(s, size, sh.prog, c)` corrigido (a assinatura de 4 args veio num hunk limpo e o call estava no hunk rejeitado — a árvore estava inconsistente até o rebase).
- **Ferramentas:** `xbe_recomp` (1.083.152 B) e `xbe_symbols` (753.504 B) compilados **no Linux com g++ 13.3** via `android/tools/CMakeLists.txt` (FetchContent: Zydis v4.1.1 + tomlplusplus v3.4.0) — o comentário do CMakeLists que dizia precisar de Visual Studio está errado para as ferramentas em si (nenhum `windows.h` em `tools/`). Build em `out/tools-build/`.
- **Recompile:** `xbe_recomp config/game.toml --xdk sdk/xdk` (rodado de dentro de `android/`), **exit 0, 0 erros**, ~6 s. `default.xbe` copiado para `android/assets/default.xbe` antes.
  - `android/generated/game/`: **185 MB, 132 arquivos — 128 partições `x86_recomp.0.cpp` … `x86_recomp.127.cpp`** + `image_symbols.h` + `x86_func_mapping.cpp` + `x86_recomp_shared.h` + `x86_recomp_stats.txt`.
  - Estatísticas: **35.766 funções, 1.454.326 instruções**; `title 43430016 entry 00159E95`; hooks do jogo referenciados no código gerado (`DarkwatchActorScriptTick`, `DarkwatchBossIntroStart`, etc. em `x86_recomp_shared.h` e nos `.cpp`).
  - Log completo em `/tmp/dw-recomp.log` (as linhas `unimplemented ...` são o relatório normal do recompilador sobre instruções x86 obscuras sem implementação — contagens pequenas, ex.: `enter 15`, `salc 7`).

## O que falta (fora desta tarefa)

- Portar os 8 arquivos (b) e copiar os 70 (a) para `android/src/game/` + `android/src/common/` (o código gerado chama as funções de hook `Darkwatch*`, que hoje só existem como placeholder no esqueleto).
- Arte do launcher + layout touch.
- Build Android (Gradle, NDK 28.2.13676358) → APK. O `kImageSha1` é gerado pelo CMake a partir de `assets/default.xbe` na build.
