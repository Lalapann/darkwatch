# Darkwatch-Android v2 — diagnóstico do crash da v1 + build

- **Data:** 15/11/2026
- **Aval:** usuário ("Pode investigar e buildar a v2", 15/11 ~17:54 -03)
- **Escopo:** só o crash — nenhum outro limite conhecido da v1 foi mexido.

## 1. O que era `[0x3C62D4]`

`[0x3C62D4]` é a entrada 0 de uma **tabela de 10 ponteiros de função + count, interna da
biblioteca DSOUND** — a tabela de callbacks de cálculo espacial/3D (HRTF). Não é vtable de
objeto, não é thunk de import e não é ponteiro do XACT:

| endereço | valor instalado | função |
|---|---|---|
| `0x3C62D4` | `0x3AB4A9` | callback de matemática 3D (copia vec3, subtrai se arg1 != 1, chama `sub_003ADAE4`) |
| `0x3C62D8` | `0x3AB4F2` | idem |
| `0x3C62DC` | `0x3AB655` | idem |
| `0x3C62E0` | `0x3AB6EB` | idem |
| `0x3C62E4` | `0x3AB736` | idem |
| `0x3C62E8` | `0x3AB847` | idem |
| `0x3C62EC` | `0x3AB8D7` | idem |
| `0x3C62F0` | `0x3AB9A6` | idem |
| `0x3C62F4` | `0x3ABA48` | idem |
| `0x3C62F8` | `0x3ABAC1` | idem |
| `0x3C62FC` | `0x03` | count |

A tabela é instalada por **`sub_003ABBDD`** (`android/generated/game/x86_recomp.118.cpp:6456`,
linhas 6461-6481: 11 escritas). O único chamador de `sub_003ABBDD` no jogo inteiro é
**`sub_003A7E7B` = `DirectSoundUseFullHRTF`** (`android/config/game.toml:170`,
`x86_recomp.117.cpp:20200-20201`), chamado pelo init de áudio do jogo em
`x86_recomp.64.cpp:16402-16403` (`call 0x003A7E7B`, dentro de `sub_00206E43`, logo após
`mov [0x3C5C20], 1`).

O crash: o jogo chamou `[0x3C62D4]` em `sub_003AA3D3` (`x86_recomp.118.cpp:1744`, return
`0x003AA4A4`) com 5 args (tipo `[ebx+0x40]`, `esi+8`, `ebx+8`, `ebp+0x48`, `ebp+0x54` —
vetores 3D e saídas). Como a tabela estava zerada, o alvo era `0x00000000` → trap aos
1,567 s. As outras 9 entradas têm leitores próprios (`003A7CE6`, `003AA56F`, `003AA5BA`,
`003A7D1D`, `003A7D3D`, `003A7D71`, `003A7D94`, `003A7DBB`, `003AE26F`) — a tabela inteira
estava morta, não só a entrada 0.

## 2. Correção a um fato da v1: o escritor EXISTE no código gerado

O relatório da v1 dizia "NADA no jogo recompilado escreve nele". **Errado:** o escritor é
o `sub_003ABBDD` acima — ele só nunca roda, porque o host intercepta a única função que o
chama. A cadeia completa é: stub do host → `DirectSoundUseFullHRTF` original nunca roda →
`sub_003ABBDD` nunca roda → tabela zerada → trap no primeiro cálculo 3D.

## 3. Causa raiz: o stub HLE de `DirectSoundUseFullHRTF`

`android/src/sound/device.cpp:101` (v1) tinha:

```cpp
HLE_STDCALL(DirectSoundUseFullHRTF, 0) { return 0; }
```

O macro `HLE_STDCALL` (`third_party/XboxXBERecomp/runtime/xdk/hle.h:110`) define um
`X86_FUNC` **forte** que substitui o `X86_WEAK_FUNC` recompilado — até a chamada direta do
jogo em `00206F1E` resolve para o stub, que retorna 0 sem rodar o código original.

Três provas independentes de que o stub não deveria existir:

1. **O SDK não tem esse stub no pin 99078b1** — `third_party/XboxXBERecomp/runtime/xdk/dsound.cpp:1202`
   tem só o `DirectSoundUseLightHRTF`, precedido do comentário: *"Keep the original FullHRTF
   selector: it initializes guest spatial-calculation callbacks."*
2. **O patch do PC já tinha removido o stub de propósito**: `patches/xbexbe.patch:9619`
   (`-HLE_STDCALL(DirectSoundUseFullHRTF, 0) { return 0; }`).
3. **A regressão está no port Android**: o `CMakeLists.txt:123` exclui o `runtime/xdk/dsound.cpp`
   do SDK do build e o `:125` compila `src/*/*.cpp` — vale o `src/sound/device.cpp`, copiado
   do Black, que **reintroduziu o stub que o patch tinha deletado**. O Black tem o mesmo stub
   (`black-android-ref/src/sound/device.cpp:94`), mas o jogo dele não depende dessa tabela —
   para o Black o stub é inofensivo; para o Darkwatch, que chama o export no init de áudio e
   usa a tabela em pelo menos 10 call sites, ele é fatal.

## 4. O fix (v2)

**Uma linha removida** em `android/src/sound/device.cpp`: o `HLE_STDCALL(DirectSoundUseFullHRTF, 0)`
foi apagado e substituído pelo comentário do SDK (igual ao patch do PC). Com isso o
`sub_003A7E7B` recompilado (fraco) volta a ser o alvo da chamada em `00206F1E`, e o jogo
preenche a própria tabela via `sub_003ABBDD` — sem o host precisar saber nenhum endereço
do guest.

- `SYM(DirectSoundUseFullHRTF)` foi **mantido** na lista `Handled()` (`device.cpp:19`):
  ela só suprime o aviso do `AuditExports` ("exports running their original code"), que é o
  comportamento desejado aqui — igual ao `handled[]` do `AuditExports` do próprio SDK.
- `DirectSoundUseLightHRTF` continua stubado: no XBE dele `SYM = FFFF0014, HAS = 0`
  (símbolo não resolvido nesta imagem; stub inerte).

### Checagens de segurança do fix (todas feitas antes de buildar)

- O `FullHRTF` original também faz `RtlEnterCriticalSection(0x3C5C28)` (kernel 277) e
  `RtlLeaveCriticalSection(0x3C5C28)` (kernel 294) — ambos implementados
  (`runtime/kernel/xboxkrnl.cpp:135,155`). O CS em `0x3C5C28` é **inicializado
  estaticamente no XBE** (LockCount `+0x10` = `0xFFFFFFFF` no arquivo), então o Enter toma
  o fast path — sem risco de hang.
- `KeSaveFloatingPointState` (142) e `KeRestoreFloatingPointState` (139), chamados pelo
  guarda `sub_003A7BE9`/`sub_003A7C0E`, são no-ops no SDK (`xboxkrnl.cpp:886-887`, retornam
  sucesso sem escrever nada) — não há clobber da tabela.
- O chamador em `00206F1E` ignora o valor de retorno, então a diferença (original retorna
  `al` 0/1, stub retornava 0) é irrelevante.
- Alternativa rejeitada: o host escrever a tabela no stub (`W32(0x3C62D4, 0x3AB4A9)` etc.).
  Frágil — hardcodeia 11 endereços da imagem no host e duplica lógica que já existe no
  guest. Só como último recurso se a v2 ainda travar no mesmo ponto (ver §7).

### Log diagnóstico (prova no próximo teste)

Em `DirectSoundDoWork` (`device.cpp`), um check one-shot lê `[0x3C62D4]` a cada pump e loga
uma vez quando a tabela estiver instalada:

```
dsound: HRTF spatial table installed: [0x3C62D4]=%08X count=%u
```

Valor esperado: `[0x3C62D4]=003AB4A9`, `count=3`.

## 5. Build v2

- **Comando:** Gradle `assembleRelease -PversionCode=<timestamp> -PversionName=1.1`, NDK
  `28.2.13676358`, JDK Temurin 17 (`~/jdk-dl/jdk-17.0.20.1+1`), proxy-forward vivo em
  `127.0.0.1:8888`, truststore `~/gradle-truststore-cacerts`.
- **Incidente de build (não relacionado ao fix):** a 1ª tentativa falhou com timeout de lock
  do journal do Gradle (`/root/.gradle/caches/journal-1` travado por um daemon Gradle 8.1
  ocioso, PID 15605, resto de build anterior). Diagnóstico no log inteiro, não no código:
  o daemon estava vivo e ocioso há 28 min. Encerrado com `kill 15605`; 2ª tentativa
  `BUILD SUCCESSFUL in 2m 57s` (18 tasks executadas, 31 up-to-date).
- **versionCode:** `1794776504` (timestamp Unix novo), **versionName:** `1.1`.
- **APK:** `android/app/build/outputs/apk/release/app-release-signed.apk` — **53.020.285 bytes**.
- **Assinatura (verificada por mim):** `apksigner verify` exit 0, certificado SHA-256
  `f2863c0fabd8886aea8c19042f61d0d2e960600a0fc8d53c759da95c54553fd8` — chave do MvC2
  (`F2:86:3C:0F…`). ⚠️ O `app-release.apk` sem sufixo segue assinado com o debug keystore
  padrão — **nunca entregar esse arquivo**.
- **Ship gate — PASS (verificado por mim):** `llvm-nm -D` no `libmain.so` extraído do APK
  assinado: 508 indefinidos, **zero com prefixo de projeto**; `libSDL3.so` também zero.
- **Prova do fix no artefato (verificada por mim):**
  - a string `HRTF spatial table installed` está no `libmain.so` (1 ocorrência) — o código
    diagnóstico está linkado;
  - `sub_003A7E7B` está definido como fraco (`W`) e `__imp__sub_003A7E7B` como `T` — o
    `DirectSoundUseFullHRTF` original do guest é agora a definição linkada (na v1 o stub
    forte o substituía);
  - `grep -c "HLE_STDCALL(DirectSoundUseFullHRTF" src/sound/device.cpp` = 0.

## 6. O que observar no próximo log do S23

1. A linha `dsound: HRTF spatial table installed: [0x3C62D4]=003AB4A9 count=3` — prova que
   a tabela foi instalada antes do primeiro cálculo 3D.
2. Passar do `003AA4A4` sem `guest trap` — o ponto exato do crash da v1.
3. O que vier depois: boot/render/áudio/input seguem por provar (a v2 só remove o primeiro
   bloqueio; pode haver um segundo).

## 7. Riscos residuais

- Se a v2 ainda travar em `003AA4A4` com alvo `0x00000000`, a hipótese passa a ser
  **ordenação**: o primeiro cálculo 3D roda antes do init que chama `FullHRTF`. O fallback
  então seria a alternativa (b) — o host instalar a tabela no `DirectSoundCreate` (escrever
  os 11 ponteiros + count em guest). Não foi feito agora porque a evidência aponta para o
  stub, e o PC (sem stub) funciona.
- Se travar em outra entrada da tabela (`0x3C62D8` etc.), é o mesmo sintoma com outra
  origem — avisar com o log inteiro.
