# l10n/&lt;língua&gt;/strings_generic.bin e strings_hdr.bin

Textos do jogo. Línguas no res.dz: de, en, es_ES, fr_FR, it, pt_BR (HighRes e LowRes iguais).
Ferramenta: `tools/strings.py`.

## Registro
`FUN_4a0ffae8` monta os caminhos com as strings `strings_hdr.bin` (0x4a1c83c0) e `strings_generic.bin`
(0x4a1c83d0) sob `l10n/` (0x4a1b573c) e registra uma entrada por língua.

## strings_hdr.bin
Lido por `FUN_4a0452b0` (stream big-endian, as mesmas primitivas do simsdata.bin):
| offset | tipo | conteúdo |
|---|---|---|
| 0 | 13 bytes | magia `AB 53 74 72 69 6E 67 73 BB 0D 0A 1A 0A` («Strings»\r\n\x1a\n), lida por FUN_4a0240d8 e comparada byte a byte; literal em 0x4a1b5e44. Se não bater, a língua fica vazia (ramo 0x4a0458c8) |
| 13 | str | código da língua (`en`, `pt_BR`...) |
| ... | u32 BE | número de strings (2 em todas as línguas) |
| ... | str × n | [0] nome da língua na lista do menu Idioma; [1] palavra "Idioma" (rótulo da linha nas Opções e título da tela) — os dois verificados em jogo |

`str` = u16 BE com o tamanho + bytes UTF-8 sem terminador (`FUN_4a0243a0`; tamanho 0 cria string vazia).

## strings_generic.bin
Lido por `FUN_4a041d38`: pega o tamanho do arquivo (vtable +0x44), lê tudo num buffer e:
| offset | tipo | conteúdo |
|---|---|---|
| 0 | u16 **little-endian** (leitura nativa `*(ushort*)buf`) | N = tamanho da tabela de strings (1256 em todas as línguas) |
| 2 | linhas | texto UTF-8 (`FUN_4a03b21c(..., "UTF-8")`, literal em 0x4a1b4ef8), cada linha terminada em `\n` (0x0a) |

- A linha i vira a string de id `0x800 + i`. É esse id que o código (ex.: 0x835 Som, 0x81c Iniciar Jogo) e o
  simsdata.bin (pela tabela de ids) usam.
- O laço procura `\n` a partir do byte 2 e grava cada linha na posição seguinte da tabela de N entradas,
  **sem conferir o limite**: um arquivo com mais linhas que N escreve fora da tabela. O que vem depois do
  último `\n` é ignorado (nos arquivos originais não há nada).
- Não há `\r`; os arquivos originais têm exatamente N linhas.
- Marcações vistas no texto (tratamento no código não mapeado): `\0`, `\1`, `\2` (lugares para nomes e
  valores, ex. "\0 is now a stranger"), `|` (aparece em créditos, "Thanks for playing!||The Sims Team").

### O que o port muda (hle/file.cpp)
- `AddPortStrings`: quando N == 1256 (build conhecido), acrescenta a linha 1256 (id 0xce8, "Configurações
  do port" na língua) e grava N = 1257. Com outro N (texto de mod com linhas a mais) a linha do port não é
  acrescentada.
- O jogo dimensiona o buffer com `s3eFileGetFileInt(SIZE)` (carregador 0x4a0273c0), então o tamanho
  devolvido pelo HLE tem de ser o do arquivo já modificado (vale também para arquivos do `S3E_OVERRIDE`).

## Ferramenta
```
python tools/strings.py extract strings_generic.bin out.json
python tools/strings.py pack out.json strings_generic.bin
python tools/strings.py roundtrip l10n/*/strings_*.bin
```
JSON do generic: `{"format": "strings_generic", "count": 1256, "strings": [...], "tail": ""}` (posição i =
id 0x800+i). JSON do hdr: `{"format": "strings_hdr", "lang": "pt_BR", "strings": ["Português/BR", "Idioma"]}`.
O pack recusa `count` menor que o número de linhas e strings com `\n`.

## Testes
- Ida e volta: os 12 arquivos (6 línguas × 2) reconstruídos byte a byte idênticos.
- Em jogo (2026-12-05, `S3E_OVERRIDE`, pt_BR): strings 28 e 37 trocadas -> o menu principal mostra
  "Jogar (mod)" e "Objetivos (mod)"; hdr trocado -> a lista de Idioma mostra "Português (mod)" e a linha
  e o título mostram "Idioma (hdr)".
