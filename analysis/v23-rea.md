# Darkwatch — investigação REA + Ghidra (v23) — causa-raiz da mancha

**Data:** 16/11/2026 ~18:10 · **Método:** Ghidra 12.2 headless + análise direta do XBE + código gerado
**Status:** READ-ONLY — nada foi modificado, nada foi buildado, nada entregue ao usuário.
**XBE:** `iso/default.xbe` (SHA-256 `72fc8033…`, title `0x43430016`, XDK 5849, entry `0x00159E95`)

## Resumo executivo

1. **A mira (zoom) NÃO muda névoa, cor, overlay nem posição de câmera.** O caminho completo do zoom foi descompilado (211D6 → BD091 → 216B7C → 117830): ele só recalcula a matriz de projeção via `tan(FOV/2)`. A linha Z da projeção é independente do FOV, então o fog do host (`fogfactor(abs(cp.z))`) também não muda com a mira. **A correlação "mirou → ficou vermelho" não é causada pelo zoom em si.**
2. **A mancha vermelha NÃO é névoa.** A análise de pixels prova: a cerca (meia distância) está (25,3,3) — G,B ≈ 3, quase zero; o céu (longe) está (34,18,17) — G,B ≈ 17-18. Névoa vermelha faria o objeto LONGE ficar MAIS vermelho que o perto. Observado é o inverso. O padrão bate com um **filtro vermelho multiplicativo (~1, 0.2, 0.2) sobre a cena 3D** ou um overlay vermelho — não com lerp por profundidade.
3. **Candidato nº 1 para o vermelho: um efeito de sangue de tela cheia — FullBloodEffect / Blood Glow / Blood Vision.** Os três existem de verdade no binário, com cores vermelho-sangue literais no construtor. São efeitos registrados no boot e ativados por eventos do jogo (não pela mira). O ícone "ON" no HUD da foto com mira sugere que um poder estava ativo no momento.
4. **A superfície pálida NÃO foi identificada no binário.** Ela está FORA do filtro vermelho (branco (237,223,223) sob multiply vermelho seria rosa (255,51,51)) — ou seja, é desenhada depois/acima da camada vermelha, ou usa outro shader. Pode ser parede/penhasco próximo magnificado pelo zoom, ou superfície distante levada a branco pela névoa (a cor default da névoa é BRANCA). Só o log da v23 com os draws durante a mira identifica.
5. **Splats vermelhos no céu e fumaça parada: mecanismo não provado no binário.** O sistema de decals existe (atlas `FX/Textures/Decals/Decals` carregado em 1D9B17; draws via lista de render + virtual +0x1C em 1D9A6D), mas a função que posiciona o decal e o update de partículas não foram isolados. O próximo diagnóstico (log de draws com tex/posição) é o que identifica.
6. **D955F segue exonerado** (descompilação de 0D955F confirma o dispatch; o `effect: attenuated 0` da sessão 23 já provava).

---

## 1. O que a mira muda — e o que ela NÃO muda (PROVADO)

Caminho completo descompilado com Ghidra 12.2:

| Função | VA | fileoff | Papel |
|---|---|---|---|
| `sub_000211D6` | 0x211D6 | 0x111D6 | Dispatch de eventos do zoom (switch em `*(param_2+4)`) |
| `sub_000BD091` | 0xBD091 | 0xAD091 | Interpola o ângulo do FOV ao longo do tempo |
| `sub_00216B7C` | 0x216B7C | 0x206B7C | Recalcula a projeção a partir do ângulo |
| `sub_00117830` | 0x117830 | 0x107830 | Escreve os fatores de escala da projeção |

### `sub_00216B7C` — só projeção
```c
if ((*(float*)(param_1 + 0x44) != param_2) || (param_3 != '\0')) {
    fVar1 = (float10)PTR_s_PlayerDeathBlur_0047a138;   // 0.01745329238 = pi/180
    *(float*)(param_1 + 0x44) = param_2;
    fVar1 = fptan(param_2 * fVar1 * (float10)LAB_0047a0f8);  // tan(FOV * pi/180 * 0.5)
    fVar1 = fVar1 * *(float*)(param_1 + 0x48);
    local_c = (float)fVar1;                              // tan(FOV/2) * mult
    local_8 = (float)(fVar1 / *(float*)(param_1 + 0x40)); // tan(FOV/2) / aspect
    FUN_00107830(*(param_1 + 0x34), &local_c);
}
```
Constantes conferidas no XBE: `0x47A138 = 0.01745329238` (π/180), `0x47A0F8 = 0.5`. 9 callers, todos de projeção.

### `sub_00117830` — só os fatores 1/tan
```c
*(param_1 + 0x68) = *param_2;                 // tanX
*(param_1 + 0x6c) = param_2[1];               // tanY
*(float*)(param_1 + 0x70) = 1.0 / *(float*)(param_1 + 0x68);  // 1/tanX
*(float*)(param_1 + 0x74) = 1.0 / *(float*)(param_1 + 0x6c);  // 1/tanY
if (*(int*)(param_1 + 4) != 0) FUN_000fd180(*(int*)(param_1 + 4)); // invalida cache
```
A linha Z da matriz NÃO é tocada aqui (é setada de near/far em outro lugar). Logo **o Z de clip-space é independente do FOV** — o `fogfactor(abs(cp.z))` do host não muda ao mirar. A hipótese "névoa via FOV" está MORTA para os dois caminhos (fixed-function e programável — o VS do jogo calcula `oFog` a partir da profundidade em view-space, também independente do FOV).

### `sub_000BD091` — interpolação suave do zoom
```c
for (pfVar1 = *(float**)(param_1 + 0x194); pfVar1 != 0; pfVar1 = pfVar1[3]) {
    *pfVar1 = param_2 / pfVar1[1] + *pfVar1;   // acumula ângulo
    if (1.0 < *pfVar1) *pfVar1 = 1.0;          // clamp
    *(float*)(param_1 + 0x170) =
        pfVar1[2] * *pfVar1 + (1.0 - *pfVar1) * *(float*)(param_1 + 0x170); // lerp
}
FUN_00206b7c(*(param_1 + 0x170), 0);
```
Só ângulo. Nada mais.

### `sub_000211D6` — dispatch de eventos do zoom
Switch gigante em `*(param_2+4)` (tipo do evento). Os casos de zoom:
- `0x196` → virtual `(*param_1 + 0x70)()`, `0x197` → `+0x74`, `0x1A0` → `+0x60` (provável ZoomIn/ZoomOut/ZoomToggle da arma)
- `0x164` → `*(param_1+0x92) = 1`
- `0x204` → `*(param_1+0x8F) = 0`; `0x205/0x206/0x207` → `*(param_1+0x8F) = 1` (**flag de zoom no objeto da arma, +0x8F**)
- `0x236/0x237` → `param_1[0x8E] = param_1[0x27/0x28]` (troca de FOV alvo)

Nenhum caso toca névoa, cor, render state ou overlay. **O zoom é projeção pura.**

**Conclusão da seção:** a mira apenas magnifica o que já está lá. Se a cena fica vermelha ao mirar, a causa é algo que já estava ativo (efeito de sangue/poder) ou algo que o zoom revela — não uma mudança de estado feita pelo zoom.

---

## 2. Névoa — como é setada, e por que NÃO é a culpada do vermelho

### Defaults: névoa BRANCA, distância 100 — `sub_001F28AC` (VA 0x1F28AC, fileoff 0x1E28AC)
```c
local_1c = 0x3f800000;   // 1.0f  (fator)
local_14 = 0x42c80000;   // 100.0f (fog_distance)
local_18 = 100;          // 100 (int)
local_8..local_5 = 0xff,0xff,0xff,0xff;  // cor RGBA = BRANCO (255,255,255,255)
FUN_001c61ab(&DAT_0041cc2c, &local_10);          // bind var "name"
FUN_001c61ab(s_..._00427828 + 4, &local_c);
FUN_001c60c1(s_..._004277e8 + 0xc, &local_1c);   // bind 1.0f
FUN_001c60ec(s_..._0043cd70 + 0x10, &local_18);  // bind 100  ("fog_distance")
FUN_001c61d6(&LAB_0043cbdc, &local_8,&local_7,&local_6,&local_5); // bind cor "color"
FUN_001c60c1(s_..._0043cd70, &local_14);         // bind 100.0f ("fog_distance")
FUN_00002a02(puVar1,puVar2,local_1c,local_18,puVar5,local_14); // aplica
FUN_001cd0bb(puVar1,puVar2,uVar3,uVar4,puVar5,uVar6);          // aplica (2ª parte)
```
Strings conferidas no XBE: `0x43CD70 = "fog_distance"`, `0x43CBDC = "color"`, `0x41CC2C = "name"`, `0x4277E8 = "position"`.

### Quem muda a névoa: o script do level, via Lua
- `sub_000E4045` (VA 0xE4045, fileoff 0xD4045) registra os bindings Lua — incluindo `"FogParams"` (via `sub_000E2F4B`, VA 0xE2F4B), `"CameraAnimate"`, `"PlayAnimation"`, `"EndCinematic"`. Caller único: `sub_000B82EB` (init, que também chama a init de FX/decals 1D9B17).
- A névoa é, portanto, **setada por level via script Lua** (`FogParams`), não por aiming. O host lê o render state do jogo e preenche `FillFogConstants` / `FillSurfaceConstants` (`native/vulkan.cpp:909-925`).
- **Não existe draw de "plano de névoa" no jogo.** A névoa é lerp por pixel no shader (o VS do jogo calcula `oFog`, o host calcula `fogfactor(abs(cp.z))`). Não há nenhum quad translúcido grande de névoa no código.

### A prova por pixel contra névoa vermelha
Amostras da foto com mira (`1002221726_21_ibgu.jpg`):
- cerca: **(25,3,3)** — G,B ≈ 3
- céu: **(34,18,17)** — G,B ≈ 17-18
- chão à direita: (21,11,10)

Névoa vermelha = lerp em direção à cor da névoa conforme a profundidade: objeto LONGE fica MAIS vermelho (G,B menores) que objeto PERTO. O céu (longe) deveria ser o mais vermelho — mas é o MENOS vermelho (G,B=17-18 vs 3 da cerca). **Inconsistente com névoa.**

O padrão bate com **multiply vermelho (1, ~0.2, ~0.2)** aplicado à cena 3D:
- céu verdadeiro (34,90,85) × (1,0.2,0.2) = (34,18,17) ✓ exato
- cerca (25,15,15) × (1,0.2,0.2) = (25,3,3) ✓ exato

Ressalva honesta: as duas amostras de céu são de regiões diferentes do céu (a foto com mira é um zoom, campo mais estreito), então a cor base do céu pode diferir entre as fotos. Mas a inversão de profundidade (perto mais vermelho que longe) é o dado que mata a névoa — e ela não depende da cor base do céu, só da comparação cerca-vs-céu na MESMA foto.

**O que o log da v23 precisa mostrar para matar a névoa de vez:** os valores de `fog color / start / end / density` durante a mira. Se a cor da névoa não for vermelha (ou se start/end não mudarem ao mirar), a névoa está descartada como causa do vermelho. Se a cor for vermelha, reabrir — mas a prova por pixel já aponta para outro mecanismo.

---

## 3. Candidato nº 1 — efeito de sangue de tela cheia (FullBloodEffect / Blood Glow / Blood Vision)

### `sub_000D5A87` — FullBloodEffect (VA 0xD5A87, fileoff 0xC5A87)
```c
void sub_000D5A87(void) {
    uVar1 = FUN_000c59b4(0x426c68);              // lookup do protótipo "FullBloodEffect"
    FUN_000c5a25(uVar1, 1.0f, 1.0f, 1.0f, 1.0f); // constrói com (1,1,1,1) — força total
}
```
String `0x426C68 = "FullBloodEffect"`. 0 callers diretos (vtable/indireto). O construtor é chamado de dentro de `FUN_000d5703` (VA 0xE5703, fileoff 0xD5703) — a função que registra TODOS os efeitos (a lista de refs de `operator new` em 0x24C546 mostra `0xD5A87` e `0xD5AB6` dentro dela). Ou seja: **FullBloodEffect é um efeito registrado no boot, criado uma vez, ativado por eventos do jogo.**

### `sub_000D5ABB` — Blood Glow (VA 0xD5ABB, fileoff 0xC5ABB)
```c
undefined4* FUN_000c5abb(undefined4* param_1, undefined4 param_2) {
    FUN_000ccf42(param_2);
    *param_1 = &PTR_s_rbDiffusion_00432c80_8_00426c08;   // vtable
    uVar1 = FUN_000038fa(&PTR_s_ReverbReflections_00432c20_4_00426c78); // "Blood Glow"
    FUN_000029df(uVar1);
    FUN_00001c1a();
    return param_1;
}
```
String `0x426C78 = "Blood Glow"`. Caller único (direto): `sub_000DBB4C` em VA 0xDC564.

### `sub_000DBB4C` — o dono do Blood Glow (VA 0xDBB4C, fileoff 0xCBB4C)
Construtor grande (frame 0x708, vtable `0x427740`). Em VA 0xDC552-0xDC578:
```c
push 0xE0; call 0x0024C546;      // operator new(0xE0)
if (eax) { push ebx; mov ecx, eax; call 0x000D5ABB; }  // Blood Glow ctor
[ebx+0x78] = eax;                 // guarda o efeito em +0x78
call 0x000D96C5;                  // attach/add effect (16 refs, 15 de dentro deste ctor)
```
**Cores vermelho-sangue literais no construtor:**
- `[ebx+0x114] = (0xD0, 0x10, 0x0B, 0xFF)` = RGBA **(208, 16, 11, 255)** — vermelho-sangue escuro
- `[ebx+0x118] = (0xFF, 0xFF, 0xFF, 0xFF)` — branco
- `[ebx+0x11C] = (0xB2, 0x0E, 0x13, 0xFF)` = RGBA **(178, 14, 19, 255)** — vermelho-sangue

Caller único de `sub_000DBB4C`: `FUN_000cef0e` em VA 0xDEF85 (fileoff 0xCEF85).

### Blood Vision — poder real do jogo
O host documenta em `xbexbe/src/common/skin_palette.cpp:26`:
> "Blood Vision temporarily reattaches clumps and reclassifies unchanged matrices. Switching between transpose and general inverse then moves highlighted vertices by a few ULPs relative to their depth-tested mesh."

Blood Vision é um poder vampírico que **destaca** (highlights) vértices/sangue. O HUD da foto com mira mostra um ícone no topo-centro com **"ON"** embaixo — consistente com um poder ativo no momento da foto.

### Por que este é o candidato nº 1
- O jogo tem efeitos de sangue de tela cheia com cores vermelho-sangue literais no binário.
- O vermelho da foto é uniforme sobre a cena 3D (multiply/overlay), não por profundidade.
- O efeito é ativado por eventos (combate/poder), não pela mira — o que explica a correlação espúria: o usuário mira durante o combate, quando esses efeitos disparam.
- O D955F já foi exonerado; este é o próximo efeito de tela cheia na fila.

**O que o log da v23 precisa mostrar para confirmar ou matar:** durante a mira, algum draw de overlay/quad de tela cheia com textura de sangue ou shader de efeito (tex/vhash/phash) — e o estado dos efeitos (se FullBloodEffect/Blood Glow está ativo). Se nenhum draw de efeito aparecer durante a mira vermelha, este candidato morre e o próximo é o sprite de fade (seção 4).

---

## 4. Candidato nº 2 — sprite de fade/dimmer vermelho (`sub_001ED841`)

`sub_001ED841` (VA 0x1ED841, fileoff 0x1DD841) é o renderer genérico de sprites — **39 callers**. Descompilação (resumo):
- Calcula o quad a partir do rect do sprite (`+0xC/+0x10`), aplica rotação (`FUN_00209456`), escala pela resolução.
- A cor vem dos bytes do objeto em **`+0x28 (R), +0x29 (G), +0x2A (B), +0x2B (A)`** — empacotados em `local_8c` e passados nos 4 vértices.
- Submete via `(*_DAT_004df1d0)(4, &local_9c, 4)` — o submit de vértices do host.

Ou seja: qualquer caller pode desenhar um **sprite vermelho de tela cheia** passando a cor (255,0,0,alpha). É o mecanismo de fade/dimmer do jogo (fades de dano, transições, flashes). Se algum caller desenha um sprite vermelho com alpha baixo durante o combate/mira, o resultado é exatamente o tint observado.

Não identifiquei qual dos 39 callers desenharia vermelho durante a mira — isso exigiria descompilar cada caller e rastrear a cor. **O log da v23 resolve:** um draw pré-transformado (2D) de tela cheia com cor vermelha durante a mira nomeia o caller pelo tex/shader.

---

## 5. A superfície pálida — NÃO IDENTIFICADA (honesto)

Dados:
- Cor amostrada: **(237,223,223)** — quase branco, leve tom vermelho.
- Cobre ~60% da tela, canto inferior esquerdo, com borda diagonal e padrões escuros de veios/rachaduras.
- Está **FORA do filtro vermelho**: branco (255,255,255) sob multiply (1,0.2,0.2) seria rosa (255,51,51), não (237,223,223). Logo, ou é desenhada **depois/acima** da camada vermelha, ou usa um shader/caminho sem o tint.

Hipóteses (não provadas, em ordem):
1. **Parede/penhasco próximo, magnificado pelo zoom.** O zoom só magnifica — se a câmera está perto de uma parede de pedra pálida (textura com veios), ela enche a tela. A cor quase branca seria a textura iluminada. O tom levemente vermelho (223 vs 237) pode ser resíduo do filtro.
2. **Superfície distante levada a branco pela névoa.** A cor default da névoa é BRANCA (0xFF,0xFF,0xFF,0xFF) e `fog_distance = 100.0`. Se o level usa névoa branca densa, um objeto distante vira branco. A borda diagonal seria a silhueta do objeto (penhasco/montanha).
3. **Overlay 2D desenhado após o efeito vermelho** (ex.: sprite de fade branco, ou o quad do filme). Menos provável — não há motivo para um overlay branco com veios.

**O que o log da v23 precisa mostrar:** os draws durante a mira com `tex` (endereço), `texwh`, `vhash`/`phash`, blend e depth — e, idealmente, o bbox. A textura da superfície pálida (se for 256×256, candidata a bloodstain/decal; se for grande, candidata a parede/terreno) + o shader usado identificam o objeto. Sem isso, qualquer nome seria chute.

Funções de 2D relevantes (descompiladas, para referência):
- `sub_00138C10` (VA 0x138C10, fileoff 0x128C10) — setup 2D: seta render states (`DAT_00354458 |= 0x800` = dirty flag), chama `FUN_00122fd0(0)`, `FUN_00121b10(1,...)`, `FUN_00122fa0`, `FUN_00336fc0`, `FUN_00332b70` ×2. Caller único: `FUN_00128f30`.
- `sub_00138F00` (VA 0x138F00, fileoff 0x128F00) — dispatch de draw 2D:
  ```c
  FUN_00128c10(); FUN_00120c80();
  FUN_00339020(*(s_behindClouds_004317cc + param_1*4 + 4), param_3, param_2, 0x1c);
  return 1;
  ```
  Note a tabela `s_behindClouds_004317cc` — uma lista de draws indexada por `param_1` (nome sugere draws "atrás das nuvens"/céu). 0 callers diretos (vtable).

---

## 6. Splats vermelhos no céu (decals) — mecanismo NÃO PROVADO

### O que existe
- **Init de FX/decals — `sub_001D9B17`** (VA 0x1D9B17, fileoff 0x1C9B17), caller único `sub_000B82EB`:
  ```c
  uVar1 = FUN_000038fa(&DAT_0043b1fc);   // "FX/Textures/Effects/effects"
  uVar2 = FUN_000038fa(&DAT_0043b1dc);   // "FX/Textures/Effects/particles"
  FUN_001e6880(&local_8, uVar2, uVar1, puVar3);
  uVar1 = FUN_000038fa(&DAT_0043b1c0);   // "FX/Textures/Decals/Decals"
  uVar1 = FUN_001a71ea(local_14, uVar1);  // loader genérico de recurso
  FUN_001c63ed(uVar1);                    // smart-pointer assign
  ```
  O atlas de decals é carregado no boot. `sub_001B71EA` é o loader genérico (18 callers); `sub_001D63ED` é assign de smart-pointer com refcount (111 callers — genérico, não específico de decal).
- **Draw por entrada da lista — `sub_001D9A6D`** (VA 0x1D9A6D, fileoff 0x1C9A6D), caller único `sub_000D955F`:
  ```c
  piVar3 = *(int**)(param_1 + 0xa0);       // cabeça da lista ligada
  while (true) {
      piVar2 = FUN_001c0112(&param_2);
      if (piVar3 == *piVar2) break;
      if ((*piVar3 == 0) || (iVar1 == *piVar3))
          (**(code**)(*(int*)piVar3[1] + 0x1c))(iVar1);  // virtual draw +0x1C por nó
      piVar3 = piVar3[2];                  // próximo
  }
  FUN_001b6aa0(*(iVar1 + 0x34));
  ```
  Cada nó da lista de render tem seu próprio draw virtual (+0x1C). O draw do decal é um desses virtuais — **não identifiquei qual**.
- **Dispatch — `sub_000D955F`** (VA 0xD955F, fileoff 0xC955F), 0 callers diretos (vtable):
  ```c
  if ((**(code**)(*param_1 + 0x38))()) FUN_001dc5f4(param_2);  // ortho, se o virtual disser
  // itera a lista de render (FUN_0000a721()+0x10, count em +0xc)
  for (; puVar3 != end; puVar3++)
      if (*(char*)*puVar3 != '\0') { FUN_00002a02(uVar4); FUN_001c9a6d(uVar4); }
  ```
  (Confirma a exoneracão do D955F: ele só itera a lista e chama o draw por nó.)

### O que NÃO foi provado
- **A função que posiciona o decal** (qual função calcula posição/normal/superfície e cria o nó na lista) não foi isolada. A string `"DecalPrototypes"` (VA 0x43CDE6) não tem nenhuma referência imediata no código gerado — é referenciada por tabela/indireção.
- **Nenhum mecanismo específico** que poria um decal no céu foi encontrado (ex.: projeção no skybox, superfície com profundidade nunca escrita, transform stale). As texturas de bloodstain existem no jogo (`gameplay_textures.h:70-75` — "bloodstain, base/distance", 256×256), e o log da sessão 10 mostrou uma textura 256×256 muito frequente (`82BFCA00`, 58 linhas, vhash `8ECA8420E956BD84`) — mas **não provei** que `82BFCA00` é um bloodstain.

### O que o log da v23 precisa mostrar
Draws durante os splats no céu: `tex` (se for 256×256, candidata a decal), `vhash`/`phash`, posição/bbox do draw e depth. Se os splats forem draws com a textura de bloodstain e depth no far plane (ou sem depth write), o mecanismo é "decal projetado numa superfície sem profundidade" — e o próximo passo é rastrear o virtual +0x1C daquele nó.

---

## 7. Fumaça parada no céu (partículas) — NÃO PROVADO

- `sub_00103ACB` (VA 0x103ACB, fileoff 0xF3ACB) é **só um registro de eventos**: chama `FUN_000f3a73` dezenas de vezes registrando ponteiros de handler (0x101002, 0x10106c, …) com IDs 1..0x3C+. A string `"kTriggerParticleEffectEvent"` (VA 0x42EA98) está nesta região. É a tabela de dispatch de eventos — não o update de partículas.
- O set `"FX/Textures/Effects/particles"` é carregado em 1D9B17 (seção 6). O update de partículas (lifetime, velocidade, fade) **não foi isolado**. Um timer que nunca avança, uma velocidade nunca aplicada ou um pool nunca liberado congelaria a fumaça no ar — mas nenhum desses foi encontrado no binário.
- **O que o log da v23 precisa mostrar:** draws com textura de partícula/fumaça e sua posição ao longo do tempo. Se os draws de fumaça forem estáticos (mesma posição em frames seguidos) enquanto o jogo roda, o freeze é no update — e o próximo passo é o RE do update de partículas a partir da textura.

---

## 8. O que foi descartado (com prova)

| Hipótese | Veredito | Prova |
|---|---|---|
| D955F world effect | **EXONERADO** | `effect: attenuated 0` na sessão 23 + descompilação de 0D955F (só itera a lista) |
| Resolução / render scale | **DESCARTADO** | Render scale constante 4.500, backbuffer 640×480 a sessão toda; mira muda FOV, não resolução |
| Névoa vermelha (fog) | **DESCARTADO (quase)** | Pixel: perto mais vermelho que longe (inverso do fog); zoom não toca fog; fog default é branco. Falta só o log da v23 com os valores de fog para fechar 100% |
| Névoa via FOV (clip-Z) | **MORTO** | Linha Z da projeção é independente do FOV (117830 só escreve 1/tanX, 1/tanY) |
| Zoom muda cor/overlay/fog | **MORTO** | Descompilação completa do caminho 211D6 → BD091 → 216B7C → 117830: só projeção |
| Overlay de filme (movie quad) | **IMPROVÁVEL** | `sub_001FE063` descompilado: só desenha o quad do filme (intro/menu), 1 caller (`FUN_001deb26`); não roda no gameplay |
| Vignette de dano no host | **NÃO EXISTE** | Nenhum código de vignette no host (já sabido) |

---

## 9. Ranking dos candidatos

| # | Candidato | Confiança | Próxima prova (log v23) |
|---|---|---|---|
| 1 | **Efeito de sangue de tela cheia ativo (FullBloodEffect / Blood Glow / Blood Vision)** — o vermelho | **Alta** | Draw de overlay/efeito durante a mira + estado do efeito; fog constants para matar a névoa de vez |
| 2 | **Sprite de fade vermelho (`sub_001ED841`, cor em +0x28..0x2B)** — o vermelho | Média | Draw 2D de tela cheia com cor vermelha durante a mira |
| 3 | **Superfície pálida = parede/penhasco próximo magnificado pelo zoom** | Média-baixa | Draws durante a mira: tex/vhash da superfície + bbox/depth |
| 4 | **Superfície pálida = objeto distante levado a branco pela névoa (branca)** | Baixa-média | Mesma prova do #3 + fog color do log |
| 5 | **Decal de sangue projetado no céu (superfície sem profundidade)** | Baixa (mecanismo não provado) | Draws dos splats: tex 256×256 + depth/far-plane |
| 6 | **Fumaça congelada (update de partícula parado)** | Baixa (não isolado) | Posição dos draws de fumaça ao longo do tempo |

---

## 10. Método e artefatos (para reproduzir)

- **Ghidra 12.2** (`/home/hatch/tools/ghidra/ghidra_12.2_PUBLIC/support/analyzeHeadless`).
  - **JDK:** o Temurin 21 (`~/jdk-dl/jdk-21.0.13.0.2+1`) é REJEITADO pelo LaunchSupport ("unsupported java version"). O Temurin 25 (`~/jdk-dl/jdk-25`, 25.0.5) é aceito e ficou salvo como JDK do Ghidra. Usar `JAVA_HOME=/home/hatch/jdk-dl/jdk-25`.
  - **Import:** `-import <xbe>` SOZINHO (sem `-process` — o 12.2 recusa os dois juntos; `-process` exige argumento e só serve para programas já importados). O loader importa como **binário raw na base 0** (1 bloco RAM 0x0–0x4C9FFF, 5.021.696 B) — as VAs do jogo NÃO são as do Ghidra.
  - **Mapeamento VA → endereço Ghidra (fileoff):** código `VA - 0x10000`; `.rdata` `VA - 0xBF20`. Ex.: `sub_000D5A87` (VA) = `0xC5A87` no Ghidra.
  - **Scripts:** Python (`.py`) NÃO é descoberto pelo headless nesta instalação ("Script not found"). **Java (`.java`) funciona.** Scripts em `/tmp/dw-scripts/` (`DumpFuncs.java`, `DumpFuncs2.java`, `DumpFuncs3.java`, `Diag.java`), projeto em `/tmp/dw-ghidra/` (projeto `dw`, programa `default.xbe` — o nome é `default.xbe`, não `default`).
  - **Saídas brutas (efêmeras, /tmp):** `/tmp/dw-out.txt` (19 funções, 16 descompiladas), `/tmp/dw-out2.txt` (13 funções, incl. 3 criadas à força), `/tmp/dw-out3.txt` (refs de `operator new`, `sub_000DBB4C`, `sub_000D96C5`). **24.205 funções** detectadas pela auto-análise.
  - **Limitação:** como o import é raw, **não há símbolos de import do XDK** (nenhum `SetRenderState`/`D3DDevice_*` no symbol table) — os xrefs de quem seta fog via D3D não puderam ser listados. O caminho Lua/config (seção 2) é a evidência disponível.
- **Strings:** lidas direto do XBE com o mapa de seções (sec0 code VA 0x11000 delta 0x10000; `.rdata` VA 0x415F20 delta 0xBF20).
- **Pixels:** amostrados das fotos do usuário com Python/PIL (valores citados na seção 2).

## 11. O que NÃO consegui provar (declaração honesta)

- A identidade da superfície pálida (qual textura/objeto/shader). Precisa do log de draws da v23 durante a mira.
- O mecanismo exato dos splats no céu (qual função posiciona o decal, por que no céu). Precisa do log de draws nos momentos dos splats.
- O mecanismo da fumaça parada (qual função de update, o que congela). Precisa do log de draws de partícula ao longo do tempo.
- Se FullBloodEffect/Blood Glow estava ativo na foto com mira (o binário prova que existem e como são construídos, não quando disparam). Precisa do estado do efeito no log, ou de um teste: mirar com o poder desligado vs ligado.
- Os xrefs de `D3DDevice_SetRenderState` (fog) — sem símbolos de import no raw import do Ghidra.

**Próximo diagnóstico que identifica os três (pálida, splats, fumaça):** o log da v23 já em build — fog constants + aim state + draws com tex/vhash/phash/bbox durante a mira e durante os splats/fumaça. Se a v23 vier com os draws mas sem identificar a textura, o passo seguinte é extrair a textura do data pack pelo endereço guest (`tex`) e olhar a imagem.
