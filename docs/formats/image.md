# bin/image.bin

Arquivo vazio (0 bytes) em HighRes e LowRes. Ferramenta: `tools/bindata.py` (formato `image`, JSON `{}`).

## Carga
`FUN_4a0051b0` inteira:
```
0x4a0051b4 mov r0, #0x18 ; 0x4a0051bc bl FUN_4a07ad24   abre o recurso 0x18
0x4a0051c8 bl FUN_4a023f4c                              cria o stream
0x4a0051d0 bl FUN_4a023e84                              destrói o stream
0x4a0051d4 mov r0, #1                                   devolve 1
```
Nenhuma leitura. O conteúdo do arquivo não é usado por esta build.

## Testes
- Ida e volta: 0 bytes, idêntico.
- Em jogo (2026-12-05): override com 64 bytes 0xff. Log: `override: bin/image.bin ... (64 bytes)`, probes em
  0x4a0051c4 e 0x4a0051d4 com um acerto cada (o carregador roda e retorna), o jogo chega à casa sem erro.
- Equivalência: como `FUN_4a0051b0` não tem nenhuma leitura entre abrir e fechar o stream, nenhum conteúdo
  pode ter efeito em jogo nesta build. O teste em jogo possível é esse: o arquivo é aberto e ignorado.
