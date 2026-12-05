# bin/anim2d.bin

Tabela dos sprites 2D (quads da interface e dos eventos). 5834 bytes, igual em HighRes e LowRes.
Ferramenta: `tools/bindata.py` (formato `anim2d`).

## Carga
- Recurso 0 (`FUN_4a07ad24(0)`), lido por `FUN_4a00a0c4`, chamado de `FUN_4a0147a0` junto com os outros
  .bin. Stream big-endian (u16 0x4a024310, u32 0x4a0241a4, s8 0x4a023fcc).
- O leitor em Python termina exatamente no byte 5834.

## Estrutura
| campo | tipo | conteúdo |
|---|---|---|
| n1 | u16 | 530 |
| m3g_user_ids | u32 × n1 | 1000..1529. Userids de objetos do `anim2d.m3g` (recurso 1) |
| n2 | u16 | 530 |
| sprites | n2 × {u32 user_id, u16 ref, s8 kind} | user_id 10000..10529 |

- `ref`: índice na tabela de int16 em 0x4a1b48c0 (26 entradas, valores 256..281). O jogo guarda o valor
  traduzido em param_1+0x24. 256..281 são ids da tabela de caminhos (0x4a1b7cd4, 0x3b bytes por entrada):
  os atlas `texture_quad_event_*.m3g` (256..264), `texture_quad_exportyoursim_tutorial` (265),
  `texture_quad_hud_*` e `icons_inventory` (266..278) e os logos (279..281).
  Os valores apontam para atlas de textura; o uso de +0x24 no desenho não foi verificado.
- `kind` (0..3, guardado em +0x38): seleciona um dos objetos em param_1+0xa0/+0xa4/+0xa8/+0xac (via
  `FUN_4a0169ec`, que grava obj+0x34) e +0x9c (`FUN_4a016a48`, grava +0x30). Contagens no original:
  1 → 497, 3 → 27, 2 → 6. O teste abaixo mostra que é o modo de composição (transparência). O que cada
  valor faz exatamente é **desconhecido**.

## Testes
- Ida e volta: `bindata.py roundtrip anim2d.bin` → 5834 bytes, idêntico.
- Em jogo (2026-12-05, `S3E_OVERRIDE`): todos os `kind` 1 trocados por 3 → os sprites do menu e do HUD
  ficam opacos, com caixas pretas onde antes havia transparência. O arquivo gerado pelo `bindata.py pack`
  é byte a byte o mesmo do teste.
