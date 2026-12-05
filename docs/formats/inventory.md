# Inventário do res.dz

`obbx/assets/HighRes/res.dz` e `LowRes/res.dz`: 679 membros cada (`tools/dz_extract.py --list`, entradas
0..678; `--verify`: 0 divergências). Extraídos, dão 679 arquivos, nesta divisão:

| tipo | quantidade | onde | camada do MODDING_GOAL | spec |
|---|---|---|---|---|
| `.bin` de dados | 9 | `bin/` | 1 | anim2d, anim3d, animdata, color, image, minigame_repairing_board_0, simsdata, simsui, soundevents (.md) |
| `.bin` de texto | 12 | `l10n/<língua>/strings_generic.bin`, `strings_hdr.bin` (de, en, es_ES, fr_FR, it, pt_BR) | 1 | strings.md |
| `.group.bin` (Marmalade) | 1 | `fonts/fonts.group.bin` | 1 | fonts_group.md |
| `.m3g` (modelos, texturas, atlas) | 287 | raiz | 2 | — |
| `.png` (pele e roupas `opaque_*`/`paintover_*`) | 285 | raiz | 2 | — |
| `.png` (botões) | 4 | `images/` | 2 | — |
| `.raw` (sons) | 81 | `sounds/` | 2 | soundevents.md cita o tamanho = nº de amostras |

Todos os 22 `.bin` têm ferramenta com ida e volta idêntica (`tools/simsdata.py`, `tools/strings.py`,
`tools/bindata.py`, `tools/fontgroup.py`). Não há outro formato binário de dados no res.dz: os demais membros
são `.m3g`, `.png` e `.raw`, que pertencem à Camada 2. As músicas `.mp3` ficam fora do res.dz
(`obbx/assets/audio/`).

`fonts/fonts_chinese.group` é citado pelo código (0x4a1c8370) mas não existe neste res.dz.
