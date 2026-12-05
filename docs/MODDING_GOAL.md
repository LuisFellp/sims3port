# Goal permanente: liberar todo o potencial de modificação do The Sims 3 port

Objetivo: transformar o port numa plataforma de modding completa, em que
qualquer dado, arte, som, texto, comportamento e save do jogo possa ser
lido, editado e reinjetado — sem modificar os arquivos originais do jogo.
Trabalhe de forma autônoma, em ordem, com commit e NOTES.md a cada etapa.

## Critério de "liberado"
Um formato/sistema só conta como liberado quando tiver os 4 itens:
1. Especificação em docs/formats/<nome>.md (campos, tipos, offsets, quem
   usa cada campo no código, com endereços como evidência; "desconhecido"
   marcado explicitamente, nunca inventado)
2. Ferramenta em tools/ que extrai para formato legível (JSON/YAML/PNG/WAV/
   glTF conforme o caso) E reempacota de volta
3. Teste de ida e volta: extrair -> reempacotar sem mudanças gera arquivo
   byte a byte idêntico ao original (ou equivalente documentado, se o
   formato tiver padding/ordem livre)
4. Teste em jogo: uma alteração de exemplo aparece/funciona no jogo,
   verificada por captura ou log

## Camada 1 — Dados
Na ordem: simsdata.bin (completo), strings_generic.bin (já entendido:
fechar ferramenta), simsui.bin, animdata/anim2d/anim3d, soundevents,
color, image, minigame_repairing_board_0, e qualquer outro .bin ou formato
encontrado no res.dz. Mapeie tabelas, IDs e referências cruzadas entre
arquivos (ex.: ação -> animação -> som) em docs/formats/xrefs.md.

## Camada 2 — Arte e som
- .m3g: exportar/importar modelos e texturas (glTF + PNG), com teste de
  ida e volta.
- Áudio: MP3 e .raw (documentar formato exato), conversão para/de WAV.
- Imagens/atlas da UI: exportar/importar mantendo coordenadas.

## Camada 3 — Save
- Decifrar sim3dat0 (e outros saves): estrutura, checksums, versões.
- Ferramenta de leitura/edição (dinheiro, habilidades, relacionamentos,
  objetos da casa, progresso) com teste de carregar save editado no jogo.

## Camada 4 — Carregador de mods no port
- Pasta mods/<nome-do-mod>/ com mod.json (nome, versão, autor, ordem de
  carga, dependências).
- Sistema de arquivos virtual: arquivos do mod sobrepõem os do res.dz/OBB
  por caminho, sem tocar nos originais. Também permitir patches parciais
  de dados (ex.: JSON que altera só alguns registros do simsdata) mesclados
  na carga.
- Patches de código declarativos: endereço + bytes originais esperados +
  bytes novos, recusando aplicar se o original não bater. Migrar os
  patches atuais (fade, contador, Loja de Penhores, Configurações do port)
  para esse formato.
- API de hooks em C++ (e avaliar uma camada de script, ex. Lua) para mods
  substituírem ou envolverem funções do jogo: chamar a original, ler/
  escrever memória do jogo, registrar novas ações/opções/textos.
- Overrides de host: substituir música do rádio, vídeo da TV, atalhos de
  teclado, sem mexer em dados.
- Menu de mods em jogo (junto da tela F10): listar, ativar/desativar,
  ordem de carga, conflitos detectados. Log de erros por mod.

## Camada 5 — Código como referência
- Mapear as funções que executam ações, abrem telas, aplicam regras
  (necessidades, carreiras, lojas, filas de ações) e documentar em
  docs/code/<sistema>.md com endereços, assinaturas e uso dos dados.
- Priorize os sistemas que os dados referenciam, para que cada campo de
  dados tenha o código que o consome documentado.

## Entregáveis finais
- docs/MODDING.md: guia para quem quer criar mods (do zero até um mod
  funcionando), com links para cada formato e para a API de hooks.
- mods/examples/: pelo menos um mod de exemplo por camada (texto, dado,
  textura/modelo, som, save, patch de código, hook).
- tools/ com uma CLI única (ex.: s3tool extract|pack|save|validate).
- Pacote de release incluindo as ferramentas e o guia, sem arquivos do jogo.

## Regras
- Nada inventado: todo campo e comportamento com evidência (endereço,
  teste, captura).
- Sempre manter o jogo jogável: rode o smoke test (boot -> casa -> salvar/
  carregar) depois de cada mudança no port.
- Se travar num formato, registre o que falta, deixe a parte conhecida
  utilizável e siga para o próximo.
- Ao fim de cada camada, resumo curto do que ficou liberado e do que falta.
