# Darkwatch-Android — launcher e layout touch

Data: 15/11/2026. Escopo: só o launcher Android (Java + recursos + manifest +
ícone) e o layout touch por configuração. Nenhum APK construído, nenhum arquivo
nativo (`native/*.cpp`, `src/`, `CMakeLists.txt`) tocado, nada no Drive.

## O que mudou por arquivo

### Novos

- `android/app/src/main/java/com/cowkillers/darkwatch/LauncherActivity.java`
  — a tela inicial (entrada do app). Capa oficial como fundo em tela cheia,
  insígnia, título DARKWATCH / DARKER EDITION, botões Jogar / Importar jogo /
  Opções, linha de status (jogo encontrado ou não) e versão. Fullscreen
  imersivo (as barras voltam a se esconder ao ganhar foco, como no jogo).
  Jogar só abre o jogo quando `GameFolders.findGame()` acha `default.xbe` ou
  `.iso`; sem jogo, oferece importar ou pedir o acesso ao armazenamento.
  A verificação de atualização na inicialização saiu da `DarkwatchActivity`
  para cá (sem ela, o diálogo apareceria duas vezes por execução).
- `android/app/src/main/java/com/cowkillers/darkwatch/GameFolders.java` —
  fonte única das pastas do jogo, mesmas pastas e mesma ordem de
  `native/game_files.cpp`: assets próprios do app, `/storage/emulated/0/Darkwatch`
  (+ `assets`), cada cartão SD/USB (+ `assets`). `hasGame()` = `default.xbe`
  ou qualquer `.iso`, igual ao lado nativo.
- `android/app/src/main/java/com/cowkillers/darkwatch/LauncherSettings.java`
  — lê/escreve `darkwatch.toml` (pasta própria do app, `ExeDir`): só chaves de
  nível superior que o lado nativo já lê (`render_percent`, `fps_cap`,
  `vsync`, `skip_intros`). A escrita é substituir-a-linha ou inserir acima do
  primeiro cabeçalho `[tabela]` — nunca no fim do arquivo, porque o arquivo
  que o jogo escreve termina com a tabela `[keys]` e uma chave depois dela
  pertenceria à tabela, não ao nível superior. Toda edição garante também
  `defaults = 2`: sem ele, o `Load()` nativo roda `PhoneFrameDefaults()` DEPOIS
  de ler o arquivo e apaga `fps_cap`/`vsync` (armadilha em `native/main.cpp`).
- `android/app/src/main/java/com/cowkillers/darkwatch/TouchLayout.java` —
  lê/escreve `layout.toml` (o arquivo que `native/touch.cpp` lê). As três
  tabelas de preset (`default` / `three` / `four`) são as do próprio
  `touch.cpp` (`kTwoFinger`/`kThreeFinger`/`kFourFinger`), copiadas com os
  mesmos ids, ordem e números. O padrão Darkwatch é o preset `default` com
  os ajustes da seção abaixo. O arquivo só é escrito na primeira execução
  (se não existir): um layout que o jogador já mexeu no editor do jogo nunca
  é sobrescrito. Trocar o preset no launcher recoloca os controles nas
  posições daquele preset, igual à troca de preset dentro do jogo.
- `android/app/src/main/res/layout/activity_launcher.xml` — retrato.
- `android/app/src/main/res/layout-land/activity_launcher.xml` — paisagem
  (insígnia + título à esquerda, botões à direita). Mesmos ids nos dois.
- `android/app/src/main/res/values/colors.xml` — paleta (ver abaixo).
- `android/app/src/main/res/values/styles.xml` — tema `DarkwatchLauncher`
  (`Theme.Material.NoActionBar.Fullscreen`) e tema de diálogo
  `DarkwatchDialog` (só APIs do framework; o projeto não usa androidx).
- `android/app/src/main/res/drawable/btn_primary.xml` — botão principal
  (azul-aço, mais escuro ao pressionar).
- `android/app/src/main/res/drawable/btn_secondary.xml` — botão secundário
  (painel escuro semitransparente, borda azul-médio).
- `android/app/src/main/res/drawable/scrim_gradient.xml` — véu escuro sobre
  a capa (transparente no topo, abismo na base).
- `android/app/src/main/res/drawable-nodpi/launcher_cover.png` — cópia
  byte-idêntica de `launcher/assets/cover-darker-edition.png` (2.647.430 B).
- `android/app/src/main/res/drawable-nodpi/launcher_insignia.png` —
  `insignia.png` reduzida para 512×512, com transparência (emblema do launcher).

### Alterados

- `android/app/src/main/AndroidManifest.xml` — `LauncherActivity` virou
  `MAIN`/`LAUNCHER` (`singleTask`, `sensor`, tema `DarkwatchLauncher`);
  `DarkwatchActivity` perdeu o `intent-filter` de launcher e continua como
  atividade do jogo (`sensorLandscape`, `singleInstance`, `exported=true`).
- `android/app/src/main/java/com/cowkillers/darkwatch/DarkwatchActivity.java`
  — removido o check de atualização do `onCreate` (foi para o launcher);
  `cardFolders()`/`hasGame()` delegam para `GameFolders` (mesmo comportamento);
  os 4 `AlertDialog.Builder` passam a usar `R.style.DarkwatchDialog`.
  **Nada de JNI mudou**: classe, pacote, `nativeLooseKey/Axes/Release`,
  `cardFolderPaths()`, `checkForUpdates()`, `isStartupCheckEnabled()` e
  `setStartupCheckEnabled()` intactos.
- `android/app/src/main/java/com/cowkillers/darkwatch/GameImporter.java` —
  diálogos com `R.style.DarkwatchDialog`; barra de progresso tingida de
  azul-luar `#98B5E6` sobre azul-noite `#2B3A5C`, texto em luar pálido.
  O contrato de importação não mudou: picker `*/*`, só `.iso`, checagem do
  magic `MICROSOFT*XBOX*MEDIA` nos 4 offsets de partição, cópia como `.part`
  e rename no fim, destino `Darkwatch` (com acesso total) ou assets próprios
  (sem ele) — igual a `native/game_files.cpp`.
- `android/app/src/main/res/values/strings.xml` — textos do launcher em PT-BR.
- `android/app/src/main/res/drawable-nodpi/ic_launcher_art.png` — SUBSTITUÍDO
  (era arte residual escura do Black): agora a insígnia sobre preto, 432×432.
- `android/app/src/main/res/mipmap-{mdpi,hdpi,xhdpi,xxhdpi,xxxhdpi}/ic_launcher.png`
  — SUBSTITUÍDOS pela insígnia sobre preto (48/72/96/144/192).
- `android/app/src/main/res/mipmap-anydpi-v26/ic_launcher.xml` — sem mudança
  (já apontava para `@drawable/ic_launcher_art`, agora a insígnia); o
  `AndroidManifest.xml` continua apontando para `@mipmap/ic_launcher`.
- `android/README.md` — item 5 ("Launcher art + touch layout") marcado como feito.

### Não tocados

`native/*.cpp` (só leitura), `src/`, `CMakeLists.txt`, `build.gradle`,
data pack, `UpdateChecker.java` (só reutilizado).

## Paleta — de onde saiu cada cor

Extraída da própria arte oficial por quantização (`PIL.Image.quantize`,
10 cores na capa inteira + amostras por zona), não chutada de outro jogo:

| Cor | Hex | Origem |
|---|---|---|
| luar pálido | `#DBE6F8` | capa, 13,2% dos pixels (a lua cheia) |
| azul-luar | `#98B5E6` | capa, 14,2% |
| azul-aço | `#4467AB` | capa, 11,8% (céu/nuvens) |
| azul-médio | `#6A85B6` | capa, 10,6% |
| azul-noite profundo | `#162035` | capa, 8,9% |
| azul-noite | `#2B3A5C` | capa, 8,5% |
| ardósia | `#3D4255` | capa, 6,5% |
| abismo (preto) | `#080707` | capa, 10,0% (cemitério) |
| painel | `#121419` | capa (pretos do personagem) |
| prata | `#CFD5E0` | insígnia (brilho do metal) |
| aço | `#878FA1` | insígnia (tons médios) |
| sangue | `#8E1616` | vermelho do subtítulo "DARKER EDITION" (amostra: `#800000`–`#B00000`) |
| sangue vivo | `#C03030` | brilho dos olhos do Jericho (`#B03030`/`#C03030`) |

Correção ao pedido: a capa praticamente NÃO tem dourado — só 316 pixels
quentes em ~98 mil amostrados (0,3%). A paleta real é luar azul + preto +
prata de aço, com o vermelho-sangue só no subtítulo e nos olhos. Por isso não
há dourado no launcher: o destaque é o azul-luar sobre o preto, com o
vermelho-sangue restrito ao "DARKER EDITION". Se o CowKillers quiser um
dourado mesmo assim, é só dizer — mas ele não existe na arte.

Uso: fundo `abismo`, painéis `painel`, botão Jogar `azul-aço` com texto
`luar pálido`, botões secundários `painel` translúcido com borda
`azul-médio`, textos `luar pálido` / `azul-luar`, subtítulo em `sangue vivo`,
diálogos com fundo `painel` e acento `azul-luar`.

## Ícone do APK

- Origem: `launcher/assets/insignia.png` (1254×1254 RGBA, a insígnia oficial
  restaurada — caveira de aço, quadrada, sem texto, sem corte). A capa foi
  descartada para o ícone: é retrato (1054×1492) com o título embutido, que
  seria cortado no recorte quadrado.
- Geração: insígnia composta sobre preto sólido (`#000000`) — os cantos do
  PNG são transparentes e o halo é escuro, então a composição é fiel ao
  original — com a insígnia em 82% da tela no `ic_launcher_art.png` (432×432,
  fundo do ícone adaptativo, para as pontas da estrela ficarem dentro da
  máscara) e 86% nos `mipmap-*` legados. Redução Lanczos. Conferido
  visualmente: insígnia centrada, caveira inteira, pontas dentro da tela.
- Tamanhos: mdpi 48, hdpi 72, xhdpi 96, xxhdpi 144, xxxhdpi 192 (mesmos
  tamanhos dos arquivos anteriores); `drawable-nodpi/ic_launcher_art.png`
  432×432; `mipmap-anydpi-v26/ic_launcher.xml` sem mudança (fundo =
  `@drawable/ic_launcher_art`, primeiro plano transparente).

## Layout touch

O host desenha os botões no renderer (`native/touch.cpp`, overlay ImGui) —
nada foi reescrito. O launcher configura o layout escrevendo `layout.toml`
na primeira execução, com o padrão Darkwatch abaixo. Dentro do jogo, em
Configurações → TOUCH, o jogador move/redimensiona/esconde cada botão, troca
o preset, a opacidade, o tamanho e a aparência — tudo continua funcionando, e
o launcher não sobrescreve o que foi editado lá.

Base: preset `default` (2 dedos) do `touch.cpp`. Posições em fração da tela
(x = largura, y = altura, r = raio em alturas de tela); analógico virtual
flutuante à esquerda, botões de ação à direita.

| Botão (id no `layout.toml`) | x | y | r | Nota |
|---|---|---|---|---|
| `stick` (analógico de movimento) | 0.108 | 0.70 | 0.12 | flutuante, lado esquerdo |
| `fire` (tiro) | 0.924 | 0.66 | **0.100** | maior que o padrão (0.095), sob o polegar direito |
| `aim` (mira) | 0.955 | 0.40 | 0.065 | canto superior direito |
| `melee` (corpo a corpo) | 0.843 | 0.56 | 0.055 | |
| `use` (usar/interagir) | 0.789 | 0.40 | 0.055 | |
| `grenade` (slot dos poderes) | 0.784 | 0.70 | 0.05 | ver "Pendente" |
| `reload` (recarregar) | 0.838 | 0.84 | **0.060** | maior que o padrão (0.055) |
| `crouch` (agachar) | 0.964 | 0.88 | 0.05 | |
| `weapon` (troca de arma) | 0.50 | 0.90 | 0.05 | centro inferior |
| `health` (vida) | 0.559 | 0.90 | 0.045 | centro inferior |
| `map` (objetivos) | 0.473 | 0.07 | 0.04 | topo |
| `pause` (pause/menu) | 0.527 | 0.07 | 0.04 | topo, só fora dos menus |
| `gyro` (giroscópio) | 0.419 | 0.07 | 0.04 | topo |
| `panel` (painel de configurações) | 0.581 | 0.07 | 0.04 | topo, sempre visível |
| `zoom` (zoom da mira) | 0.715 | 0.40 | 0.05 | só aparece com mira telescópica |
| `fire_left` | — | — | — | **oculto** (o analógico já ocupa a esquerda) |
| `mode` (modo de tiro) | — | — | — | **oculto** (só do Black) |
| `suppressor` (silenciador) | — | — | — | **oculto** (só do Black) |
| `dpad_*` / `enter` / `back` | preset | preset | preset | só nos menus; o `LoadLayout` nativo ignora esses valores no arquivo e usa sempre os do preset |

Mira (look): arrastar na metade direita da tela, como o mouse (o botão de
tiro também arrasta a mira, `look = true` no host). Opacidade padrão 85%,
tamanho 100%, aparência `xbox`, analógico flutuante. No S23 (2340×1080 em
paisagem): o botão de tiro tem ~108 px de raio (~216 px de diâmetro), o
analógico ~130 px de raio.

Opções do launcher que mexem no touch (em Opções): preset (2/3/4 dedos),
tamanho (75/100/125%), opacidade (60/85/100%). Trocar o preset recoloca os
botões nas posições daquele preset (os ajustes Darkwatch só valem no
`default`); tamanho/opacidade só mudam a linha correspondente, sem tocar
nas posições que o jogador editou.

## Verificações feitas (sem build)

- Todos os 9 XMLs de recursos parseiam; todas as referências `R.*` usadas
  em Java/XML/manifest existem (strings, cores, estilos, drawables, layouts,
  ids) — nenhuma faltando.
- Chaves Java balanceadas em todos os 7 arquivos.
- O formato exato dos arquivos TOML que o launcher escreve foi gerado e
  parseado (`tomllib`): `layout.toml` com 24 controles (fire r=0.1,
  suppressor oculto, stick 0.108/0.70/0.12) e `darkwatch.toml` com e sem a
  tabela `[keys]` do jogo — ambos válidos.
- Nenhuma assinatura JNI mudou (conferido: `nativeLooseKey/Axes/Release` e os
  4 métodos que o nativo chama via `GetMethodID` continuam idênticos em nome,
  classe e assinatura).
- Persistência conferida no código nativo (aula do bug do Revelations v17,
  onde o host apagava as chaves do launcher): aqui o `Save()` nativo
  (`native/main.cpp`) reescreve a tabela inteira incluindo `render_percent`,
  `fps_cap`, `vsync` e `skip_intros`, e o `SaveLayout()` reescreve o
  `layout.toml` inteiro — as chaves do launcher sobrevivem ao save do jogo.
  Ressalva: se o jogador mudar uma opção no launcher ENQUANTO o jogo estiver
  rodando em segundo plano, o próximo save do jogo (a partir dos valores em
  memória) sobrescreve o arquivo — mudar opções com o jogo fechado.

## O que ficou pendente

1. **Poderes**: não existe botão de poderes no conjunto do host (`touch.cpp`
   `kButtons` é o do Black). O slot `grenade` (LT) foi deixado visível como
   slot dos poderes até o agente dos hooks dar ao Darkwatch o seu próprio
   botão/mapeamento — ele é quem renomeia/remapeia os botões (`fire`, `aim`,
   `mode`, `suppressor`, `grenade`) para as ações do Darkwatch.
2. **Pulo**: não existe botão de pulo no conjunto do host. O `crouch`
   (agachar) existe; o pulo depende do mapeamento dos hooks (botão A do pad)
   ou de um botão novo no host — fora deste escopo (sem tocar em `touch.cpp`).
3. **Rótulos dos botões**: os textos ("Grenade", "Suppressor", "Firing mode")
   vivem no `touch.cpp` e ainda são os do Black — o agente dos hooks os troca
   quando remapear as ações.
4. **Teste no aparelho**: nada disto foi testado em execução (sem build por
   decisão da tarefa): abrir o app e ver o launcher, importar a `.iso`,
   tocar em Jogar, abrir Opções e mudar escala/preset, e confirmar no S23 que
   os botões de tiro/mira ficam sob os polegares. O agente de build compila.
5. **Diálogos da `DarkwatchActivity`**: receberam o tema da paleta, mas os
   textos continuam em inglês (eram do esqueleto do Black); traduzir para
   PT-BR é opcional e ficou fora — o launcher em si está todo em PT-BR.
6. **Ícone adaptativo**: o primeiro plano continua transparente com o fundo
   sendo a arte inteira (mesmo modelo do esqueleto). Se o CowKillers preferir
   o modelo com fundo + primeiro plano separados, é só pedir.
