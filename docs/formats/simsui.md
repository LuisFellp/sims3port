# bin/simsui.bin

Listas de recursos da interface. 270 bytes, igual em HighRes e LowRes. Ferramenta: `tools/bindata.py`
(formato `simsui`).

## Carga
- Recurso 0xb3, lido por `FUN_4a011f68`. O leitor em Python termina no byte 270.

## Estrutura
| campo | tipo | conteúdo |
|---|---|---|
| groups | s8 n × (s8 m × {s8 a, u16 ref}) | 6 listas (1, 6, 6, 10, 10, 4 entradas). Destino em memória não mapeado |
| table_468 | s8 n × {u16 ref, u32 value} | vazia no original. Guardada em +0x468 (contagem) / +0x46c |
| table_47c | s8 n × {u16 ref, u32 value} | 25 entradas. Guardada em +0x47c / +0x480 |

- Todo `ref` passa pela tabela de int16 em 0x4a1c7d88 (`*(short*)(tabela + ref*2)`, linhas 158/213/246
  do leitor).
- table_47c: ref 0..24 → ids 256..281 da tabela de caminhos (0x4a1b7cd4): os atlas
  `texture_quad_*.m3g`. `value` é uma máscara de cena (um bit por entrada: 0x1 HUD geral, 0x4 CAS e menu,
  0x8 construção, 0x100 pesca, 0x400..0x40000 telas de evento). `FUN_4a010388(ui, mask)` carrega
  (`FUN_4a0074a0`) cada atlas com `value & mask != 0`. `FUN_4a00df44` percorre as mesmas entradas
  chamando `FUN_4a007590` (o que ela faz não foi verificado).
- table_468: mesmo formato, carregada com `FUN_4a003c60`. Vazia, uso não observado.
- groups: refs 25..38 → valores 4, 3, 0, -14, -15, 3, 5, -16, -17, -18, 2625, 8, 78, 2. Quem consome é
  **desconhecido**.

| ref | atlas | value |
|---|---|---|
| 0 | texture_quad_hud_group01 | 0x1 |
| 1 | texture_quad_hud_group02_cas_and_fe | 0x4 |
| 2 | texture_quad_hud_group03_sims_info | 0x1 |
| 3 | texture_quad_hud_group04_cas | 0x4 |
| 4 | texture_quad_hud_group05 | 0x1 |
| 5 | texture_quad_hud_group06 | 0x8 |
| 6 | texture_quad_hud_group07_cas_and_fe | 0x4 |
| 7 | texture_quad_hud_group09_build | 0x8 |
| 8 | texture_quad_logo_local_the_die | 0x1 |
| 9 | texture_quad_logo_local_les_los | 0x1 |
| 10 | texture_quad_hud_group08_loadscreen | 0x1 |
| 11 | texture_quad_icons_inventory | 0x8 |
| 12 | texture_quad_ui_sims_logo_small | 0x1 |
| 13 | texture_quad_hud_censor_pixellation | 0x10 |
| 14 | texture_quad_hud_fishing | 0x100 |
| 15 | texture_quad_hud_npc_portraits | 0x8 |
| 16..24 | texture_quad_event_death, hired, houseupgrade, kiss, marriage, persona, promotion, woohoo, skillmax | 0x400, 0x10000, 0x8000, 0x1000, 0x800, 0x40000, 0x20000, 0x2000, 0x4000 |

## Testes
- Ida e volta: 270 bytes, idêntico.
- Em jogo (2026-12-05): `table_47c[0].value` 0x1 → 0x100 (group01 só na pesca). O menu principal e o HUD da
  casa aparecem com os painéis brancos (atlas group01 não carregado); o resto do HUD, que vem de outros
  atlas, continua normal.
