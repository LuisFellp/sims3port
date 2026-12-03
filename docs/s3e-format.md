# Formato S3E (XE3U) — como o `libs3e_android.so` carrega

Fonte da verdade: `apk/lib/armeabi/libs3e_android.so` (sha256 e7feeeb2…). Endereços `so:0x…` são
vaddr do ELF (= offset no arquivo para .text); no projeto Ghidra (`build/ghidra/libs3e.gpr`) some
0x10000. Decompilações reproduzíveis com `tools/ghidra_decomp.sh` (script `tools/ghidra/DecompileAt.java`).
Ferramenta: `tools/s3e_dump.py`.

## 1. Camada de compressão (arquivo do APK)
`The Sims 3.s3e` no APK é LZMA com cabeçalho "LZMA-alone" de 13 bytes:

| off | tam | valor | |
|---|---|---|---|
| 0 | 1 | 0x5d | props (lc=3, lp=0, pb=2) |
| 1 | 4 | 0x00010000 | dict size |
| 5 | 8 | 0x1F0CD0 | tamanho descomprimido (2 034 896) |
| 13 | … | | stream LZMA1 cru |

O `lzma.FORMAT_ALONE` do Python recusa (stream sem end-marker), mas o decoder RAW termina com EOF
exato no tamanho indicado. O runtime tem `s3eCompressionDecomp*` (so:0x1700c usa-o para outro
container XE3U embutido). Resultado começa com `XE3U`.

## 2. Cabeçalho (0x40 bytes + header estendido)
Lido por `so:0x13818` (Ghidra `FUN_00023818`) para o contexto do loader em `ctx+0x88`
(`read(ctx+0x88, 0x40)` em so:0x138a4; magic comparado em so:0x138f8 com o literal 0x55334558 em
so:0x14768). Campos de `ctx+X` ↔ arquivo `X-0x88`:

| arq | ctx | nome | Sims 3 | evidência / uso no runtime |
|---|---|---|---|---|
| 0x00 | 0x88 | ident | `XE3U` | comparado com 0x55334558 |
| 0x04 | 0x8c | version | 0x00042800 | se `(v>>16)&0xff != 0` → versão nova `maj.min.rev` = **4.40.0** (bytes gravados em globais +0x64/+0x65); senão formato legado `v>>12==1 && (v&0xff)<=5` |
| 0x08 | 0x90 | flags (u16) | 0x000a | — |
| 0x0a | 0x92 | arch (u16) | 0x0005 | low byte → global+0x68, high byte → +0x6c |
| 0x0c | 0x94 | fixup_offset | 0x4c | |
| 0x10 | 0x98 | fixup_size | 0x9ddc | buffer `ctx+0xd8` = malloc(fixup_size), lido inteiro |
| 0x14 | 0x9c | code_offset | 0x9e28 | |
| 0x18 | 0xa0 | code_file_size | 0x1e6ea8 | bytes lidos para a imagem |
| 0x1c | 0xa4 | code_mem_size | 0x202ea8 | alocação; `[file_size, mem_size)` zerado (bss) em so:0x143c0 |
| 0x20 | 0xa8 | sig_offset | 0 | |
| 0x24 | 0xac | sig_size | 0 | se != 0/-1: assinatura RSA sobre SHA-1 do arquivo (`s3eCryptoVerifyRsa`) — este jogo **não é assinado** |
| 0x28 | 0xb0 | entry_offset | 0 | entry = base + 0 |
| 0x2c | 0xb4 | config_offset | 0x4c | o loader pula até aqui (lê e descarta) |
| 0x30 | 0xb8 | config_size | 0 | ICF embutido (vazio aqui) |
| 0x34 | 0xbc | base_addr | **0x4A000000** | base de link usada nas relocações internas |
| 0x38 | 0xc0 | extra_offset | 0x1f0cd0 | bloco extra lido para `ctx+0xf8` se offset&&size |
| 0x3c | 0xc4 | extra_size | 0 | |
| 0x40 | 0xc8 | ext_header_size | 0x0c | lido separadamente (4 bytes); se 4<n≤12 lê n-4 bytes para ctx+0xcc |
| 0x44 | 0xcc | data_offset | 0x1dc000 | separa texto e dados (ver §3) |
| 0x48 | 0xd0 | (ext word 1) | 0 | se != 0 chama so:0x1c3d4 |

## 3. Layout em memória
- `ctx+0x104` = tamanho da tabela de thunks = nº de exports do runtime × (8 ou 16) [+0x4000].
- `ctx+0xdc` = alloc(thunks + code_mem_size); `ctx+0x100` = tabela de thunks no início;
  `ctx+0xe4` = imagem = dc + 0x104; `ctx+0xec` = e4 + data_offset (dados).
- Texto: `[0, data_offset)`, dados: `[data_offset, code_file_size)`, bss até code_mem_size.
- Sims 3 (no endereço de link): texto 0x4A000000–0x4A1DC000, dados –0x4A1E6EA8, bss –0x4A202EA8.

## 4. Blocos de fixup
Sequência de blocos `{u32 type; u32 size (inclui os 8 bytes do cabeçalho); payload}` em
`[fixup_offset, fixup_offset+fixup_size)`; `switch` em so:0x142a0 (Ghidra 0x242a0). Tipo
desconhecido = erro fatal.

| tipo | payload | semântica (runtime) | Sims 3 |
|---|---|---|---|
| 0 | `i16 count; char names[count][]` (NUL-terminated) | tabela de símbolos importados; o runtime calcula `djb2` (seed 5381 = literal 0x1505 em so:0x14794, `h = h*33 + (signed char)c`) e procura na tabela de exports do runtime (buckets `hash & 0x3ff`) | 334 nomes |
| 1 | `i32 count; i32 offset[count]` | relocação interna: palavra em `offset` (offset < data_offset → no texto, senão nos dados) recebe `+ (texto_real - base)` se o valor < `base+data_offset`, senão `+ (dados_reais - (base+data_offset))` | 8204 |
| 2 | `i32 count; {u16 off_hi; u16 off_lo; u16 sym}[count]` | ARM `B/BL` em `off` reapontado ao import (ou ao thunk se fora de ±32MB); `BL` (byte alto 0xEB) vira `BLX` se o alvo for Thumb | 0 |
| 3 | mesmo formato | par Thumb `BL` em `off`: reescrito para o import (BL se alvo Thumb, BLX `&0xe800` se ARM); fora de ±4MB usa thunk | (ausente) |
| 4 | mesmo formato | `*(u32*)off = endereço do import` (ou do thunk, com thunks habilitados) | 342 |

Offsets dos tipos 2–4 são `(off_hi<<16)|off_lo` relativos à imagem (com a mesma divisão texto/dados).
Imports não resolvidos: o runtime concatena os nomes e aborta (so:0x12d34, so:0x148b0).

## 5. Thunks de import
Config `DisableThunks` (so:0x9f0d0 lê a string em so:0x11351c) desliga os thunks.
- Sem thunks: entrada de 8 bytes `0xE51FF004 (ldr pc,[pc,#-4]); .word fn` (literal so:0x14788).
- Com thunks (padrão): 16 bytes `ldr ip,[pc]; ldr pc,[pc]; .word fn; .word shim` onde o shim
  é gerado por so:0x9fc78 a partir de um byte de flags por export (nibble baixo + bits 4/6). Isso
  é detalhe do runtime (troca de pilha/ABI); para nós basta: **cada import é um ponteiro de função
  de 32 bits gravado no slot type-4**.

## 6. Convenção de chamada
- Código do jogo é ARM (4298 prólogos `push {…,lr}` ARM vs 396 Thumb) com ~0 instruções VFP
  (183 palavras com padrão de coprocessador 10/11 em 1,9 MB — ruído) → **AAPCS soft-float**:
  float em r0–r3/pilha como bits, double em pares de registradores alinhados, retorno em r0 (r0:r1
  para 64 bits). Bate com o loader Linux do Sims 3 (`__attribute__((pcs("aapcs")))`).
- Entry: `base + entry_offset` = 0x4A000000, chamada sem argumentos.

## 7. Implicações para o loader do port
- Mapear a imagem exatamente em 0x4A000000 → relocações internas viram no-op (ainda as aplicamos
  para robustez).
- Imports: para cada símbolo, um trampolim `SVC #idx; BX LR` (ARM) numa região própria; os slots
  type-4 recebem o endereço do trampolim. Não há tipos 2/3 neste binário, mas o loader os suporta.
