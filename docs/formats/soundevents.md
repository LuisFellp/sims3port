# bin/soundevents.bin

Tabela de eventos de som. 445 bytes, igual em HighRes e LowRes. Ferramenta: `tools/bindata.py` (formato
`soundevents`).

## Carga
- Recurso 0xb6, lido por `FUN_4a0f3090`. O leitor em Python termina no byte 445.

## Estrutura
| campo | tipo | conteúdo |
|---|---|---|
| a | s8 n × s8 | 7 valores: 2, 2, 1, 2, 2, 2, 2. Significado **desconhecido** |
| events | u16 n × {u16 sound, s8 b, s8 c, s8 d} | 86 eventos |

- Os vetores vão para param_1+0xc..+0x60 (cinco pares ponteiro/contagem) e +0x70..+0x9c.
- `sound`: no original vale i para o evento i (0..85), salvo o evento 83, que vale 15. Escolhe o som tocado
  (teste abaixo). Medido: 14 → `sfx_event_wedding_1.raw`, 70 → `sfx_eating.raw` (evento 70, tocado ao comer; xrefs.md). A tabela completa índice → arquivo é
  **desconhecida**: os 81 .raw ficam nos ids 595..675 da tabela de caminhos, mas 14 não é 595+14
  (`sfx_eating.raw` é o id 609).
- `b` 0..4, `c` 1..2, `d` 0..1: **desconhecidos** (b tem blocos contíguos: 0..11 → 2, 12..17 → 3,
  18..23 → 0, 24..59 → 1, 60.. → 4).

## Testes
- Ida e volta: 445 bytes, idêntico.
- Em jogo (2026-12-05, `S3E_LOG=debug`, rota do lanche, 56 s). O HLE registra cada
  `s3eSoundChannelPlay` com o número de amostras, que é igual ao tamanho do .raw:
  - original: 13296 ×3, 13774, 21546, 340, 48491 (`sfx_eating.raw`);
  - todos os `sound` = 14: 11 execuções, todas de 89436 amostras (`sfx_event_wedding_1.raw`);
  - todos os `sound` = 0: nenhum som tocado.
