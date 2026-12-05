# bin/animdata.bin

Animações 2D por quadros-chave: 18 grupos, cada um uma lista de itens com duração e comandos de desenho.
1527 bytes, igual em HighRes e LowRes. Ferramenta: `tools/bindata.py` (formato `animdata`).

## Carga
- Recurso 3, lido por `FUN_4a0051e0` (chamado de `FUN_4a0147a0`). O laço externo para quando o contador
  chega a 0x12: são sempre 18 grupos, sem contador no arquivo. O leitor em Python termina no byte 1527.

## Estrutura
```
18 × grupo:
  u8 n                      itens do grupo           (vetor +0x34; primeiro item do grupo em +0x48)
  n × item:
    u16 ms                  duração do item em ms    (vetor +0x5c; lido por FUN_4a0046b8)
    u8 m                    número de comandos       (vetor +0x70; início em +0x84)
    m × comando: u8 op + argumentos (vetor de int16 em +0x98)
```
Argumentos por op (switch em 0x4a0052fc): op 0 e 11 → 3 × u16; op 7 → 2 × u16; op 10 → 1 × **u8**;
ops 1-6, 8, 12 → 4 × u16; op 9 e > 12 → nada. Os u16 são guardados e lidos como int16 (com sinal); a
ferramenta mostra com sinal. Ordem no arquivo = ordem da tabela abaixo (no op 0/11 o
leitor guarda o 1º u16 depois dos outros dois: arquivo `i, x, y`, memória `x, y, i`).

## O que cada op faz (desenho: FUN_4a003fbc / FUN_4a004470 e FUN_4a003c98)
| op | argumentos | uso medido no código |
|---|---|---|
| 0, 11 | i, x, y | desenha a imagem i da tabela de 10 bytes em global+0x100 na posição (x, y) (vtable +0x40); op 11 passa 2 no 7º argumento, op 0 passa 0 |
| 1 | x, y, w, h | vtable +0x20 |
| 3 | x, y, w, h | vtable +0x3c com (w-1, h-1) |
| 4 | x, y, w, h | vtable +0x58 |
| 5 | x, y, w, h | vtable +0x28 com (0, 360) a mais |
| 6 | 4 × int16 | vtable +0x54, argumentos ignorados |
| 7 | x, y | não desenha; é um ponto: `FUN_4a0046f8` devolve o n-ésimo op 7 do item (x negado se o grupo tem o bit 0x4000) |
| 8 | x1, y1, x2, y2 | vtable +0x38 com dois pontos |
| 10 | índice | cor: lê `color.bin[índice*3 .. +2]` e chama vtable +0xa4(r, g, b) |
| 12 | 4 × int16 | vtable +0x60; lê sempre os quatro primeiros int16 do vetor (não os do comando) |
| 2, 9 | — | ignorados no desenho |

- Controlador (16 bytes: grupo, item, tempo, flags): `FUN_4a00120c(ctl, grupo, flags)` escolhe o grupo
  (flag 4 = repetir); `FUN_4a0010e8(ctl, dt)` soma o tempo e passa ao item seguinte quando passa de `ms`.
- Grupos usados pelo código (chamadas a FUN_4a00120c): 9 (`FUN_4a049400`, texto do dinheiro que sobe),
  10 (`FUN_4a04a004`, `FUN_4a04a1fc`), 0xb (`FUN_4a04da8c`), 0x10/0x11 (`FUN_4a04c174`). Os grupos 7 e 8
  são os únicos com op 10 e op 8; quem os toca é **desconhecido** (não aparecem nas rotas testadas).

## Testes
- Ida e volta: 1527 bytes, idêntico.
- Em jogo (2026-12-05, log): grupo 9 tem 1 item de 200 ms; o texto "-§10" do lanche fica 91 quadros na
  tela. Probe em 0x4a0046bc (FUN_4a0046b8, r0 = grupo): a chamada de lr 0x4a00113c (só acontece quando o
  item estoura o tempo) ocorre 7 vezes com 200 ms e 1 vez com `ms` = 1000. A de lr 0x4a001120 (uma por
  quadro) fica em 91 nos dois casos.
- Um op 7 acrescentado ao grupo 9 não move o texto: nesse caminho `FUN_4a0046f8` não é chamada (probe sem
  acertos).
