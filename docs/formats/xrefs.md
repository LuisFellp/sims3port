# Referências cruzadas entre arquivos (Camada 1)

Como os arquivos de dados apontam uns para os outros e para os recursos do res.dz. Só o que foi medido no
código ou em jogo; o resto está marcado como desconhecido nas specs de cada formato.

## Tabela de caminhos (ids de recurso)
- `FUN_4a07ad24(id)` abre a entrada `id` da tabela em 0x4a1b7cd4 (0x3b bytes por entrada, nome com zero no
  fim). Ids dos arquivos de dados:

| id | arquivo | leitor | spec |
|---|---|---|---|
| 0 | bin/anim2d.bin | FUN_4a00a0c4 | anim2d.md |
| 1 | anim2d.m3g | — | (Camada 2) |
| 2 | bin/anim3d.bin | FUN_4a00c294 | anim3d.md |
| 3 | bin/animdata.bin | FUN_4a0051e0 | animdata.md |
| 5 | bin/color.bin | FUN_4a003a48 | color.md |
| 0x18 | bin/image.bin | FUN_4a0051b0 | image.md |
| 0x35 | bin/minigame_repairing_board_0.bin | FUN_4a0ab184 | minigame_repairing_board_0.md |
| 0xb2 | bin/simsdata.bin | FUN_4a0d4ce4 | simsdata.md |
| 0xb3 | bin/simsui.bin | FUN_4a011f68 | simsui.md |
| 0xb6 | bin/soundevents.bin | FUN_4a0f3090 | soundevents.md |
| — | l10n/&lt;língua&gt;/strings_*.bin | FUN_4a041d38, FUN_4a0452b0 | strings.md |
| — | fonts/fonts.group.bin | FUN_4a0ff354 | fonts_group.md |

- Faixas conhecidas: 256..281 atlas `texture_quad_*.m3g`; 595..675 os 81 sons `.raw`.
- Os leitores dos .bin são chamados em sequência por `FUN_4a0147a0`; o do minigame por 0x4a0afe80, ao
  carregar o save.

## Tabelas de tradução de índice (no código, int16 little-endian)
| tabela | entradas | usada por | valores |
|---|---|---|---|
| 0x4a1c4194 | 1736 | simsdata.bin (todos os campos `ref`) | >= 0x800: linha de strings_generic (id - 0x800); menores: ids de outros recursos, por campo |
| 0x4a1b48c0 | 26 | anim2d.bin `sprites[].ref` | 256..281 = atlas texture_quad_* |
| 0x4a1c7d88 | >= 39 | simsui.bin (todos os `ref`) | 0..24 → 256..281 (atlas); 25..38 → 4, 3, 0, -14, ... (desconhecido) |

Um mod só pode apontar para índices que já existem nessas tabelas; estendê-las exige patch de código.

## Ligações medidas
- **simsdata → strings**: campos `ref` com valor >= 0x800 viram texto (teste do simsdata.md e strings.md).
- **anim2d → atlas**: `ref` → 0x4a1b48c0 → id de caminho do atlas.
- **simsui → atlas**: `table_47c[i].ref` → 0x4a1c7d88 → id do atlas; `value` = máscara de cena em que o
  atlas fica carregado (teste: group01 fora da máscara 1 deixa os painéis brancos).
- **animdata → color**: op 10 do animdata lê `color.bin[índice*3..+2]` (FUN_4a003c98, caso 10). Teste visual:
  grupo 7 com a entrada 64 trocada desenha a estrela em vermelho em vez de verde (color.md).
- **código → animdata**: `FUN_4a00120c(controlador, grupo, flags)` escolhe o grupo. Grupo 9: texto do
  dinheiro (`FUN_4a049400`, depois do pagamento em `FUN_4a059524` → `FUN_4a09621c`); grupos 10, 0xb,
  0x10/0x11 em `FUN_4a04a004`/`FUN_4a04a1fc`, `FUN_4a04da8c`, `FUN_4a04c174`. Resultado de ação social:
  `FUN_4a0cef24` devolve [flags, valor passado a `FUN_4a057688`, grupo do animdata] e `FUN_4a059984` cria a
  sobreposição tipo 10 (`FUN_4a096174`) com o terceiro valor. A sobreposição toca o grupo (`FUN_4a04935c` →
  `FUN_4a00120c`), é desenhada por `FUN_4a047cf4` e some quando o grupo termina.
- **soundevents → sons**: `events[i].sound` escolhe o som tocado no evento i (14 → sfx_event_wedding_1.raw,
  medido pelo número de amostras). A tabela completa índice → .raw é desconhecida.
- **minigame_repairing_board_0 → nível**: `a` de cada tabuleiro é o nível mínimo (lista por nível 0..5).
- **anim3d**: (a, b) = intervalo de quadros (teste visual); quem escolhe o registro é desconhecido.

## Cadeia ação → animação → som
Medida em jogo para "Comer lanchinho" na geladeira (2026-12-05; probes e o lr agora impresso no log de
`s3eSoundChannelPlay` com `S3E_LOG=debug`):

```
ação (máquina de estados do Sim, FUN_4a055e70: o caso grava 0x36 em sim+0x144)
  -> FUN_4a052d60(sim, id de animação)            ids do lanche: 0x4d, 0x36, 0x4e; parado: 1, 0
       FUN_4a0e3168 resolve ids negativos por humor/necessidade (-2 -> 5..8, -3 -> 9/10, ...)
       FUN_4a0e3208(mundo, sim+0xb4, id) -> registro do anim3d (tabela de 0x14 bytes por tipo de Sim
       em mundo+0x90; origem da tabela desconhecida)
  -> FUN_4a04e4c4(sim, registro) -> FUN_4a0015d0(modelo, registro, 0x10|0x14) lê anim3d (a, b)
  -> FUN_4a04ef78(sim, evento) -> FUN_4a0f518c(gerenciador de som, evento, x, y, z, 1.0)
       -> soundevents.events[evento].sound -> objeto de som (0x4a077da0) -> s3eSoundChannelPlay
```

| id de animação | registro anim3d | (a, b) | som |
|---|---|---|---|
| 0x4d | 85 | 5195..5245 | — |
| 0x36 | 64 | 3680..3740 | evento 70 (`FUN_4a04ef78(sim, 0x46)` em 0x4a056544) → som 70 = `sfx_eating.raw` (48491 amostras) |
| 0x4e | 86 | 5245..5290 | — |
| 1 (parado) | 8 | 1..100 | — |
| 0 | 7 | 101..120 | — |

- Teste de dados: `soundevents.events[70].sound` = 14 → na hora de comer toca `sfx_event_wedding_1.raw`
  (89436 amostras) no lugar de `sfx_eating.raw`, com o mesmo lr.
- Ids 0x22..0x5c também consultam uma tabela no código (0x4a1b6190: u8 +0x10, u8 +0x4c, s16 +0x88); o s16
  vale -1 para os ids do lanche e 170..175 para sete ids (significado desconhecido).
- Não mapeado: a tabela completa ação do simsdata → caso da máquina de estados, e o conteúdo de mundo+0x90
  para todos os ids (Camada 5). A tabela som → arquivo .raw também só é conhecida para 14 e 70.
