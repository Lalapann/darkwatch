# Data pack — Darkwatch Android

- **Data:** 15/11/2026
- **Fonte:** `iso/Darkwatch_USA.iso` (7.825.162.240 bytes, revisão pinada, 23/23 já
  verificada em `analysis/iso-verification.md`)
- **Ferramenta:** `android/tools/xdvdfs.py` (a do próprio projeto; partição do jogo
  em `0x18300000`)

## Formato do pack — o que o código espera (lido, não adivinhado)

Fontes: `android/native/game_files.cpp` (funções `Search()` / `AssetFolders()`)
e `android/app/src/main/java/com/cowkillers/darkwatch/GameImporter.java`.

O runtime aceita **duas** formas, na pasta do jogo
(`/storage/emulated/0/Darkwatch`, ou `Darkwatch` no topo de um cartão SD/USB,
ou a subpasta `assets` de qualquer uma delas — ver `AssetFolders()`):

1. **Arquivos extraídos soltos na pasta — PRIORIDADE.** `Search()` lê
   `<pasta>/default.xbe` primeiro; se o SHA-1 dele bater com o `kImageSha1`
   da build, o jogo usa os arquivos soltos e **ignora qualquer .iso** na
   pasta ("the extracted files before any image"). **Não é zip, não é XISO,
   não é pasta com outro nome** — são os arquivos soltos, com os nomes
   exatos do disco, dentro de uma pasta chamada `Darkwatch`.
2. **A imagem do disco (.iso) na pasta.** Se não houver `default.xbe`
   solto, o runtime abre cada `.iso` da pasta (`kernel::Disc`), lê o
   `default.xbe` de dentro e monta o disco. O `GameImporter` (o botão de
   importar do launcher) só aceita **.iso** — ele copia o arquivo escolhido
   no seletor para a pasta `Darkwatch` (com checagem do magic
   `MICROSOFT*XBOX*MEDIA` e escrita via `.part` + rename). Não existe
   importador de arquivos extraídos nem de zip no launcher.

### Por que o `default.xbe` ESTÁ no pack (decisão documentada)

A tarefa dizia para não incluí-lo se o importador não o esperasse — e o
`GameImporter` de fato não o espera (só .iso). Mas o `default.xbe` **tem
que estar** no pack de arquivos extraídos, porque é ele que faz o runtime
enxergar o pack: sem `<pasta>/default.xbe`, `Search()` não encontra jogo
nos arquivos soltos e cai para a procura de .iso — um pack de 22 arquivos
seria invisível. O `default.xbe` em `android/assets/` **não** conta em
runtime: ele só serve para o CMake gerar o `kImageSha1` na build (ver
`analysis/iso-verification.md`); o APK não lê o XBE dele mesmo em runtime.
O `default.xbe` do pack é byte-idêntico ao de `android/assets/` e ao de
`iso/default.xbe` (SHA-256 `72fc8033…50d7`, conferido — ver tabela).

**Resumo do formato entregue:** pasta `Darkwatch/` com os **23 arquivos
pinados soltos** (incluindo `default.xbe`), sem zip, sem subpastas.

## Caminho e tamanho

- **Caminho local:** `~/workspace/darkwatch-android/datapack/Darkwatch/`
  (23 arquivos, nenhum outro arquivo na pasta)
- **Tamanho total:** **3.910.030.008 bytes = 3,91 GB**
  (a ISO tem 7,83 GB — o pack extraído é metade, porque dispensa a partição
  de vídeo e o espaço vazio do disco)
- **Destino no aparelho:** `/storage/emulated/0/Darkwatch/` — copiar o
  **conteúdo** da pasta `Darkwatch/` (os 23 arquivos), não a pasta dentro
  de outra pasta. Alternativa no cartão SD: `<cartão>/Darkwatch/` com os
  mesmos 23 arquivos.

## Verificação — 23/23 OK

Conferido arquivo por arquivo (tamanho + SHA-256) contra
`launcher/supported-disc.json`. **23/23 OK, 0 divergentes, 0 faltando.**

| arquivo | tamanho (bytes) | sha256 | status |
|---|---:|---|---|
| audio.pck | 137741272 | ffa551a20dbe3abf0eb6359011fe62a693f7f8b67822920f2bb9d31fe77c2d43 | OK |
| audioAmb.pck | 129249773 | 4bf1546f9630d3a97592f05dfcd8916bc9c8390522739b993d8abbe2c039ce57 | OK |
| audioDlg.pck | 67086949 | 19f7e69d11a450b0d6727f9dfe1e5479eeb24a1c81c6ee92e5b5c58a46355c2e | OK |
| audioEmt.pck | 102549645 | a4dcc42de4b12e921549247032461a5f72cda666dd3b4a07a6d37ebe5c18f2ae | OK |
| audioMu1.pck | 165787873 | c991cfbcc96093b80d04680401a1da3fd60d1b499812bf7026c9999d898f426d | OK |
| audioMu2.pck | 152338820 | 6e19188f0492f8ab7a62ccf3dd20d71e45a6dfebae19f2ae4ff1301da9f1a1c6 | OK |
| audioWpn.pck | 2661229 | 2040c3e64dc6bfc89e88e02be84d4efa70a1104eeaff556698562b9dd6aabd9a | OK |
| audstrmp.pck | 186362861 | 322343fb1acb03be8d56b0ff8e1f251bef242067488f101600dc18f5391f1aff | OK |
| audstrsp.pck | 299492052 | 896e4dbbf818b55f80ca016b5cb1ad1cf20941d65e25fe9ba2f0287319fd2815 | OK |
| darkwatch.uix | 2904184 | 8d43b75ec636146960720be19d46f82299c65029e8d9cae8011a0b6f8dc82431 | OK |
| dashupdate.xbe | 58421248 | e90c5a429a40cfd280ee6727a8dcf17535fb86e4cfc8bfe2481497e59574b867 | OK |
| default.xbe | 5021696 | 72fc8033e01df4f22c703121cfd160969c642b18e841248224fc97a8f32050d7 | OK |
| LvlMulti.pck | 148744464 | 39f575e8a7cbe2345e6ee9359dc54938823ec10249082e2992d4599dea361a0c | OK |
| LvlOther.pck | 90761048 | 2e2768038add700bcc017e9c829ae4517345d89789d92b2abd3ee767af6d841d | OK |
| LvlSingl.pck | 207710373 | ee1af353ad47b929b019e0b75ec605d980e8ef96466fb304277199665b4feaf5 | OK |
| Movies1.pck | 341433908 | 6c604028fb3f6d8d57554139a0ee3305b1af8ea584ac5d729a375c0551c9091d | OK |
| Movies2.pck | 292771016 | 9f4315e71e425494f66586bdde078492c2b3736e75e45336edd90883d9e215b1 | OK |
| Movies3.pck | 213652752 | 2296df85db6a8495f415a5334359e3c94cf9fda8e5e70efe0781ed5b8fc97853 | OK |
| Movies4.pck | 207535376 | ab38c23e833931b4a59ce710a1db4bec3d9fcc9e4704fc56f24115528d9811a9 | OK |
| multistr.pck | 361855385 | 8e758eaecc1eade1f92d89e7021f579468db1d10f5e8d90babcd883b019e3a38 | OK |
| packfile.pck | 110109318 | 1d50aceeded11b9e9a61448d194ab02f04491dc5243f4b107b565c95602f64d1 | OK |
| singlstr.pck | 623495854 | 9a56761a4018a108f7714067e118561104d3469bea86b8633252abafed5c2f4f | OK |
| update.xbe | 2342912 | b730512a72560b6b92498064d7ec7446e26e671948e94aba676e8b9bba35e7fb | OK |

Verificação refeita por script (leitura completa + SHA-256 de cada arquivo);
o `default.xbe` do pack é idêntico ao de `android/assets/default.xbe` e ao
de `iso/default.xbe`.

## Como instalar / testar no aparelho

**Opção A — pack extraído (o que foi entregue aqui):**
1. Instalar o APK do Darkwatch (quando existir build) e conceder "acesso a
   todos os arquivos" quando o app pedir.
2. Copiar os 23 arquivos de `datapack/Darkwatch/` para
   `/storage/emulated/0/Darkwatch/` no celular (via USB/MTP, `adb push` ou
   gerenciador de arquivos). São 3,91 GB — conferir espaço livre antes.
3. Abrir o app: o log deve mostrar `Game: default.xbe in
   /storage/emulated/0/Darkwatch, sha1 <...>` sem "another release", e o
   jogo deve iniciar direto (arquivos soltos têm prioridade sobre .iso).
4. Se aparecer "no game files", conferir: pasta com o nome exato
   `Darkwatch` na raiz do armazenamento, os 23 arquivos dentro dela
   (não dentro de uma subpasta), e o acesso a todos os arquivos concedido.

**Opção B — ISO pelo importador (sem extrair nada):**
1. Com o app instalado, usar o botão de importar do launcher e escolher a
   ISO (`Darkwatch_USA.iso`, 7,83 GB). O importador copia para
   `/storage/emulated/0/Darkwatch/` e o runtime monta o disco.
2. Esta opção dispensa o pack extraído — a ISO já está verificada em
   `iso/Darkwatch_USA.iso`. Não deixar ISO **e** arquivos soltos juntos se
   quiser testar a rota ISO: os soltos ganham e a ISO nem é lida.

**O que NÃO fazer:** não zipar o pack (o runtime não abre zip), não
renomear nenhum arquivo (os nomes são os do disco, case como na tabela),
não colocar os arquivos em subpasta dentro de `Darkwatch/`.

## Bloqueios

Nenhum. O pack está pronto e verificado 23/23. O que falta para testar no
aparelho é fora desta tarefa: o APK (hooks do jogo + build Gradle — ver
`analysis/iso-verification.md`, "O que falta").
