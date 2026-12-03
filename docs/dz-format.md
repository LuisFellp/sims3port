# Formato derbh / DTRZ (`res.dz`)

Ferramenta: `tools/dz_extract.py` (`--list`, `--verify`, extração). Implementação nativa no port:
`src/hle/dz.cpp` (monta o arquivo em memória, descomprime cada entrada ao abrir).

Hipótese de layout vinda de [knot126 "Dzip format.md"](https://github.com/knot126/Marmalade-Modding)
e do extrator do [RE: Degeneration](https://github.com/yogiags56/resident-evil-degeneration-arm64);
**validada** nos dois arquivos do Sims 3 decodificando todas as entradas: 679/679 com tamanho exato
(HighRes 75 356 220 bytes, LowRes 61 495 343 bytes, 0 divergências).

Todos os inteiros little-endian.

| off | tipo | campo | Sims 3 HighRes |
|---|---|---|---|
| 0 | char[4] | magic `DTRZ` | |
| 4 | u16 | nº de arquivos | 679 |
| 6 | u16 | nº de pastas (inclui a raiz) | 17 |
| 8 | char | nome da raiz (string vazia → `\0`) | 0 |
| 9 | cstring × nº arquivos | nomes dos arquivos (só o nome) | |
| … | cstring × (pastas−1) | nomes das pastas (separador `\`), sem a raiz | `bin`, `fonts`, `images`, `l10n\de`, …, `sounds` |
| … | {u16 pasta; u16 índice; u16 flags} × nº arquivos | atributos: pasta (0 = raiz), índice do registro de localização (= i aqui), flags (0xFFFF em todos) | |
| … | u16, u16 | cabeçalho da tabela de localização: desconhecido (=1), nº de registros (=679) | @0x6a71 |
| … | {u32 offset; u32 tamanho; u32 tamanho2; u32 método} × n | localização; payload vai de `offset` até o offset do próximo registro (ou EOF) | payload @0x94e5 |

- Método `0x200` = LZMA-alone por entrada (props 5d, dict, u64 tamanho, stream LZMA1 cru) — os 679
  registros usam 0x200. `tamanho` == `tamanho2` == bytes descomprimidos em todos.
- Referências citam `0x100` (armazenado) e `0x008` (gzip); não aparecem aqui.
- Nomes de pasta duplicados (`l10n\de` duas vezes etc.) existem; cada arquivo aponta por índice.
- Conteúdo: `*.m3g` (cenas/modelos/texturas M3G), `*.png` (paintovers de roupa), `bin/*.bin`
  (dados do jogo: anim2d, anim3d, simsdata, simsui, soundevents…), `fonts/`, `images/`, `l10n/<lang>/`
  (strings), `sounds/` (81 efeitos).

No jogo, a biblioteca derbh está linkada no próprio .s3e: ela abre `res.dz` com s3eFile*, e registra
um filesystem via `s3eFileAddUserFileSys` (struct de 16 ponteiros de callback; entradas 0–8
obrigatórias — `libs3e_android.so` so:0x89998). O port aceita o registro mas serve os membros
diretamente no host (descompressão nativa, muito mais rápida que LZMA emulado), mesma estratégia do
loader Linux de referência.
