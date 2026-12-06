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
- Busca do gatilho no jogo normal (2026-12-05, save do usuário com visitante, `run/visit`): ações sociais
  com o visitante não leram o color.bin (probes sem acertos). No código, os grupos tocados são 0, 9, 10, 0xb,
  0x10, 0x11, os da tabela 0x4a1c3584 (0..6, 9) e os do nível de relacionamento (S9.r2: 9, 12, 13, 14);
  nenhum caminho achado toca os grupos 7/8. Conclusão: no jogo sem modificação o color.bin não tem efeito
  observável; o efeito só aparece com o gancho `S3E_FX_TEST` ou com um animdata que leve o op 10 a um grupo
  tocado.
- Tentativa com dados: comandos do grupo 7 copiados para todos os itens dos grupos 9, 12, 13, 14 (animdata de
  4739 bytes). O lanche (grupo 9, "-§10") não lê a cor: esse texto não passa pelo interpretador de comandos.
  Numa ação social a sobreposição foi desenhada e o jogo caiu em 0x4a0040cc (`FUN_4a003fbc`, ramo do op 0/11,
  tabela de imagens nula): os comandos foram lidos desalinhados. Causa não investigada.
- Decisão do usuário (2026-12-05): parar a busca do gatilho; a evidência do color.bin fica sendo o teste com o
  gancho `S3E_FX_TEST`.
