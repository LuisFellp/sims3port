# CONTEXTO: onde o projeto está e como retomar

Escrito em 2026-12-11 a partir do `NOTES.md`, do `README.md`, do `git log` e do histórico das sessões de trabalho.
O que não consegui confirmar está marcado como **não verificado**.

A pasta completa original (com os arquivos do jogo, builds e logs que não estão no git) fica em
`D:\projetos\sims3port`.

## Objetivo

Port não oficial de *The Sims 3* (versão Android, feita com Marmalade SDK) para Windows 64 bits. Não é emulador de Android:
o executável ARM do jogo (`The Sims 3.s3e`) é carregado e traduzido no PC, e as chamadas ao Marmalade são atendidas por
código nativo (HLE). Licença GPL-2.0-or-later. O repositório não contém nenhum arquivo do jogo.

Segundo objetivo permanente (`docs/MODDING_GOAL.md`): transformar o port numa plataforma de modding, com tudo do jogo
(dados, arte, som, texto, save) legível, editável e reinjetável sem alterar os arquivos originais.

## Estado atual

**Funciona** (medido, ver `NOTES.md`):
- Fases 0 a 5 concluídas: loader do `.s3e`, CPU (Unicorn e dynarmic), HLE, GLES, áudio, input, save. Criar Sim, jogar,
  salvar e carregar passaram no smoke test.
- Até 180 FPS, renderizador OpenGL ES nativo, Vulkan ou D3D11 (via ANGLE), MSAA/SSAA, AMD FSR 3.1/4, AMD Anti-Lag 2,
  linha "Configurações do port" nas Opções do jogo (F10), Loja de Penhores e carreira Criminosa por opção.
- Modding: camada 1 (dados: `simsdata.bin`, `strings_*.bin` e os `.bin` pequenos, com `tools/bindata.py`) liberada;
  camada 4 (carregador de mods em `mods/`, ver `docs/MODDING.md`) feita, incluindo rádio com músicas próprias e vídeo na
  TV (`host.json` "tv", Media Foundation).
- Releases publicadas: v0.1.0 e v0.2.0. **Os commits posteriores à v0.2.0 (carregador de mods, rádio, TV, formatos
  `.bin`) não estão em nenhum release.**

**Não funciona / pendente** (do `NOTES.md`):
- Fase 6 (polimento): falta o teste manual completo do usuário.
- Idioma por posição: o save guarda o índice do menu de idiomas; sem `ptbr = 1` a lista muda e quem escolheu Português
  abre em outro idioma.
- Seta direita da pescaria desenhada fora da tela em 16:9 (só o D alcança).
- Roda do mouse não atua na barra de zoom, nas listas e no catálogo de compra.
- Texto de ajuda da câmera em pt_BR ainda fala em "dois dedos".
- Dois dedos: testado, o jogo não reage.
- Porta de outra casa: "Invadir" deixa o Sim parado na soleira; falta saber se é regra do jogo ou bug.
- `color.bin`: gatilho dos grupos 7/8 não encontrado no jogo normal; busca encerrada, fica o gancho `S3E_FX_TEST`.
- Mods: MP3 é decodificado inteiro na memória (um de 63 min falhou, um de 21 min funcionou); falta tocar em streaming.
  Registrar ações novas de Sim depende do mapa de funções da camada 5. Lua não incluído.

## Onde parei e próximos passos

Última sessão (2026-12-06): vídeo na TV por mod, aprovado em jogo pelo usuário. Depois disso só ajustei a pasta de
jogo local (`dist\Sims3Port`, fora do git). Sugestão de ordem, a partir de `docs/MODDING_GOAL.md` e do `NOTES.md`:
1. Publicar um release com o que veio depois da v0.2.0 (`pwsh tools\package_release.ps1`).
2. Camada 2 (arte e som: `.m3g` para glTF/PNG, `.raw` e MP3 para WAV, atlas da UI, com teste de ida e volta). No
   inventário do `res.dz` há 287 `.m3g`, 289 `.png` e 81 `.raw` (`docs/formats/inventory.md`).
3. Camada 3 (save `sim3dat0`): **não encontrei registro de avanço** nas notas; tratar como não iniciada.
4. Camada 5 (mapa interação, animação e evento), que destrava ações novas de Sim nos mods. Já existe a cadeia medida do
   lanche em `docs/formats/xrefs.md`.
5. Corrigir os pendentes da lista acima (idioma por posição e roda do mouse são os mais baratos).

## Como compilar e rodar

Requisitos: Visual Studio 2022 Build Tools (C++ e Windows SDK), CMake, Ninja, vcpkg do VS (`build_env.cmd` aponta
para ele), Git e Python 3.12.

```bat
deps.cmd                        :: SDL2, Unicorn, liblzma, zlib, minimp3, boost via vcpkg
sh tools/fetch_dynarmic.sh      :: dynarmic num commit fixo (Git Bash ou WSL)
build.cmd                       :: gera build\RelWithDebInfo\sims3port.exe
```

Opcional (Vulkan, FSR, Anti-Lag), do `README.md`:
```powershell
pwsh tools\build_angle.ps1      # ANGLE com Vulkan + D3D11 (baixa alguns GB); o patch AMD está em third_party\patches\
git clone --depth 1 --branch v2.4.0 https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK refs\fidelityfx-sdk-2.4
build.cmd
```

Rodar a partir de uma pasta `run/` dentro do projeto:
`..\build\RelWithDebInfo\sims3port.exe --game .. --stats [--log trace]` (log também em `run\sims3port.log`).
Mods de teste: `--mods mods/examples`. Pacote de release: `pwsh tools\package_release.ps1` (sai em `dist\`).

## Ferramentas externas usadas

Ghidra 12.1.4 headless com JDK 21 (`tools/ghidra_decomp.sh`; a pasta do Ghidra não está no repo), Python com capstone,
unicorn, lief e pyelftools para as ferramentas em `tools/`. Referências baixadas em `refs/` (clones de projetos de
terceiros, listados em `docs/references.md`).

## O que NÃO está no repositório

Tudo isto está só em `D:\projetos\sims3port` (e vem da cópia do jogo do próprio usuário):
- `sims3.apk` e `obb/main.1006011.com.eamobile.sims3_row_qwf.obb`, com os tamanhos e SHA-256 em `NOTES.md`.
- `apk/` e `obbx/` (conteúdo extraído do APK e do OBB, incluindo `res.dz`). O `instalar_jogo.cmd` do release refaz isso.
- `build/`, `dist/` (inclui a pasta de jogo com os mods pessoais de rádio e TV), `run/` e `run_manual/` (saves e logs de teste),
  `refs/` (clones de terceiros, refazíveis com `git clone`), `extracted/`, `out/`.
- Saves do jogo ficam em `%APPDATA%\Sims3Port`, fora da pasta do projeto.
