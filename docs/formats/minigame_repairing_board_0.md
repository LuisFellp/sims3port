# bin/minigame_repairing_board_0.bin

Tabuleiros do minigame de conserto elétrico. 317 bytes, igual em HighRes e LowRes. Ferramenta:
`tools/bindata.py` (formato `minigame_repairing_board_0`).

## Carga
- Recurso 0x35, lido por `FUN_4a0ab184` (chamado de 0x4a0afe80) ao carregar o save, não ao abrir o
  minigame. O leitor em Python termina no byte 317.

## Estrutura
```
s8 n                                   10 tabuleiros
n × tabuleiro:
  u32 a                                vetor +0x8ec (ldr em 0x4a0ab314, logo após a leitura em 0x4a0ab310)
  s8 k, k × {u16 x, u16 y}             pontos (leituras em 0x4a0ab46c / 0x4a0ab49c)
  s8 m, m × u16 id                     (leitura em 0x4a0ab55c)
```
- `a`: no original 0,0,1,1,2,2,3,3,4,4. O fim de `FUN_4a0ab184` monta 6 listas (níveis 0..5): o tabuleiro i
  entra na lista do nível L quando `a[i] <= L`. É o nível mínimo do tabuleiro.
- pontos: x 3..23, y 2..8 (posições na placa); ids 0..22. O significado exato de cada ponto e id
  (componente, encaixe) é **desconhecido**.
- Depois da leitura, dois laços (0x78 e 6 voltas) só montam estruturas em memória; nada mais é lido.

## Testes
- Ida e volta: 317 bytes, idêntico.
- Em jogo (2026-12-05, log): `a` do tabuleiro 0 trocado por 0x1234; probe em 0x4a0ab314 ao carregar o save:
  `hit 1: r0=00001234`, seguido de 0, 1, 1, 2, ... (os outros tabuleiros).
- Em jogo, visual (2026-12-05): o minigame abre pelo caso 0xf da máquina de estados do Sim (`FUN_4a055e70`):
  se `FUN_4a0c1ebc(objeto)` (item 0 do inventário > 0) deixa, chama `FUN_4a0a9d50(mundo, 2, objeto)` →
  `FUN_4a0a9b30`, que sorteia um tabuleiro da lista do nível (`FUN_4a0c1f68`) e monta a placa
  (`FUN_4a0a8b80`). O gancho de pesquisa `S3E_MINIGAME_TEST=2` (game_patches.cpp, desligado sem a variável)
  faz essa mesma chamada no pagamento do lanche, porque nenhum objeto quebrado existe nos saves de teste.
  - original: placa com 3 componentes ("Jogue as peças quebradas no lixo.");
  - pontos e ids do tabuleiro 9 copiados para os 10 tabuleiros (`a` mantido, `bindata.py pack`, 461 bytes):
    a placa mostra 6 componentes nas posições do tabuleiro 9. Confirma que `points` são os encaixes dos
    componentes na placa.
