# Mods no port

O port carrega mods de uma pasta `mods/` ao lado do `sims3port.exe` (outra pasta: `--mods DIR` ou
`mods = DIR` no `sims3port.ini`). Nada nos arquivos do jogo é alterado: tudo é aplicado na memória a
cada abertura. Mudanças (ligar, desligar, ordem) valem na próxima vez que o jogo abrir.

Exemplos funcionando em `mods/examples/` (para testar: `--mods mods/examples`).

## Estrutura de um mod

```
mods/<id>/
  mod.json       obrigatório
  files/...      sobreposição de arquivos
  data.json      patches parciais de dados
  patches.json   patches de código declarativos
  host.json      overrides de host (música, teclas)
  <x>.dll        hooks em C++ (nomeada em mod.json)
  mod.log        escrito pelo port: o que foi aplicado e os erros
```

`mod.json`:

```json
{
  "name": "Compras grátis",
  "version": "1.0",
  "author": "Fulano",
  "description": "uma linha",
  "order": 50,
  "depends": ["outro-mod"],
  "hooks": "free_shopping.dll"
}
```

- `order`: número; menor carrega antes. Depois que o jogador reordena no menu, vale a ordem gravada em
  `mods/mods.json` (`{"order": [...], "disabled": [...]}`).
- `depends` (ou `dependencies`): ids (nomes de pasta) que precisam estar instalados, ligados e antes
  na ordem. Se faltar algum, o mod não é carregado e o erro aparece no menu.

## Sobreposição de arquivos (`files/`)

Um arquivo em `files/<caminho>` substitui o arquivo do jogo com o mesmo caminho: membros do `res.dz`
(`bin/simsdata.bin`, `l10n/pt_BR/strings_generic.bin`, `sounds/*.raw`, texturas...) e arquivos de
`obbx/assets`. Caminhos novos também funcionam. Se dois mods trazem o mesmo arquivo, vale o que carrega
por último, e os dois mostram o conflito.

Exemplo: `mods/examples/beep-eating` troca `sounds/sfx_eating.raw` (PCM 16 bits mono, ver
`docs/formats/soundevents.md`) por três bipes gerados por `tools/gen_example_sound.py`.

## Patches parciais de dados (`data.json`)

Mesclados quando o jogo lê o arquivo, depois da sobreposição:

```json
{
  "strings": {
    "l10n/pt_BR/strings_generic.bin": {"28": "Jogar (com mods)"}
  },
  "bytes": [
    {"file": "bin/simsdata.bin", "offset": 16035, "expect": "00c8", "data": "0064"}
  ]
}
```

- `strings`: troca linhas de um arquivo de textos (índice a partir de 0; formato em
  `docs/formats/strings.md`).
- `bytes`: grava `data` (hex) no `offset`, só se os bytes atuais forem `expect`; senão a edição é
  recusada e registrada como erro. O exemplo `mods/examples/menu-text` baixa o preço do Repair kit
  (T7[0], campo `+0x14`, u16 big-endian, `docs/formats/simsdata.md`) de §200 para §100.
- Duas edições de mods diferentes sobre os mesmos bytes ou a mesma linha são conflito.

## Patches de código declarativos (`patches.json`)

```json
{"patches": [
  {"name": "no-breakdowns", "addr": "0x4a04da8c",
   "orig": ["e92d40f0", "e1a04000"],
   "new":  ["e12fff1e"]}
]}
```

- Palavras ARM de 32 bits em hex. O patch só é aplicado se a memória em `addr` contém exatamente
  `orig` (todas as palavras); senão é recusado ("o código ... não é o esperado (outra versão do
  jogo?)"). `new` pode ser menor que `orig`.
- Uma palavra de `new` pode ser `"bl host:<função>"` ou `"b host:<função>"`, para chamar funções que
  o port registra (usado pelos patches embutidos).
- Dois mods mexendo nos mesmos endereços: o segundo é recusado e os dois mostram o conflito.

Os patches do próprio port usam esse formato e aparecem no menu como mods embutidos
(`src/hle/game_patches.cpp`):

- **Correções do port** (`port-core`): fade de tela e contador do HUD acima de 60 FPS, linha
  "Configurações do port" e linhas de mods nas Opções do jogo.
- **Loja de Penhores aberta** (`pawn-shop`): segue `pawnshop` do `sims3port.ini`.

## Hooks em C++ (`hooks`)

Uma DLL Win64 que exporta `S3eModInit`, com a API de `src/s3e_mod_api.h`:

| função | o que faz |
| --- | --- |
| `log` | linha no log do port e em `mod.log` |
| `read32`, `write32`, `read`, `write` | memória do jogo (endereços ARM) |
| `reg`, `set_reg` | registradores da chamada interceptada (argumentos em r0..r3) |
| `call(addr, args, n)` | chama código do jogo, devolve r0 |
| `hook(addr, fn, user, &original)` | substitui a função em `addr`; `original` chama a versão do jogo |
| `add_string(texto)` | acrescenta um texto aos `strings_generic.bin`; devolve o id de UI |
| `add_option(rótulo, fn, user)` | linha nova na tela de Opções do jogo (até 8 por sessão) |

Restrição do `hook`: a primeira instrução da função não pode usar `pc` nem ser um desvio (o port a
copia para um trampolim). O loader recusa o hook nesses casos e em código já alterado por outro mod.

Exemplo: `mods/examples/free-shopping` intercepta `FUN_4a0c4b24(casa, delta)` (soma `delta` ao
dinheiro em `casa+0x790`), ignora deltas negativos (compras) e adiciona a linha "Mod: +§1000" nas
Opções. É compilado pelo CMake do port (alvo `free_shopping`) direto na pasta do mod.

Camada de script (Lua): avaliada e não incluída por enquanto. A API acima é C pura, então um mod pode
embutir Lua (ou outra linguagem) dentro da própria DLL, sem mudar o port. Ainda não existe a lista de
funções do jogo que valem como pontos de hook; esse mapeamento é a Camada 5 de `MODDING_GOAL.md`.

## Overrides de host (`host.json`)

```json
{
  "music": {"audio/bgm_stereo_latin_salsa.mp3": ["game:audio/bgm_loading_1.mp3", "minha.mp3"]},
  "keys": {"Q": "Escape"},
  "tv": "videos",
  "tv_filter": true
}
```

- `music`: quando o jogo toca a música da chave, o port toca a próxima da lista (em ordem alfabética, uma por vez, voltando ao início). Músicas do
jogo que apontam para a mesma lista dividem a posição: como "Próxima música" do rádio troca de
estação, uma pasta só para as seis estações faz o botão avançar na pasta.
  Um item pode ser um arquivo do mod, uma pasta do mod (todos os `.mp3` dentro) ou `game:<caminho>`
  (outro arquivo do jogo). As estações do rádio são `audio/bgm_stereo_*.mp3`.
- `keys`: troca uma tecla por outra antes do jogo ver o evento (nomes de tecla do SDL).
- `tv`: vídeo(s) para a TV: um arquivo, uma lista ou uma pasta (`.mp4`, `.m4v`, `.mov`, `.wmv`, `.avi`,
  `.mkv`; tocados em ordem alfabética, em loop). Decodificados pelo Media Foundation do Windows, então
  valem os codecs instalados (H.264/AAC em MP4 sempre funciona; AV1 precisa da extensão da Store).
  - A imagem da TV é o atlas `texture_fx_tv_screen.m3g` (32 quadros de 64x32, um canal por linha), que
    o jogo envia à GPU quando a TV liga. O port reconhece esse envio e passa a regravar o atlas com o
    quadro atual do vídeo em todas as células, então qualquer canal mostra o vídeo.
  - `"tv_filter"` (padrão `true`): o vídeo fica com a cara dos canais do jogo (64x32, uma linha sim
    outra não mais escura, bordas escuras, cores lavadas e azuladas). `false`: 256x128 por quadro, limpo.
  - O som do vídeo toca enquanto a tela da TV está sendo desenhada e pausa quando ela sai de cena; a
    música do jogo (inclusive o rádio) espera enquanto isso. Os sons de TV do jogo (`sounds/sfx_tv_*`)
    ficam mudos, a não ser com `"tv_game_sound": true`.

## Menu de mods

F10 → "Mods": lista na ordem de carga com versão, autor e descrição; botão liga/desliga; setas (ou
PgUp/PgDn, Shift+↑/↓) mudam a ordem; Backspace volta. Avisos de conflito em laranja e erros em vermelho
na linha do mod; o texto completo fica em `mods/<id>/mod.log`. Ao fechar, a ordem e os mods desligados
são gravados em `mods/mods.json`.
