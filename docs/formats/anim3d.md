# bin/anim3d.bin

Tabela de trechos de animação 3D (Sims e objetos). 1622 bytes, igual em HighRes e LowRes.
Ferramenta: `tools/bindata.py` (formato `anim3d`).

## Carga
- Recurso 2, lido por `FUN_4a00c294` (chamado de `FUN_4a0147a0`). O leitor em Python termina no byte 1622.

## Estrutura
| campo | tipo | conteúdo |
|---|---|---|
| n | u16 | 270 registros |
| registro | {u16 a, u16 b, u16 k, k × {u16 c, u16 d, s8 e}} | |

- Onde fica: `a` → vetor em param_1[3], `b` → param_1[8] (um u16 por registro); a sublista vai para os
  vetores por registro em param_1[0xd], [0x12], [0x17] (passo 0x14). Leituras em 0x4a00c294: três u16 no
  laço externo, depois u16, u16, s8 no interno.
- `a` <= `b` em todos os registros; os valores vão de 0 a 6962 e se repetem em blocos (registros 7..109 e
  110..211 são quase os mesmos). O teste em jogo mostra que (a, b) é o intervalo de quadros da animação.
  Quem indexa a tabela (qual registro é qual ação) é **desconhecido**.
- A sublista está vazia (k = 0) em todos os 270 registros do jogo: o significado de c/d/e é **desconhecido**.

## Testes
- Ida e volta: 1622 bytes, idêntico.
- Em jogo (2026-12-05): `b = a + 1` em todo registro com b > a. No menu da geladeira (casa, 50 s), a
  geladeira aparece com a porta em outra posição e o Sim em outra pose, comparado à mesma cena sem o mod.
