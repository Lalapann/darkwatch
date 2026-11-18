# Darkwatch v15 — investigação: por que c96=(0,0,16777215,1) no draw do filme

Investigação APENAS — sem build, sem APK, sem alteração de código. Entregue 16/11/2026 ~08:40 -03.
Aval do usuário: investigação ampliada ("use o Rea e o Ghidra e faça inspeção em TODO o código
relacionado ao problema do vídeo").

Método: 6 frentes paralelas (decode do programa do VS; draw no código gerado; seleção de VS no host;
Ghidra no XBE; auditoria completa do host no caminho do vídeo; campos de viewport do device).
Nota honesta de método: as ferramentas MCP do REA não existem neste sandbox, então o trabalho de RE
foi feito com os mesmos motores por baixo — Ghidra headless + análise direta do binário. O projeto
Ghidra da frente 4 foi perdido num restart do runtime no meio da sessão; os itens-chave citados
abaixo foram re-verificados após o restart nos arquivos que sobreviveram (código gerado, fonte do
host, bytes do XBE lidos por parser próprio).

## 0. VEREDITO — causa raiz encontrada (mecanismo provado em código; falta a prova por número)

**O jogo ESCREVE c96/c97 antes de cada draw do filme — mas computados a partir de campos do
device D3D que estão zerados no host Android.** O draw do filme passa por `sub_00138C10`, que
seleciona o VS B0000C61 **e** escreve `c96/c97` via `SetVertexShaderConstant1Fast(96/97, …)`,
com valores derivados do viewport do device. Num sistema funcionando (viewport 640×480):
`c96=(0.003125, −0.0041667, 16777215, 1.0)`, `c97=(−1, 1, 0, 0)` — e `oPos = v0·c96 + c97`
mapeia o quad 640×480 para NDC. No Android o log mostra `c96=(0,0,16777215,1)`,
`c97=(0,0,0,0)`: só o `z` está certo (16777215) — o que prova que o cálculo RODOU; os
componentes X/Y vieram zerados porque os campos que os alimentam estão zerados:

- `dev+0x96C` / `dev+0x970` (**BackBufferScale**): **nunca escritos no host Android** — ficam
  `0.0` desde o `memset` do `CreateDevice`. O único escritor persistente no código guest
  (`sub_0034A400`, escreve 1.0) é inalcançável: sua cadeia morre no `Direct3D_CreateDevice`
  original, que é HLE e nunca executa. **O runtime do PC (upstream) escreve `1.0/1.0` nesses
  campos no `CreateDevice`; o host Android compilado perdeu exatamente esse trecho**
  (linhagem do fork Black).
- `dev+0xEF8` / `dev+0xEFC` (**ScreenSpaceOffset**): **nunca escritos** — o HLE
  `SetScreenSpaceOffset` só guarda no lado host, embora o jogo chame a função 5×.

Todo o resto do caminho já estava provado inocente e continua: tradutor, seleção de VS, backend
Vulkan, textura, sampler, descriptor, draw. **O fix implicado é espelhar o upstream no
`CreateDevice` do host (escrever `1.0/1.0` em BackBufferScale) e o store `x+0.53125`/`y+0.53125`
no HLE `SetScreenSpaceOffset`** — não é um valor chutado, é o valor exato que o host do PC
escreve. Ver §9 para o passo exato da v16 (diagnóstico + fix).

Ressalva honesta sobre a fórmula (não muda o mecanismo): a forma fechada de c96/c97 relayada
pelo Ghidra (§4.3) precisa de uma releitura de `sub_00138C10` antes de ser afirmada ao pé da
letra — lida literalmente, `c96.x=[dev+0x96C]` preveria `1.0` num sistema funcionando, não
`0.003125` (= 2/640); falta um fator (2/W ou equivalente). Em qualquer forma, o fator zero
domina o produto: com os campos em 0.0, X/Y saem zero. A prova por número (§9) decide isso
lendo os campos no draw do filme.

## 1. O caminho do filme, como agora se sabe (cadeia completa)

```
sub_001EEBAF (update/criação da textura 1024×512)
  └─ sub_001FE01C (update por frame: Lock → sub_00301100 → sub_00300CD0 → sub_00300A70 → Unlock)
sub_001EEB26 (gate do fundo do menu, [ecx+0x28] != 0)
  └─ sub_001FE063 (o draw do filme)
       ├─ monta 4 vértices (28 B) em ebp-0x84
       ├─ state-list: SetState(3,3), SetState(4,3), SetState(1, textura)   [getter 0x131B10 / setter 0x132B60]
       ├─ call [0x4DF1D0] = sub_00138F00(4, vértices, 4)                    ← O DRAW
       │    ├─ sub_00138C10()   (setup 2D: seleciona o VS, escreve c96/c97)
       │    ├─ sub_00130C80()   (flush dos render states enfileirados)
       │    └─ DrawVerticesUP(6=TRIANGLEFAN, 4, vértices, 0x1C=28)
       └─ state-list reset + destroy
```

Criação dos VS do filme: `sub_00138AB0` (único caller `0x128977`). Instalação da tabela de
dispatch `[0x4DF1C0]/[0x4DF1C4]/[0x4DF1D0]`: `rep movsl` em `0x12965A`, copiando 14 dwords da
tabela estática em `0x492D40`.

## 2. Frente 1 — o programa do VS, decodificado à mão: o tradutor está CERTO

Localização do `func`: `D3DDevice_CreateVertexShader` (`android/src/d3d/d3d8.cpp:1057-1084`),
call sites em `android/generated/game/x86_recomp.37.cpp:15499-15556` (`sub_00138AB0`, 3 shaders
em sequência). XBE verificado (SHA-256 `72fc8033…50d7`); seção `.rdata` VA `0x00415F20`,
`fileoff = VA − 0x1BF20`. Os programas estão no XBE (dados estáticos, não memória de runtime).

| handle (log) | func | header | instruções | decl | tokens de decl |
|---|---|---|---|---|---|
| `B0000C61` | `0x004316D8` | `0x00042078` | **4**, type `0x2078` | `0x4317EC` | **5**: `20000000 40420000 40400001 40220002 FFFFFFFF` |
| `B0000C71` | `0x0043171C` | `0x00032078` | **3**, type `0x2078` | `0x431800` | **4**: `20000000 40420000 40400001 FFFFFFFF` |
| (3º shader) | `0x00431750` | `0x00032078` | 3, type `0x2078` | `0x431810` | 4: `20000000 40420000 40220001 FFFFFFFF` |

Decode do **B0000C61** (bytes do XBE, offsets `0x4257BC/CC/DC/EC`):

| instr | bytes | semântica |
|---|---|---|
| 0 `@0x4316DC` | `00000000 042C201B 0C3613FC 2E001804` | `R0.xyz = c[97].xyz; oPos.w = 1/v0.w;` (mov + rcp, `cr=97`) |
| 1 `@0x4316EC` | `00000000 0020021B 0836106C 2070F818` | `oD0 = v1;` |
| 2 `@0x4316FC` | `00000000 0020041B 0836106C 2070C848` | `oT0.xy = v2.xy;` |
| 3 `@0x43170C` | `00000000 008C001A 08341868 1070E801` | `oPos.xyz = v0.xyz*c[96].xyz + R0.xyz;` (mad, `cr=96`, last=1) |

`B0000C71` = bytes idênticos aos das instruções 0, 1 e 3 (sem o `oT0`, coerente com a
declaração dele não ter o token `40220002` de `v2`). Declarações: VS-A v0=FLOAT4 (16 B, off 0),
v1=D3DCOLOR (4 B, off 16), v2=FLOAT2 (8 B, off 20), stride **28**; nenhuma das três tem token
CONSTMEM — nenhuma constante embutida. Reimplementação fiel de `VertexProgramHlsl` sobre esses
bytes reproduz o HLSL do log da sessão 45 **byte a byte nos 4 blocos**; `Src()` emite `c[cr]`
verbatim, sem somar 96 — o campo guest já é o índice do host.

**Hipótese (i) — "o tradutor mapeia errado as constantes" — MORTA por prova direta.** O programa
lê c96/c97 com os campos crus 96/97; não há `c-38/c-37` (slots 58/59) em nenhuma instrução; não
lê c0/c1 para nada.

## 3. Frente 2 — o draw no código gerado: a conclusão anterior estava errada (corrigida pelo Ghidra)

A frente do código gerado concluiu que "o jogo não seleciona nenhum VS e não escreve nenhuma
constante no caminho do filme" e declarou a hipótese do VS stale "provada como mecanismo". **Essa
conclusão está SUPERSEDEDA pela frente do Ghidra (§4)**: ela não resolveu o alvo do `call
[0x4DF1D0]` (ponteiro em BSS, sem escrita imediata no binário) e tratou a ausência de chamadas
D3D por nome em `sub_001FE063` como ausência de seleção/constantes. O que ela acertou e fica:

- `sub_001FE063` (`x86_recomp.63.cpp:9936-10193`): monta os 4 vértices XYZRHW de 28 B
  (`y = 0.0` cru nos 4, coberto pelo hook), state list com exatamente 3 entradas
  (`1`=textura, `3`=3, `4`=3 — stage states `COLORARG2`/`ALPHAOP`, nenhum handle), hook
  `DarkwatchFitMovie` (só vértices/UVs, sem constantes), draw por ponteiro `(4, ptr, 4)`,
  restore + dtor. Nenhuma chamada D3D por nome, nenhum `BeginPush`/`EndPush`.
- Enumeração no jogo inteiro: 11 call sites de `SetVertexShader`, 2 de `SelectVertexShader`,
  1 de `LoadVertexShader`, 25 de `SetVertexShaderConstant*` (todos no render 3D/materiais,
  arquivos 77/56/37/108/106) — **zero** no caminho do filme *em chamadas diretas por nome*.
  A seleção/constantes do filme chegam por **indireção** (dispatch `[0x4DF1D0]`), que a frente
  não resolveu.
- Correção que fica: a identidade antiga da v4 (`[0x4DF1D0] = sub_0011B650`) está **morta por
  leitura direta** — `sub_0011B650` (`34.cpp:5993-6077`) é um helper de lookup de string, sem
  chamada D3D. O Ghidra confirma o alvo real (§4.2).
- O único `SetVertexShader(0)` (fixo) do jogo está em `sub_00129500` (`35.cpp:19273`), sem
  nenhum chamador — código morto no caminho do filme.
- Identidades em aberto (não mudam os vereditos): `[0x4DF1C0]`/`[0x4DF1C4]` são o par Get/Set
  de stage state/textura (prova estrutural); `[0x4DF1B8]` é o float global lido como `z` dos
  vértices (BSS, valor em runtime desconhecido estaticamente).

## 4. Frente 4 — Ghidra no XBE: o draw existe, o VS é selecionado, c96/c97 são computados

### 4.1 `sub_001FE01C` — correção de ordem
Lock → `sub_00301100` → `sub_00300CD0` → `sub_00300A70` → Unlock. Não existe `0x30C810`
nesta função (o brief dizia Lock → `sub_00300A70` → `sub_0030C810` → Unlock — errado).
`sub_00300A70` chama internamente `00308000`, `00300B60`, `00301230`, `0030C8A0`; strings de
erro citam `mwPlyFxCnvFrmARGB8888`. Único caller: `0x1EEC18` (dentro de `sub_001EEBAF`).

### 4.2 O dispatch — `[0x4DF1D0] = sub_00138F00` (resolvido)
A tabela estática em **`0x492D40`** (14 dwords) contém `[+0x10]=0x00132B60` (setter),
`[+0x14]=0x00131B10` (getter), `[+0x18]=0x00138E30`, `[+0x1C]=0x00138E90`,
`[+0x20]=0x00138F00`, `[+0x24]=0x00138F30`. O case em **`0x12965A`** copia a tabela inteira
(`rep movsl`) para a struct destino (base `0x4DF1B0`), instalando `[0x4DF1C0]=0x132B60`,
`[0x4DF1C4]=0x131B10`, `[0x4DF1C8]=0x138E30`, `[0x4DF1CC]=0x138E90`,
**`[0x4DF1D0]=0x138F00`**, `[0x4DF1D4]=0x138F30`. Por isso nenhum `mov [0x4DF1D0], imm`
existe na imagem — o dispatch é populado em runtime. No port ele funciona (a sessão v14
chegou ao draw com o VS B0000C61 carregado).

`sub_00138F00`:
```c
FUN_00138c10();                                            // setup 2D
FUN_00130c80();                                            // flush render states
FUN_00349020(DAT_004317d0[param_1], param_3, param_2, 0x1c);  // D3DDevice_DrawVerticesUP
```
`0x349020` = `D3DDevice_DrawVerticesUP` (`image_symbols.h:79`); `DAT_004317D0 = {0,2,4,5,6,7,1}`
→ com arg 4: **`DrawVerticesUP(6=TRIANGLEFAN, 4, vértices, 0x1C=28)`**.

### 4.3 `sub_00138C10` — o setup 2D (seleciona o VS + escreve c96/c97)
```c
FUN_00132fd0(0);                       // D3DDevice_SetPixelShader(0)
FUN_00131b10(1, &local_34);            // GetState(1) = textura
uVar1 = (local_34 == 0) ? DAT_004ae730 /* VS-B */ : DAT_004ae72c /* VS-A */;
FUN_00132fa0(uVar1);                   // cached SetVertexShader (cache 0x4AE5D8)
FUN_003456f0(&local_30, &local_20);    // vetores derivados do viewport
FUN_00346fc0(&local_20, local_1c);     // local_20=[dev+0x96C], local_1c[0]=[dev+0x970]
FUN_00342b70();  // SetVertexShaderConstant1Fast(96, &local_20)
FUN_00342b70();  // SetVertexShaderConstant1Fast(97, &local_30)
```
- **No caminho do filme a textura existe, logo o VS selecionado é o VS-A (`0x4AE72C` =
  B0000C61).** VS-B só sem textura; VS-C só via `sub_00138B60` (outro caminho, caller único
  `0x139840` — não é o do filme; a análise anterior que apontava o `0x138B60` como escritor
  estava errada).
- Os valores (prova por aritmética de stack no código gerado de `sub_00138B60`, mesmo epílogo,
  `x86_recomp.37.cpp:15606-15708`):
  - **c96 = {[dev+0x96C], [dev+0x970], ([dev+0xEF4]−[dev+0xEF0])·[dev+0x948], 1.0}**
  - **c97 = {fVar6, fVar7, 0, 0}**, com `fVar6 = (float)(int)[dev+0xEE0]·[dev+0x95C] +
    [dev+0xEF8]` e `fVar7 = (float)(int)[dev+0xEE4]·[dev+0x960] + [dev+0xEFC]`.
  - Num sistema funcionando (viewport 640×480): `c96 = (0.003125, −0.0041667, 16777215, 1.0)`,
    `c97 = (−1, 1, 0, 0)`. **Ressalva (§0):** a forma fechada precisa de uma releitura de
    `sub_00138C10` no Ghidra — lida literalmente, `c96.x=[dev+0x96C]` preveria `1.0`, não
    `0.003125`; falta um fator (2/W ou equivalente) e um passo de normalização em c97.
- `sub_00130C80`: flush do pushbuffer de render states (percorre `DAT_004DEE00`; chama
  `D3DDevice_SetRenderStateNotInline` `0x345690` quando difere).
- `sub_001EEBAF`: criação da textura via `sub_001222C0(v, u, 0x20, 0x504)` — 1024×512 POT.
  `sub_001EEB26`: gate `[ecx+0x28] != 0`; callers `0x1EB604`, `0x000E4F6E`, `0x1F0A25`.

### 4.4 Respostas do Ghidra
- **O jogo escreve (1,1,1,1) como c0 em ALGUM lugar antes do draw? NÃO.** Nenhum
  `SetVertexShaderConstant*` escreve o registrador 0 com `(1,1,1,1)`; os writes de reg 0
  sobem da tabela runtime `0x4BA870` (zeros no arquivo). O único literal `1.0` no caminho é
  o `c96.w = 0x3F800000` hardcoded em `sub_00138C10`/`sub_00138B60`. E o VS do filme nem lê
  c0/c1 (§2).
- **Qual VS o jogo seleciona? VS-A, handle `0x4AE72C` = B0000C61** (fixo, não por handle
  variável), via `sub_00138C10` → `SetVertexShader` com cache.
- **Divergência gerado×XBE no caminho do filme: só uma** — o hook port-only
  `DarkwatchFitMovie` inserido em `sub_001FE063` entre o apply e o `call [0x4DF1D0]`
  (`x86_recomp.63.cpp:10159`). Só ajusta UVs/quad e loga; não toca em VS nem constantes —
  **não é a causa**.

## 5. Frente 3 — seleção de VS no host: HLE, não pushbuffer; sem stale

`android/src/d3d/d3d8.cpp` (host, compilado); SDK idêntico em lógica (só difere o bloco `vsdef`).

| Entry point | Linhas | Passa por `LoadVertexProgramHandle`? |
|---|---|---|
| `D3DDevice_SetVertexShader` | :1109–1123 | **Sim** (`:1115`, `select=true`) se `h & 1`; `h` par (FVF) vai ao ramo fixo |
| `D3DDevice_LoadVertexShader` | :1153–1158 | **Sim** (`:1157`, `select=false`) — só carrega no banco |
| `D3DDevice_SelectVertexShader` | :1227–1252 | **Não** — caminho próprio (atualiza `vs_handle`+`vs`, sem defs, sem `vsdef`) |
| `D3DDevice_LoadVertexShaderProgram` | :1198–1210 | **Não** — upload cru; sob `#if HAS_…` default 0 |

`LoadVertexProgramHandle` (`:1003–1055`) é o único lugar que carrega os defs e loga `vsdef`
(comentário `:1016`, também no SDK: *"Declaration constants are part of the handle's load
packets, never part of Select or raw upload"*). **O pushbuffer NÃO seleciona VS**: `Walk`
(`:1579–1600`) e `EndPush` (`:1627–1660`) tratam só constantes (`ApplyVertexConstantMethod`,
`0x1EA4`/`0xB80–0xC00`) e vértices imediatos. A premissa "seleção via pushbuffer pula os
defs" é falsa — não existe seleção via pushbuffer neste host.

**B0102FC1 sem `vsdef` — correção de contagem:** o log da sessão 45 tem **16** linhas
`movie: vsdef` (não 14 — conferido por `grep -c` = 16), todas B0000C61/B0000C71, a última aos
8,804 s. O cap do diagnóstico (`vsdef_absent < 16`, `:1033`) foi **exatamente atingido** aos
8,804 s. Explicação mais provável: caminho `SelectVertexShader` (`Load`+`Select`, idiomático
do XDK para shaders de gameplay; os VS do filme são re-`Set`ados a cada ~2 s). Mas um
`Set`/`Load` tardio depois do cap também não logaria — **sem probe não se decide** (ver §9).

**Stale — nenhum caminho faz o host ignorar a seleção:** handle 0/FVF muda o estado
explicitamente (`:1117–1122`, `vs = nullptr`); `Select` com handle 0 mantém o handle por
semântica XDK e republica o programa; erro no `Select` deixa handle novo + `vs` antigo mas
bloqueia os draws (`g_vertex_program.error`); cache por hash (FNV-1a 64-bit, `VertexKey`
inclui `regs`+`decode`) não colide na prática; backend lê `s.vs_handle` e `s.vs` do mesmo
snapshot. **Hipótese (ii) — "VS errado/stale bound no draw do filme" — MORTA** (o jogo
seleciona o B0000C61 explicitamente, §4.3, e o host o preserva corretamente).

**D3D12 (PC) × Vulkan para `vs_handle==0`/VS fixo: idênticos** (mesma `ClassifyShaders`,
mesma chave, mesmo cbuffer `s.vsc` inteiro). A única diferença comportamental é o `QuadHlsl`
do D3D12 (draw ≤6 vértices sem Z → wrap do VS/PS, `d3d12.cpp:2392,2432,2455`) — ausente no
Vulkan. Para VS programável, o `sub("o.pos = cp;")` nem casa com o epílogo do programa; no
máximo 1 texel de borda. **Não explica o preto** (ver §6).

**Defs — porta fechada por dois motivos:** os VS do filme têm `ndefs=0` (declarações sem
`D3DVSD_CONST`) e passam pelo caminho que carrega defs (aparecem no `vsdef`).

## 6. Frente 5 — auditoria do host no caminho do vídeo: o backend Vulkan está limpo

`VulkanBackend::Draw` (`android/native/vulkan.cpp:3370`): Assemble (raw, ver abaixo) →
targets → VS (`ClassifyShaders` `:851`, `EnsureVertexShader` `:2715`) → `BindStageTextures`
(stage 0 = filme 1024×512, fmt `0x06`, guest texture, `UploadTexture` + `Transition` para
`SHADER_READ_ONLY_OPTIMAL`) → skips (`GlowComposite` não dispara, `gw=0`; `pipe=1`) → PS fixo
→ pipeline → **constantes** (`Alloc vc = Constants(s.vsc.data(), sizeof(s.vsc))`, `:3435`:
cópia **integral, byte a byte, sem conversão**; `sizeof(s.vsc)=3072`) → uploads → `BindSet` →
`vkCmdDrawIndexed`/`vkCmdDraw`. Tudo no mesmo command buffer, uploads antes do draw;
`BeginRender` usa LOAD. A guarda de ring (`:3420`) impede qualquer flush entre a alocação de
`vc`/`dc` e o draw.

- **O shader lê exatamente `s.vsc[96]/s.vsc[97]`**: `Constants()` (`:1896–1900`) copia 3072 B
  verbatim; HLSL `cbuffer VC : register(b0) { float4 c[192]; }` (`shaders.cpp:58`); `Src()`
  emite `c[96]`/`c[97]` literais. Nada reordena, transpõe ou faz clamp.
- `VertexProgramHlsl` (`shaders.cpp:650–722`): sem branch por tamanho de programa (3–4
  instruções passam pelo mesmo laço); sem tratamento especial para "sem defs"; `Hooks().VertexProgram`
  (skinning) é no-op por guarda (programa do filme tem 12–16 palavras, a guarda exige 72–116).
- `vertex.cpp`: caminho **raw** confirmado (`XBE_RAW_VERTICES` default 1; vértice de 28 B:
  v0=FLOAT4, v1=D3DCOLOR, v2=FLOAT2 — todos legíveis em raw; nenhuma linha `vertex: converted`
  durante o filme). `PixelHlsl` fixo (`ff0op=4` MODULATE → difuso × textura) correto;
  `proj` setado é o comportamento documentado.
- `shader_preparation.cpp`: `ReadProgram` só valida + copia (não reescreve); o VS do filme
  **não está no catálogo** e é compilado em runtime por `EnsureVertexShader`; `MakePreparationPixelKey`
  não é usada pelo draw. Nada na preparação muda o que o draw usa.
- `DarkwatchFitMovie` (`graphics_cinematic.cpp:107–192`) só reescreve vértices guest; não
  toca constantes, texturas ou estados.
- Divergências D3D12 × Vulkan encontradas (tabela completa no relatório da frente): QuadHlsl
  ausente no Vulkan; patch Vulkan-only `oPos.w==0 → 1` (só ajuda o Android); `FillSurfaceConstants`/
  `FillFogConstants` equivalentes aqui (sem MSAA; fog off); cbuffer equivalente; alpha func
  equivalente. **Nenhuma é capaz de transformar um quad de área zero num quad fullscreen.**
- **Higiene (não é o vídeo):** portar o `quad` do D3D12 para o Vulkan (`ClassifyShaders` +
  `QuadHlsl` + salt na `VertexKey`) — efeito esperado: no máximo 1 texel nas bordas.

**Consequência:** o colapso `oPos=(0,0,0)` é consequência fiel de um `vsc` que já chega errado
ao backend. A diferença PC/Android não está no backend — está **antes** dele, no device (§7).

## 7. Frente 6 — os campos de viewport do device: o mecanismo, provado em código

Base do device: `kDevice = 0x354900` (`image_symbols.h:513`); `DAT_003548F8` é a variável-ponteiro
`D3D_pDevice` (`:525`). Não existe `struct CDevice` em C no host: o device guest é acessado
por offsets crus (`R32`/`W32`/`HostPtr`/`memcpy`, `Dev`/`SetDev` em `d3d8.cpp:133-134`),
offsets das macros `XDK_CDevice_*` geradas de `third_party/XboxXBERecomp/xdk/5849/layout.toml`
(`CDevice_Size = 0x24A0`).

| Offset | Campo | Host Android escreve? | Onde |
|---|---|---|---|
| `+0x948` | `CDevice_ZScale` | **SIM — 16777215.0** | `android/src/d3d/d3d8.cpp:385` (`ApplyDeviceTargets`) |
| `+0x95C` | `CDevice_SuperSampleX` | **SIM — 1.0** | `:383` (CreateDevice) e `:248` (`UpdateViewportConstants`) |
| `+0x960` | `CDevice_SuperSampleY` | **SIM — 1.0** | `:384` e `:249` |
| `+0x96C` | `CDevice_BackBufferScale` | **NÃO — fica 0.0** | Nenhuma escrita em todo `android/src/` (só o `memset` 0 de `:406`) |
| `+0x970` | BackBufferScale+4 | **NÃO — fica 0.0** | Idem |
| `+0xEE0` | Viewport X | **SIM** | `UpdateViewportConstants`, `:261-270` |
| `+0xEE4` | Viewport Y | **SIM** | `:261-270` |
| `+0xEE8` | Viewport W | **SIM** | `:261-270` |
| `+0xEEC` | Viewport H | **SIM** | `:261-270` |
| `+0xEF0` | Viewport MinZ | **SIM** | `:261-270` |
| `+0xEF4` | Viewport MaxZ | **SIM** | `:261-270` |
| `+0xEF8` | `CDevice_ScreenSpaceOffset` | **NÃO — fica 0.0** | Nenhuma escrita em todo `android/src/` |
| `+0xEFC` | ScreenSpaceOffset+4 | **NÃO — fica 0.0** | Idem |

`D3DDevice_SetViewport` HLE existe (`android/src/d3d/d3d8.cpp:696-704`) e mantém o struct de
viewport (`UpdateViewportConstants`, `:237-270`: espelha X/Y/W/H/MinZ/MaxZ no device e escreve
`vsc[58]/vsc[59]` — exatos no log da v14). `D3DDevice_SetScreenSpaceOffset` HLE existe
(`:713-720`) mas só guarda em `g_state.ss_offset_x/y` e chama `UpdateViewportConstants()` (que
usa esses valores só para `vsc[59]`) — **nunca escreve `dev+0xEF8/+0xEFC`**. No XDK original,
essa função armazena `x+0.53125` / `y+0.53125` (`layout.toml:29`). O jogo **chama** a função:
5 call sites (`x86_recomp.107.cpp:18877,19021,19146` a partir de `D3D_InitDefaultState`, e
`x86_recomp.87.cpp:18393,19490`) — no hardware real esses campos seriam `arg+0.53125`
(não-zero no caso normal); no Android ficam `0.0`.

**Os seis sites guest da seção D3D** (mapeados por `x86_func_mapping.cpp`, lidos em
`x86_recomp.107.cpp`): nenhuma das 4 funções é import nomeado — são `X86_WEAK_FUNC` sem
override do host, ou seja, o código guest **RODA**. Mas nenhuma popula os campos de forma
persistente:

| Site | Função | O que faz | Roda? |
|---|---|---|---|
| `0x346577` | `sub_00346550` (`107.cpp:8039`) | **LEITOR** de `[dev+0x96C]/[dev+0x970]` | Sim (guest) |
| `0x34738B` | `sub_00347380` (`107.cpp:10592`) | **LEITOR** de `[dev+0x96C]/[dev+0x970]` | Sim (guest) |
| `0x347973/96/BF` | `sub_00347930` (`107.cpp:11538`) | Set/restore com efeito líquido **ZERO** (salva, escreve o arg, chama `sub_00347380`, restaura) | Sim (guest) |
| `0x34A4CD` | `sub_0034A400` (`107.cpp:19369`) | **O ÚNICO escritor persistente**: `fstp [esi+0x96C]` (`0x34A4CB`) e `fstp [esi+0x970]` (`0x34A4E4`), valor `float((MultiSampleType>>4)&0xF)` = **1.0** nos present params padrão | **NÃO — cadeia morta** |

**A cadeia morta (prova por chamadas):** `sub_0034A400` tem um único caller, `sub_0034A9A0`
(`107.cpp:20838`); `sub_0034A9A0` tem um único caller, o corpo original de
`Direct3D_CreateDevice` = `sub_00348110` (`107.cpp:12984`; `game.toml:165`:
`Direct3D_CreateDevice = 0x348110`). `Direct3D_CreateDevice` é HLE
(`android/src/d3d/d3d8.cpp:389`) — o mecanismo HLE (`hle.h:110-114`: *"the strong definition
replaces the recompiled weak one"*) faz as chamadas resolverem para o host; o corpo original
**nunca executa**, e com ele nunca executam `sub_0034A9A0` nem `sub_0034A400`. Não é o caso do
stub do HRTF (v1): aqui não há stub vazio — o HLE **substitui** o original por uma
reimplementação que tem de espelhar cada campo que o init original setava, e a reimplementação
do `CreateDevice` Android esqueceu o BackBufferScale (e também `AutoDepth`/`DisplayFlags`,
que o upstream escreve).

**PC × Android — correção de caminho:** `~/workspace/darkwatch-android/xbexbe/src/d3d/d3d8.cpp`
**não existe** — `xbexbe/src/` só tem `common/` e `tools/`; o runtime do PC é
`third_party/XboxXBERecomp/runtime/xdk/d3d8.cpp`. Prova adicional: `android/sdk/runtime/xdk/d3d8.cpp`
é **byte-idêntico** a ele. Diff relevante Android × PC/upstream: `UpdateViewportConstants`
funcionalmente idêntica (exceto o Android multiplicar `vsc[58].xy` por `g_view_scale`);
`SetViewport` e `SetScreenSpaceOffset` HLE idênticos nos dois (o gap do ScreenSpaceOffset é
comum); **`CreateDevice` é a divergência**: o PC escreve
(`third_party/.../d3d8.cpp:350-355`):
```cpp
// fields the library's init sets that inlined library code and the default states read
if (XDK_CDevice_AutoDepth != xdk::kUnknown) SetDev(XDK_CDevice_AutoDepth, g_depth);
if (XDK_CDevice_BackBufferScale != xdk::kUnknown) {
    std::memcpy(HostPtr(kDevice + XDK_CDevice_BackBufferScale), &one, 4);
    std::memcpy(HostPtr(kDevice + XDK_CDevice_BackBufferScale + 4), &one, 4);
}
```
O Android (`ApplyDeviceTargets`, `android/src/d3d/d3d8.cpp:376-386`) escreve só
`SuperSampleX/Y = 1.0` e `ZScale` — **o bloco `BackBufferScale` (e os de `AutoDepth`/
`DisplayFlags`) não existe**. `host-ref/black-android` e `Black-Android` também não têm
`BackBufferScale` (grep vazio) — a perda vem da linhagem do fork Black. **O host Android
compilado é o outlier frente ao upstream atual.** Isso responde a pergunta em aberto da
frente 5: o PC **não** vê `c96=(0,0,16777215,1)` — ele vê os valores certos, porque o
`CreateDevice` dele popula o BackBufferScale.

**Assinatura do sintoma = assinatura do mecanismo:**
- `c96.z = 16777215` correto ⟷ `(MaxZ−MinZ)·ZScale`: MinZ/MaxZ mantidos pelo HLE `SetViewport`,
  ZScale mantido pelo `CreateDevice`. Todos os insumos certos ⇒ `z` certo.
- `c96.x = c96.y = 0` ⟷ dependem de `[dev+0x96C]/[dev+0x970]`, que são `0.0` no Android
  (memset + nenhum escritor vivo) e `1.0` no PC/hardware real.
- `c97 = (0,0,0,0)` ⟷ os adendos `[dev+0xEF8]/[dev+0xEFC]` também são `0.0` no Android.

## 8. Veredito sobre as três hipóteses do brief original

| Hipótese | Veredito | Prova |
|---|---|---|
| (i) O tradutor mapeia errado as constantes do programa | **MORTA** | Decode à mão dos bytes do XBE (§2): o programa lê os campos crus 96/97; HLSL byte-idêntico ao dump v11. |
| (ii) VS errado/stale bound no draw do filme | **MORTA** | O jogo seleciona o B0000C61 explicitamente via `sub_00138C10` → `SetVertexShader` com cache (§4.3); o host preserva a seleção corretamente (§5). A conclusão da frente do código gerado ("stale provado") estava errada por não resolver o dispatch `[0x4DF1D0]`. |
| (iii) O jogo genuinamente nunca fornece (1,1,1,1) e o host precisa suprir | **REFINADA / SUPERSEDEDA** | O jogo **fornece** c96/c97 — via `SetVertexShaderConstant1Fast` em `sub_00138C10`, computados do device. O que falta não é o jogo escrever, e sim **o host manter os campos do device que o cálculo lê**. A causa raiz é o §7: `CreateDevice` do host Android perdeu o bloco `BackBufferScale` do upstream (e o HLE `SetScreenSpaceOffset` não espelha o store `x+0.53125`). |

**Em uma frase:** o vídeo é preto porque o `CreateDevice` HLE do host Android não escreve
`1.0/1.0` em `BackBufferScale` (`dev+0x96C/+0x970`) — o único escritor guest desses campos
morreu junto com o `Direct3D_CreateDevice` original (HLE) — e o `SetScreenSpaceOffset` HLE
não espelha o store em `dev+0xEF8/+0xEFC`; o setup 2D do jogo (`sub_00138C10`) lê esses
campos zerados, computa `c96.x=c96.y=0` e `c97=0`, e o VS do filme colapsa o quad para
`oPos=(0,0,0)`.

## 9. Próximo passo EXATO — v16 (diagnóstico + fix, numa só build)

### 9.1 Diagnóstico — provar por número (tag nova)
Estender a instrumentação `movie:` da v14. No HLE `SetVertexShaderConstant1Fast` quando
`reg==96 || reg==97` (ou no hook de draw antes do primeiro draw do filme), despejar os 11
dwords do device (base `0x354900`):

```
movie: dev96C=%f dev970=%f vp=%d,%d,%d,%d minz=%f maxz=%f zscale=%f ssx=%f ssy=%f sso=%f,%f
```

Valores previstos no build atual (sem fix): `0.0, 0.0, 0,0,640,480, 0.0, 1.0, 16777215.0,
1.0, 1.0, 0.0, 0.0` — ao mesmo tempo que `c96=(0,0,16777215,1)` / `c97=(0,0,0,0)`. Se o log
mostrar exatamente isso, o mecanismo está provado por número — lendo o que o jogo lê, quando
o jogo lê. (Amostrar em qualquer ponto após o boot dá o mesmo resultado, pois nada muda esses
campos depois do `memset`; amostrar no draw do filme é o que amarra os números ao sintoma.)
**Opcional no mesmo build:** levantar o cap `vsdef_absent` de 16 para 1024
(`android/src/d3d/d3d8.cpp:1033`) ou logar `SelectVertexShader` incondicionalmente — isso
decide a questão em aberto do B0102FC1 (Select vs. cap esgotado, §5).

### 9.2 Fix — espelhar o upstream (arquivo/linha, e por quê)
Em `android/src/d3d/d3d8.cpp`, em `ApplyDeviceTargets` (`:376-386`, chamado pelo
`Direct3D_CreateDevice` HLE `:389`), adicionar o bloco do upstream
(`third_party/XboxXBERecomp/runtime/xdk/d3d8.cpp:350-355`):
```cpp
// fields the library's init sets that inlined library code and the default states read
if (XDK_CDevice_AutoDepth != xdk::kUnknown) SetDev(XDK_CDevice_AutoDepth, g_depth);
if (XDK_CDevice_BackBufferScale != xdk::kUnknown) {
    std::memcpy(HostPtr(kDevice + XDK_CDevice_BackBufferScale), &one, 4);
    std::memcpy(HostPtr(kDevice + XDK_CDevice_BackBufferScale + 4), &one, 4);
}
```
E, secundariamente, no HLE `D3DDevice_SetScreenSpaceOffset` (`:713-720`), espelhar o store do
XDK (`x+0.53125` / `y+0.53125` em `dev+0xEF8` / `dev+0xEFC`, `layout.toml:29`).
**Por quê:** não é um valor chutado — é o valor exato que o host do PC (upstream) escreve e
que o init original do XDK escrevia; o Android é o outlier. O fix é de 4–6 linhas e não toca
em nenhum caminho de render — só popula campos do device que hoje ficam zerados.

### 9.3 Recomendação
**v16 = fix + diagnóstico numa só build.** O fix é mínimo e upstream-provado; o diagnóstico
prova no log que os campos mudaram (e o vídeo aparece). Se o pai preferir diagnóstico puro
primeiro, o dump do §9.1 sozinho decide o mecanismo antes de qualquer mudança de
comportamento. Teste: instalar por cima da v14, intro + menu 1–2 min, mandar o log. Aceite:
`movie: dev96C=1.0` (e `sso` não-zero) + vídeo visível + `c96` próximo de
`(0.003125, −0.0041667, 16777215, 1.0)` (a forma fechada exata do §4.3 ainda precisa da
releitura do Ghidra — o aceite é o vídeo visível e os campos populados, não a casa decimal).

## 10. Itens em aberto (não bloqueiam o veredito)
- Forma fechada exata de c96/c97 em `sub_00138C10` (releitura no Ghidra; §0/§4.3).
- B0102FC1: `Select` vs. cap esgotado — probe do §9.1.
- `sub_0025E2A0` (builder de cache de shaders de material, 12 `CreateVertexShader`) e
  `sub_001CD874` (escreve c96/c100/c104/c114 por outro caminho) — fora do caminho do filme.
- Higiene: portar o `quad` do D3D12 para o Vulkan (§6) — no máximo 1 texel de borda, não é
  o vídeo.
- Correções a análises anteriores registradas aqui: contagem `vsdef` é **16** (não 14);
  `[0x4DF1D0] = sub_00138F00` (não `sub_0011B650`); ordem de `sub_001FE01C` é Lock →
  `sub_00301100` → `sub_00300CD0` → `sub_00300A70` → Unlock; o escritor de c96/c97 no caminho
  do filme é `sub_00138C10` (não `sub_00138B60`); `xbexbe/src/d3d/d3d8.cpp` não existe — o
  runtime do PC é `third_party/XboxXBERecomp/runtime/xdk/d3d8.cpp`.

## Arquivos e linhas citados (conferência)
- XBE: `iso/default.xbe` (SHA-256 `72fc8033…50d7`); programa VS-A `0x4316D8` (arq `0x4257B8`),
  VS-B `0x43171C`, VS-C `0x431750`; tabela de dispatch `0x492D40`; `rep movsl` `0x12965A`.
- Gerado: `android/generated/game/x86_recomp.37.cpp:15499-15556` (criação dos VS),
  `:15712` (`sub_00138C10`), `:16135` (`sub_00138F00`), `:15606-15708` (epílogo de constantes);
  `x86_recomp.63.cpp:9936-10193` (`sub_001FE063`), `:9871-9934` (`sub_001FE01C`);
  `x86_recomp.61.cpp:7710-7745` (`sub_001EEB26`), `:7841` (`sub_001EEBAF`);
  `x86_recomp.107.cpp:8039/10592/11538/12984/19369/20838` (funções da seção D3D);
  `x86_recomp.36.cpp:18158` (`sub_00130C80`); `x86_recomp.60.cpp:9483-9767` (state list).
- Host: `android/src/d3d/d3d8.cpp:133-134` (Dev/SetDev), `:237-270` (`UpdateViewportConstants`),
  `:376-386` (`ApplyDeviceTargets`), `:389` (`CreateDevice` HLE), `:406` (`memset`),
  `:696-704` (`SetViewport`), `:713-720` (`SetScreenSpaceOffset`), `:1003-1055`
  (`LoadVertexProgramHandle`), `:1109-1123` (`SetVertexShader`), `:1227-1252`
  (`SelectVertexShader`), `:1532-1565` (`ApplyVertexConstantMethod`);
  `android/native/vulkan.cpp:851-880, 1896-1900, 2715-2731, 3370-3560, 4011`;
  `android/sdk/runtime/gpu/shaders.cpp:58, 140-157, 586-648, 650-722, 846-935`;
  `android/sdk/runtime/gpu/vertex.cpp:250-260, 355-411, 449-471`;
  `android/sdk/runtime/gpu/d3d12.cpp:2387-2432, 2741-2760, 2777-2837, 3230`;
  `android/src/game/shader_preparation.cpp:249-267, 272-290, 342-396`;
  `android/src/game/graphics_cinematic.cpp:107-192`.
- Upstream: `third_party/XboxXBERecomp/runtime/xdk/d3d8.cpp:344-356` (CreateDevice com
  BackBufferScale); `third_party/XboxXBERecomp/xdk/5849/layout.toml:9-11,27-29`;
  `android/sdk/runtime/xdk/d3d8.cpp` (byte-idêntico ao upstream); `xbexbe/CMakeLists.txt:18,124-134`.
- Log: `~/workspace/user/files/darkwatch_xbe-session_001_45_z56t.log` (886 linhas; `movie: vsdef`
  ×16, `movie: vscwrite seq=0` aos 0,806 s, `movie: vs src` linhas 344–470, `movie: consts`/
  `movie: vsc` aos 11,052 s).
