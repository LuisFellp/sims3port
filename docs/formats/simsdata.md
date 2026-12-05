# bin/simsdata.bin

Banco de dados de regras do jogo: habilidades, carreiras, personas, metas, necessidades, moodlets,
traços, relacionamentos, NPCs, interações, eventos, pedidos de NPC, objetos, revestimentos, itens e lotes.
22030 bytes (HighRes e LowRes têm o mesmo arquivo: SHA-1 d0451aaf72...). Ferramenta: `tools/simsdata.py`.

## Evidência de carga
- Aberto como recurso 0xb2 (`FUN_4a07ad24(0xb2)`) e lido por um stream (`FUN_4a023f4c`, vtable +0x2c lê um
  byte, +0x30 lê n bytes) sobre o FILE do arquivo (`/bin/simsdata.bin`, lr do open 0x4a186284).
- Leitor principal `FUN_4a0d4ce4` (0x4a0d4ce4..0x4a0d88a0, 122 chamadas de leitura). No fim ele chama
  `FUN_4a0eac98(*(db+0x18)+0x518, stream)` [bl em 0x4a0d7578] e `FUN_4a0e7940(*(db+0x18)+0x518, stream)`
  [bl em 0x4a0d758c], que leem o resto.
- Verificação: o leitor em Python que segue essa sequência termina exatamente no byte 22030
  (`simsdata.py roundtrip`).

## Primitivas (todas big-endian)
| tipo | função | observação |
|---|---|---|
| s8 | 0x4a023fcc | `(int)(char)` — com sinal. É o tipo de quase todos os contadores |
| u8 | 0x4a024378 | sem sinal (só o contador S9.l1) |
| u16 | 0x4a024310 | dois bytes, alto primeiro |
| u32 | 0x4a0241a4 | quatro bytes, alto primeiro |
| blk | 0x4a024068 | n bytes crus; n vem de um s8 lido antes |
| ref | u16 + tabela | o jogo guarda `tabela[u16]` (ver abaixo); 0x4a0dabac faz o mesmo em uma função só |

### Tabela de ids (ref)
- Endereço 0x4a1c4194 no código (int16 LE), 1736 entradas (0..1735; a partir de 0x4a1c4194+2*1736 vêm
  as strings ASCII `PLAYER_HOME`...). Usada pelos três leitores: GOT `0x4a1e48b8+0x6d4` nos dois literais
  0x4a0d5010 / 0x4a0d6e94, e também em 0x4a0e8778, 0x4a0ebcac e 0x4a0dabd0 (todos resolvem para 0x4a1c4194).
- Valores >= 0x800 são linhas de `l10n/<idioma>/strings_generic.bin` (id - 0x800 = índice da linha).
  Valores menores são ids de outros recursos (modelos, ícones, animações): **desconhecido** qual recurso
  cada um indica, depende do campo.
- Consequência para mods: um campo ref só pode apontar para ids que já estão na tabela. Texto novo exige
  estender a tabela por patch de código (Camada 4).

## Armazenamento em memória
O jogo guarda cada campo como uma coluna (vetor) dentro do objeto `db` (param_1 de FUN_4a0d4ce4) ou do
objeto `cat = *(db+0x18)+0x518`. Vetor = 0x14 bytes, dados em +8. A coluna de cada campo está indicada
abaixo (`db+0x58` etc.), tirada da sequência de `FUN_4a061f70(param_1 + off, local)` no fim de cada leitor.
Quem consome cada coluna é **desconhecido** salvo onde indicado (mapeamento de código: Camada 5).

## Seções, na ordem do arquivo
Notação: `n:s8` = contador s8 seguido de n registros. Endereço entre colchetes = call site da leitura.

### S1 — habilidades (4: Cooking, Fishing, Repairing, Gardening). `n:s8` [0x4a0d4d3c]
| campo | tipo | leitura | coluna |
|---|---|---|---|
| name | ref | 0x4a0d4e20 | db+0x1c |
| a[5] | u32 | 0x4a0d4ef4 (laço de 5) | db+0x30 (vetor de vetores) — valores iguais nas 4 (22282, 16384, 13107, 9830, 8192): desconhecido |
| b[6] | ref | 0x4a0d5028 (laço de 6) | db+0x44 — ids < 0x800 (desconhecido) |

### S2 — carreiras (5: Culinary, Business, ...). `n:s8` [0x4a0d50c4]
| campo | tipo | leitura | coluna |
|---|---|---|---|
| name | ref | 0x4a0d5274 | db+0x58 |
| r1 | ref | 0x4a0d52a4 | db+0x6c (id < 0x800) |
| r2 | ref | 0x4a0d52cc | db+0x80 (id < 0x800) |
| b3 | s8 | 0x4a0d52f4 | db+0x94 |
| r4 | ref | 0x4a0d5314 | db+0xa8 (texto de morte no trabalho) |
| r5 | ref | 0x4a0d533c | db+0xbc (texto de morte no trabalho) |
| r6 | ref | 0x4a0d5364 | db+0xd0 (aviso de desempenho) |
| levels | `n:s8` [0x4a0d537c] | | |
| levels.name | ref | 0x4a0d540c | db+0xe4 |
| levels.w1 | u16 | 0x4a0d5430 | db+0xf8 (cresce com o nível: 100, 150...; hipótese salário, não verificado) |
| levels.w2 | u16 | 0x4a0d5448 | db+0x10c |
| levels.hhmm_a | u16 | 0x4a0d5454 | db+0x120. Guardado como `v - 40*(v/100)` (mágica 0x51eb851f >> 37 = /100): HHMM -> minutos do dia |
| levels.hhmm_b | u16 | 0x4a0d5460 | db+0x134, mesma conversão. Dados: 1030/1830, 830/1830 (horário de trabalho, hipótese) |
| levels.c[4] | s8 | 0x4a0d5570/88/a0/b8 | db+0x148 |

### S3 — personas (6: Jack of All Trades, Nice Guy, Jerk, Sleaze, Power Seeker, Maniac). `n:s8` [0x4a0d57a4]
name ref [0x4a0d5818] db+0x15c; r1 ref (descrição) [0x4a0d583c] db+0x170; w2 u16 [0x4a0d5860] db+0x184 (512, 128...: parece máscara de bits; desconhecido).

### S4 — metas (73: "Try fishing", ...). `n:s8` [0x4a0d5878], contador em 0x253
name ref [0x4a0d58d8] db+0x198; w1 u16 [0x4a0d58fc] db+0x1ac. O total 73 é a contagem que libera a Casa de
Penhores (ver NOTES.md, patch pawn-shop); o contador fica em db+0x1c0.

### S5 — necessidades (6: Hunger, Energy, Bladder, Hygiene, Social, Fun). `n:s8` [0x4a0d5914]
name ref [0x4a0d59f0] db+0x1c4; d1 u32 [0x4a0d5a18] db+0x1d8; d2 u32 [0x4a0d5a34] db+0x1ec (valores como
0xfffff0a4: negativos em 32 bits); w3 u16 [0x4a0d5a50] db+0x200; d4 u32 [0x4a0d5a6c] db+0x214;
r5/r6/r7 ref [0x4a0d5a88/aac/ad0] db+0x228/0x23c/0x250 (ids < 0x800).

### S6 — bloco cru. s8 [0x4a0d5af0] + blk [0x4a0d5b10] -> db+0x264 (dados: `2d2e2f30`, 4 bytes)

### S7 — moodlets (13: Well fed, Hungry, ...). `n:s8` [0x4a0d5b18], contador em db+0x278
name ref [0x4a0d5cc8] db+0x27c; d1 u32 [0x4a0d5cf0] db+0x290 (240, 60...: duração? desconhecido);
b2,b3,b4 s8 [0x4a0d5d0c/28/44] db+0x2a4/0x2b8/0x2cc;
l1 `n:s8` [0x4a0d5d50] de {k s8 [0x4a0d5d90], v u32 [0x4a0d5dac]} -> db+0x2e0/0x2f4;
l2 `n:s8` [0x4a0d5e44] de {r ref guardado como 1 byte [0x4a0d5e84], k s8 [0x4a0d5ea8]} -> db+0x308/0x31c;
l3 `n:s8` [0x4a0d5f40] de {k s8 [0x4a0d5f80], v u32 [0x4a0d5f9c]} -> db+0x330/0x344.

### S8 — traços (20: Shy, Conversationalist, ...). `n:s8` [0x4a0d6050]
name ref [0x4a0d60bc] db+0x358; b1 s8 guardado em u16 [0x4a0d60e0] db+0x36c.

### S8b — um s8 [0x4a0d60f8] -> db+0x380 (valor 2; desconhecido)

### S9 — níveis de relacionamento (15: Stranger ... Ex). `n:s8` [0x4a0d6104]
name ref [0x4a0d6220] db+0x384; b1 s8 [0x4a0d624c] db+0x398; r2 ref [0x4a0d6268] db+0x3ac; r3 ref
(texto "\0 is now ...") [0x4a0d6290] db+0x3c0; l1 `n:u8` [0x4a0d62a8] de {a s8 [0x4a0d62f4], b s8
[0x4a0d6310], w u16 [0x4a0d632c]} -> db+0x3d4/0x3e8/0x3fc.

### S10 — NPCs (14: null, Ruth, Jack, Jill, Bernie, Maggie, Jake, Marcell, Theresa, Walter, Nina, Luke, Johnny, Kia). `n:s8` [0x4a0d6410], contador em db+0x410
name ref [0x4a0d65ac] db+0x414; r1 ref [0x4a0d65e0] db+0x428; b2 s8 [0x4a0d660c] db+0x43c;
m[11] s8 (laço único [0x4a0d66dc]; o jogo completa 13 posições, as 2 últimas = 0) db+0x450; r3 ref
[0x4a0d672c] db+0x464; b4..b7 s8 [0x4a0d6758/74/90/ac] db+0x478/0x48c/0x4a0/0x4b4;
blk1 s8+blk [0x4a0d67b8/0x4a0d67d4] db+0x4c8; blk2 s8+blk [0x4a0d67f8/0x4a0d6810] db+0x4dc.

### S11 — falas de reação (10: "Your Sim is starting to bore \0." ...). `n:s8` [0x4a0d68a0]
name ref [0x4a0d68ec] db+0x4f0.

### S12 — interações (173; nomes "Listen", "Walk to", "Clean", "Fix", ...; 134 nomes distintos). **contador u16** [0x4a0d690c], em db+0x504
Também cria db+0x948 (u16 por interação, iniciado em 0xffff).
| campo | tipo | leitura | coluna |
|---|---|---|---|
| name | ref | 0x4a0d6b94 | db+0x508 |
| r1 | ref | 0x4a0d6bbc | db+0x51c |
| flags | u32 | 0x4a0d6bd4 | db+0x530. Bit 0x4000000: ver blk |
| r2 | ref | 0x4a0d6c08 | db+0x544 |
| l1 | `n:s8` [0x4a0d6c20] | | sublista por interação |
| l1.a, l1.b | s8 | 0x4a0d6cb4, 0x4a0d6cd4 | |
| l1.d1 | u32 | 0x4a0d6ce0 | guardado como `~v` quando v é ímpar |
| l1.d2 | u32 | 0x4a0d6cfc | |
| l1.c..f | s8 | 0x4a0d6d18/34/50/6c | |
| l1.w | u16 | 0x4a0d6d88 | |
| blk_len | s8 | 0x4a0d6dc0 | |
| blk | blk | 0x4a0d87e4 | **só existe no arquivo se `flags & 0x4000000 == 0`**. Com o bit, nenhum byte é lido e o jogo reaproveita o bloco já carregado (assert 0x4a00fd1c) |

### S13 — eventos de carreira com escolha (3). `n:s8` [0x4a0d70ec]
name ref [0x4a0d7210], b1/b2/b3 s8 [0x4a0d7238/54/70], r4 ref [0x4a0d728c], b5 s8 [0x4a0d72b0],
r6 ref [0x4a0d72cc], b7 s8 [0x4a0d72f0], r8 ref [0x4a0d730c], b9 s8 [0x4a0d7330], r10 ref [0x4a0d734c].
Colunas db+0x620..0x6e8 (r4/r6/r8/r10 são os textos de resultado).

### S14 — pedidos de NPC (29: "Ruth made me mad! Kick over her bin and you can have §30." ...). `n:s8` [0x4a0d736c]
b0 s8 [0x4a0d7418]; name ref [0x4a0d7434]; r1 ref (texto de conclusão) [0x4a0d745c]; w2 u16 [0x4a0d7480];
r3 ref [0x4a0d749c]; w4 u16 [0x4a0d74c0] (30, 90: igual ao valor em § do texto, hipótese recompensa);
l1 `n:s8` [0x4a0d74cc] de u16 [0x4a0d7504]. Colunas db+0x6fc..0x774.

### T1 — objetos (163; "Pee puddle", "Modern Stove", "Hobby Shop"...). **contador u16** [0x4a0eacb4], registros de 100 bytes lidos por FUN_4a079674 [chamada 0x4a0eadd0] -> cat+0x48
b0 s8 [0x4a079694] (+8), b1 s8 [0x4a0796a8] (+9), name ref [0x4a0796b4] (+0xc), r1 ref [0x4a0796c0]
(+0x10; ids 504-521, < 0x800), d1 u32 [0x4a0796cc] (+0x14), w1/w2/w3 u16 [0x4a0796d8/e4/f0] (+0x18/1a/1c),
b2/b3 s8 [0x4a0796fc/08] (+0x1e/1f), r4 ref [0x4a079714] (+0x20), l1 `n:s8` [0x4a07975c] de {a s8
[0x4a0798bc], b s8 [0x4a0798d8]} (+0x28/+0x3c; dados como (0,1),(0,-1),(1,0),(-1,0): parecem direções de
acesso, hipótese), l2 `n:s8` [0x4a0798f0] de u16 [0x4a0799d0] (+0x50).

### T2 — categorias do catálogo (6: Kitchen, Living, Bathroom, Lighting, Electronics, Plants). `n:s8` [0x4a0eade4]
name ref [0x4a0eae44] cat+0x5c; r1 ref [0x4a0eae68] cat+0x70.

### T3 — listas de refs (4 listas, 105 cada). `n:s8` [0x4a0eae88] de {l1 `n:s8` [0x4a0eaee8] de ref [0x4a0eaf2c]} -> cat+0x84. Significado desconhecido.

### T4 — grupos (15). `n:s8` [0x4a0eaf9c] de {l1 `n:s8` [0x4a0eb048] de {r ref [0x4a0eb0b0], d u32 [0x4a0eb0d4], l2 `n:s8` [0x4a0eb0e0] de ref [0x4a0eb118]}} -> cat+0x98/0xac/0xc0
Regra do código (não do arquivo): se o primeiro id de l2 for 0x22c ou 0x1e8, o jogo acrescenta um item
(0x2a4, ou o valor em 0x4a0ebd08) ao carregar.

### T5 — pisos (41: "Grape shag" ... ). `n:s8` [0x4a0eb2f0]
name ref [0x4a0eb38c] cat+0xd4; r1 ref (categoria: "Carpet"...) [0x4a0eb3b8] cat+0xe8; w[4] u16
[0x4a0eb3e4, laço] cat+0xfc = **retângulo x, y, largura, altura no atlas de textura do piso**
(verificado em jogo: ver Teste).

### T6 — paredes (47: "Weathered panel" ...). `n:s8` [0x4a0eb450]
name ref [0x4a0eb4ec] cat+0x110; r1 ref ("Interior Walls"...) [0x4a0eb518] cat+0x124; w[4] u16 [0x4a0eb544]
cat+0x138 (mesmo formato de T5; 64x128).

### T7 — itens de inventário/loja (56: Repair kit, Fishing kit, Watering Can, sementes, legumes...). `n:s8` [0x4a0eb5b0], registros de 0x1c bytes lidos por FUN_4a079190 [chamada 0x4a0eb6bc] -> cat+0x14c
name ref [0x4a0791ac] (+8), r1 ref [0x4a0791b8] (+0xc; ids < 0x800), d1 u32 [0x4a0791c4] (+0x10),
w1 u16 [0x4a0791d0] (+0x14), w2 u16 [0x4a0791dc] (+0x16), b3 s8 [0x4a0791e8] (+0x18).

### T8 — (17). `n:s8` [0x4a0eb6d0] de {b0 s8 [0x4a0eb748], b1 s8 [0x4a0eb764], l1 `n:s8` [0x4a0eb770] de s8 [0x4a0eb7a8]} -> cat+0x160/0x174/0x188. Significado desconhecido.

### U1 — lotes (14; name = ids 140..150, -1). Leitor FUN_4a0e7940. `n:s8` [0x4a0e7954]
name ref [0x4a0e7bcc] cat+0x19c;
l1 `n:s8` [0x4a0e7be8] de {a,b,c,d s8 [0x4a0e7c58/74/90/ac], r1 ref [0x4a0e7cc8], r2 ref [0x4a0e7cec]}
(o jogo soma 1 a c e d ao carregar);
l2 `n:s8` [0x4a0e7d3c] de {a,b,c s8 [0x4a0e7d94/b0/cc], r ref [0x4a0e7de8]};
l3 `n:s8` [0x4a0e7e0c] de {a,b,c s8 [0x4a0e7e64/80/9c], r ref [0x4a0e7eb8]};
l4 `n:s8` [0x4a0e7edc] de {a,b s8 [0x4a0e7f34/50], r1 ref [0x4a0e7f6c], r2 ref [0x4a0e7f94]}.
Colunas cat+0x1b0..0x304. Hipótese (não verificada): l1 = cômodos (x, y, largura, altura).

Fim do arquivo: byte 22030.

## Limites conhecidos
- Contadores s8: no máximo 127 registros por lista (S12 e T1 usam u16).
- Blocos: no máximo 127 bytes.
- Refs: só ids presentes na tabela de 0x4a1c4194.

## Ferramenta
```
python tools/simsdata.py extract simsdata.bin out.json --image build/sims3_image.bin --strings l10n/en/strings_generic.bin
python tools/simsdata.py pack out.json simsdata.bin [--image build/sims3_image.bin]
python tools/simsdata.py roundtrip simsdata.bin
```
O JSON guarda os valores crus. Chaves com `_` são comentários (id e texto resolvidos) e são ignoradas no
pack. Um campo ref aceita `"id:<n>"` no lugar do índice (com `--image`).

## Testes
- Ida e volta: `simsdata.py roundtrip` -> `22030 bytes, rebuilt 22030 bytes, identical: True`.
- Em jogo (2026-12-05): todos os T5.w trocados pelo de "Grape shag" (256,0,64,64); o port carregou o
  arquivo por `S3E_OVERRIDE` (log `override: bin/simsdata.bin <- ...`) e o piso da casa e o gramado
  ficaram roxos (captura comparativa: base x modificado, não versionada por ser imagem do jogo). T6 trocado da mesma forma não mudou a parede visível
  (a parede da casa já é a entrada 0 ou usa outro caminho: desconhecido).
