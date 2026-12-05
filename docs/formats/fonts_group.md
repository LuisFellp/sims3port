# fonts/fonts.group.bin — NÃO decodificado

612648 bytes. Grupo de recursos compilado do Marmalade (IwResManager), com as fontes do jogo. Situação:
**sem ferramenta e sem ida e volta**. Este arquivo registra o que se sabe para quem continuar.

## Evidência
- Caminhos no código: `fonts/fonts.group` (0x4a1c835c) e `fonts/fonts_chinese.group` logo depois. O arquivo
  no res.dz tem o sufixo `.bin` (`fonts/fonts.group.bin`); a versão chinesa não existe neste res.dz.
- Referências ao caminho: 0x4a0ff800, 0x4a0ff88c, 0x4a0ff978, todas em `FUN_4a0ff354`, que compara o idioma
  três vezes (`FUN_4a03b444`), escolhe um caso 1..4 e carrega o grupo. Se o caso é o mesmo de antes
  (param_1+0xd0) não recarrega; se havia grupo (+0xcc), descarrega antes (`FUN_4a17ad00`).
- Nomes de fonte usados pelo código: `font_28` (0x4a1c8340), `font_12` (0x4a1c8348), `font_15` (0x4a1c8350),
  referenciados em 0x4a0fabdc..0x4a0fb86c (`FUN_4a0fa288` e vizinhas).
- Classes do Marmalade presentes no binário (nomes RTTI): CIwResGroup, CIwResList, CIwGxFont,
  CIwGxFontCharMap, CIwGxFontLinearMap, CIwGxFontRangeMap, CIwImage, CIwTexture, CIwMaterial,
  CIwGxShaderTechnique.
- Cabeçalho: `3d 03 07 02 00 00 87 e0 81 80 0e 00 00 00 'fonts' ...` (inteiros little-endian, ao contrário
  dos .bin de dados). Perto do fim aparecem nomes de uniform de shader (`inPMVMat` em 0x958b2, `inUVScale`
  em 0x95906). Entre 0x66 e ~0x4000 os bytes parecem pixels de 4 bits (padrões 0x11/0x10/0x01). Nada disso
  foi confirmado pelo código.

## Testes em jogo (2026-12-05, `S3E_OVERRIDE`)
- Zerar 0x66..0x4000: o jogo carrega o arquivo e o menu principal fica igual (região não usada no menu,
  ou não é imagem).
- Trocar todo byte não nulo de 0x66..0x90000 por 0x11: o jogo cai durante a carga. Pilha (heurística):
  0x4a0ff4a8 (`FUN_4a0ff354`) → 0x4a03ab9c → 0x4a17ac14 .. 0x4a17daf8 (código de recursos do Marmalade),
  exit code 6. Prova que o arquivo é lido e desserializado pelo carregador acima.

## Próximo passo
Mapear o desserializador (0x4a178880..0x4a17e3ec) a partir de `FUN_4a17ad00` e da carga em `FUN_4a0ff354`,
começando pelo cabeçalho e pela lista de recursos do grupo.
