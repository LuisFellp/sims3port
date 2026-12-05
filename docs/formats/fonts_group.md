# fonts/fonts.group.bin

Grupo de recursos compilado do Marmalade (IwResManager) com as 6 fontes do jogo e um shader de texto.
612648 bytes. Ferramenta: `tools/fontgroup.py` (extract → `group.json` + PNG por página; pack; roundtrip).

Decodificado: o enquadramento do grupo, os nomes, e as imagens de todas as páginas das fontes. Mantido
como bytes crus: as tabelas de glifos depois das páginas (`<fonte>/glyphs.bin`), o recurso de shader e
alguns campos de cabeçalho marcados abaixo.

## Carga
- Caminho `fonts/fonts.group` (0x4a1c835c; `fonts/fonts_chinese.group` logo depois, ausente deste res.dz).
  Referências em 0x4a0ff800, 0x4a0ff88c, 0x4a0ff978, todas em `FUN_4a0ff354`, que escolhe o grupo pelo
  idioma (três `FUN_4a03b444`), descarrega o anterior (`FUN_4a17ad00`) e carrega o novo.
- Nomes de fonte usados pelo código: `font_28` (0x4a1c8340), `font_12` (0x4a1c8348), `font_15` (0x4a1c8350),
  referenciados em 0x4a0fabdc..0x4a0fb86c.

## Hash de nomes
Os nomes de classe e de recurso aparecem como hash de 32 bits: djb2 sobre o nome em minúsculas
(`h = 5381; h = h*33 + c`). Conferido: `CIwGxFont` = 0xa68776be, `ResGroupMembers` = 0x8081e087,
`ResGroupResources` = 0xdc3c2177, `CIwGxShaderTechnique` = 0x62ab11c4, `font_9` = 0xfde42074,
`textShader` = 0xb3a1a4e1. A pista dos dois primeiros valores veio de um tópico do reshax.com sobre
`.group.bin` de outro jogo Marmalade, que nomeia arquivos `dc3c2177` e `8081e087`. A referência de
`CIwResGroup` no SDK lista `_Serialise_ResGroupMembers` e `_Serialise_ResGroupResources` (além de
`ResGroupHST`, `ResGroupChildPaths`, `ResGroupDirectory`, `BlockSizes`, que este arquivo não usa).

Fontes (documentação do SDK arquivada no Wayback Machine; o espelho developer.roolez.com está com
certificado inválido): `classCIwImage.html`, `classCIwGxFont.html`, `classCIwResGroup.html`,
`group__iwgxfonttypes.html` e `iwutilapioverview/serialisation.html`, em
`https://web.archive.org/web/2015/http://developer.roolez.com/marmaladesdk/api/api/`.

## Estrutura (inteiros little-endian)
```
0x00  6 bytes   3d 03 07 02 00 00                      desconhecido (versão?)
0x06  u32       hash ResGroupMembers
0x0a  u32       tamanho do bloco, contando este campo (14)
0x0e  10 bytes  "fonts" + zeros                        nome do grupo
0x18  u32       hash ResGroupResources
0x1c  u32       tamanho do bloco, contando este campo (0x95908, termina em 0x95924)
0x20  u32       número de listas (2)
      lista:    u32 hash da classe, u32 n, 2 bytes (01 01, desconhecido),
                n × recurso: u32 tamanho (contando o campo) + conteúdo
0x95924 4 bytes zeros                                  desconhecido
```
Listas: `CIwGxFont` com 6 recursos (font_9, font_12, font_15, font_18, font_24, font_28) e
`CIwGxShaderTechnique` com 1 (`textShader`; contém o texto GLSL, com `inPMVMat`, `inUVScale`).

### Recurso CIwGxFont
```
u32 hash do nome
10 bytes        8 zeros + 00 04                        desconhecido
u32 páginas     1, 1, 2, 3, 5, 7
páginas × {
  u32 hash      (consecutivo dentro da fonte: 0xe79b67c0, ...; nome desconhecido)
  0c 43 04 00 00 00  00 00 80 45  00 00 80 45          constantes (dois float 4096.0), desconhecidas
  u8 formato    0x24 = 4 bits com paleta, 0x05 = 16 bits
  00 10
  u16 largura, u16 altura, u16 pitch                   128×256 (uma página 128×128); pitch 64 ou 256
  4 zeros
  altura × pitch bytes de pixels
  32 bytes de paleta (só formato 0x24): 16 × u16
  1 byte        (zero)
}
resto           tabelas de glifos (não decodificadas): glyphs.bin
```
- O byte de formato é o `CIwImage::Format` do SDK. A documentação lista o enum sem valores explícitos;
  contando na ordem declarada, 5 = `RGBA_4444` e 0x24 (36) = `PALETTE4_ABGR_4444`. Isso bate com os dados:
- Formato 0x24 (`PALETTE4_ABGR_4444`): índice de 4 bits, **nibble baixo primeiro** (com o alto primeiro as
  letras saem embaralhadas). Paleta de 16 × u16 ABGR4444: alfa no nibble alto, R no baixo (0x0fff = branco
  transparente, 0xffff = branco opaco).
- Formato 0x05 (`RGBA_4444`): u16 por pixel, R no nibble alto e alfa no baixo (o primeiro pixel 0xfff0 é
  branco transparente). As páginas extraídas mostram as letras corretas nos dois formatos.
- O SDK documenta só os atributos do arquivo-fonte `.gxfont` (`image`, `charmap`, `kerning`, `kern`, `map`,
  `leading`, `default`...), as structs internas `CIwGxFontTexturePage` e `CIwGxFontIndividualKern` (sem
  campos) e `CIwGxFontGlyphID = uint16`. O layout serializado de `CIwGxFont::Serialise` não é público.
- Começo das tabelas de glifos (font_9, a partir de 0x4084): entradas de 10 bytes com valores em múltiplos de 16 e 32
  (prováveis posições e larguras na página). Estrutura **desconhecida**.

## Ferramenta
```
python tools/fontgroup.py extract fonts.group.bin pasta/
python tools/fontgroup.py pack pasta/ fonts.group.bin
python tools/fontgroup.py roundtrip fonts.group.bin
```
Páginas 0x24 viram PNG indexado (os índices são o que o jogo lê; um PNG salvo em RGBA é mapeado de volta
para a entrada mais próxima da paleta). Páginas 0x05 viram PNG RGBA (4 bits por canal, valores ×17).
Os tamanhos são recalculados no pack.

## Testes
- Ida e volta: 612648 bytes, idêntico.
- Em jogo (2026-12-05, `S3E_OVERRIDE`): as 19 páginas extraídas, com o alfa invertido nos PNG e
  reempacotadas pela ferramenta → no menu principal e no HUD o texto aparece em negativo (caixas cheias
  com a letra vazada).
- Antes da decodificação: trocar bytes ao acaso derrubava o jogo no desserializador (pilha 0x4a0ff4a8 →
  0x4a17ac14..0x4a17daf8), o que mostra que o arquivo é lido por `FUN_4a0ff354`.
