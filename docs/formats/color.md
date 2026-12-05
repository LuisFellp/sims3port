# bin/color.bin

Paleta de 100 cores RGB. 300 bytes, igual em HighRes e LowRes. Ferramenta: `tools/bindata.py` (formato
`color`; JSON = lista de [r, g, b]).

## Carga
- Recurso 5, lido inteiro por `FUN_4a003a48`: tamanho em global+0x14, leitura com `FUN_4a03ac5c`, guardado
  num vetor de bytes em param_1+0x14 (contagem em +0x1c).
- Sem cabeçalho: o arquivo é só `r, g, b` repetido. A entrada i está em i*3.

## Consumidor
- Único uso achado: op 10 do `animdata.bin` (`FUN_4a003c98` e `FUN_4a0041b8`, caso 10): lê
  `vetor[idx*3], [idx*3+1], [idx*3+2]` do objeto `FUN_4a00f83c()+0x80` e chama vtable +0xa4(r, g, b)
  (instruções 0x4a003dd4 e 0x4a004344).
- No arquivo original o op 10 aparece 9 vezes, só nos grupos 7 (item 0) e 8 (itens 0..7), sempre com
  índice 64.

## Testes
- Ida e volta: 300 bytes, idêntico.
- Em jogo (2026-12-05): com as 100 cores trocadas por vermelho, o jogo carrega o arquivo do override
  (`override: bin/color.bin ... (300 bytes)`), mas nada muda na tela: os probes em 0x4a003dd4 e 0x4a004344
  não têm acertos no menu, na casa, no lanche nem no telefone. Efeito visível **não demonstrado**: falta
  achar a situação que toca os grupos 7/8 do animdata.
