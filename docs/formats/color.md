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
- Em jogo, sem gancho (2026-12-05): os probes em 0x4a003dd4 e 0x4a004344 não têm acertos no menu, na casa,
  no lanche nem no telefone. Os grupos 7/8 só tocam depois de ação social (ver animdata.md).
- Sem gancho, tentativas de chegar a uma ação social (2026-12-05): telefonema "Chamar para conversar" com
  o Jake por 300 s de jogo (probes em 0x4a059984, 0x4a096178, 0x4a003dd4 sem acertos: o telefone não passa
  pelo fim de ação social) e convite aceito (o convidado não chega). Os dois saves de teste não têm outro Sim
  na casa. Falta um save com um Sim visitante para ver o efeito sem o gancho.
- Em jogo, com `S3E_FX_TEST=7` (2026-12-05; gancho de pesquisa em `src/hle/game_patches.cpp`, desligado sem a
  variável; cria a sobreposição do grupo 7 junto com o "-§10" do lanche) e o animdata com o item do grupo 7
  em 30000 ms:
  - arquivo original: probe em 0x4a003dd4 com r1, r2, r3 = 0x30, 0xb0, 0x30 = entrada 64 (48, 176, 48);
    a estrela de linhas aparece **verde** sobre o diamante do sim;
  - entrada 64 trocada por (255, 0, 0) com `tools/bindata.py pack`: r1, r2, r3 = 0xff, 0, 0 e a estrela
    aparece **vermelha**, no mesmo lugar (438 pixels diferentes, todos na estrela).
