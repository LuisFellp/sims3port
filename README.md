<div align="center">

# Sims3Port

### The Sims 3 de celular rodando nativo no Windows, com até 180 FPS

![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011%20x64-0078D6?logo=windows&logoColor=white)
![Licença](https://img.shields.io/badge/licen%C3%A7a-GPL--2.0--or--later-blue)
![FPS](https://img.shields.io/badge/at%C3%A9-180%20FPS-brightgreen)
![Vulkan](https://img.shields.io/badge/Vulkan-via%20ANGLE-AC162C?logo=vulkan&logoColor=white)
![AMD FSR](https://img.shields.io/badge/AMD-FSR%203.1-ED1C24?logo=amd&logoColor=white)

</div>

O Sims3Port é um port não oficial da versão Android de *The Sims 3* (feita com o Marmalade SDK) para
Windows 64 bits. Não é um emulador de Android: o executável ARM do jogo é carregado e traduzido para o PC,
e as chamadas que ele faz ao Marmalade são atendidas por código nativo do Windows.

> **Este repositório não contém o jogo.** Nenhum APK, OBB, `.s3e`, `.dz`, textura, som ou código da EA
> está aqui. Você usa os arquivos da **sua própria cópia** de The Sims 3 para Android. *The Sims* é marca da
> Electronic Arts, e este projeto não tem relação com a EA.

## Índice

- [O que muda em relação ao celular](#o-que-muda-em-relação-ao-celular)
- [Instalação](#instalação)
- [Controles](#controles)
- [Configurações](#configurações)
- [Loja de Penhores e carreira Criminosa](#loja-de-penhores-e-carreira-criminosa)
- [Desempenho](#desempenho)
- [Como funciona](#como-funciona)
- [Compilando](#compilando)
- [Créditos](#créditos) e [licença](#licença)

---

## O que muda em relação ao celular

| | No celular | No Sims3Port |
|---|---|---|
| **Quadros por segundo** | até 60 | **até 180** com vsync, mais de 200 sem vsync |
| **Resolução** | a da tela do aparelho | 1280×720 por padrão, ou a **nativa do monitor** (1440p, 4K…) |
| **Anti-aliasing** | nenhum | MSAA 2/4/8×, SSAA 2/4× ou AMD FSR 3.1 / 4 |
| **Renderizador** | OpenGL ES 2 | OpenGL ES do driver, **Vulkan** ou **Direct3D 11** (via ANGLE) |
| **Latência** | — | AMD Anti-Lag 2 (opcional) |
| **Controle** | toque | mouse: clique = toque, arrastar = deslizar |
| **Janela** | tela cheia | janela redimensionável ou tela cheia |
| **Saves** | armazenamento interno | uma pasta normal: `%APPDATA%\Sims3Port` |
| **Loja de Penhores** | sempre fechada para quase todo mundo | pode ser aberta por uma opção ([detalhes](#loja-de-penhores-e-carreira-criminosa)) |

O comportamento do jogo não foi reescrito. As únicas mudanças no código do jogo são correções pequenas,
conferidas instrução por instrução: duas para bugs que só aparecem acima de 60 FPS e a opção da Loja de
Penhores, que vem desligada.

---

## Instalação

**Você precisa de:**

- Windows 10 ou 11, 64 bits.
- Uma placa de vídeo com driver que ofereça OpenGL ES 3 (qualquer placa recente, dedicada ou integrada).
  Para o modo Vulkan, um driver Vulkan atualizado.
- O **`.apk`** e o **`.obb`** da sua cópia do jogo. O OBB tem um nome parecido com
  `main.1006011.com.eamobile.sims3_row_qwf.obb`.

O runtime do Visual C++ já vem na pasta, então não há mais nada para instalar.

**Passos:**

1. Baixe o pacote na aba [Releases](../../releases) e descompacte onde quiser.
2. Arraste o `.apk` e o `.obb` para cima do `instalar_jogo.cmd`. Ele copia só o que o jogo precisa:

   ```
   Sims3Port\
     sims3port.exe, *.dll, sims3port.ini, LEIA-ME.txt
     apk\assets\The Sims 3.s3e        ← do APK
     obbx\assets\HighRes\res.dz       ← do OBB
     obbx\assets\LowRes\res.dz
     obbx\assets\audio\*.mp3
   ```

   Se preferir fazer à mão: APK e OBB são arquivos `.zip`. Copie o conteúdo de `assets\` do APK para
   `apk\assets\` e o de `assets\` do OBB para `obbx\assets\`.
3. Abra o `sims3port.exe`.

Os saves ficam em `%APPDATA%\Sims3Port` (`sim3dat0` é o jogo, `sim3set` são as opções do jogo). Para
fazer backup, basta copiar essa pasta.

---

## Controles

| Tecla / ação | O que faz |
|---|---|
| Clique | Toque na tela |
| Clicar e arrastar | Deslizar: girar o Sim, rolar listas, mover a câmera |
| `Esc` | Botão **Voltar** do celular |
| `F10` | Configurações do port |
| `F11` ou `Alt+Enter` | Janela / tela cheia |
| `F3` | Painel de desempenho (começa escondido; F3 alterna completo, compacto e escondido) |
| `A` / `D` na pescaria | Seguram a seta esquerda / direita (gira a vara) |
| `Espaço` na pescaria | Puxão para fisgar quando aparecer "Tiralo su!" (substitui arrastar o anzol para cima) |

A janela pode ser redimensionada: a imagem acompanha e mantém a proporção.

---

## Configurações

Aperte **`F10`** durante o jogo, ou toque em **Configurações do port** no menu Options do próprio jogo
(no menu principal e no "●●●" durante a partida).

A tela grava tudo no `sims3port.ini`, ao lado do executável. Tela cheia e limite de FPS mudam na hora. As outras opções valem quando você abrir o jogo de novo, e a tela avisa quando é o caso. Opções
que dependem de outra aparecem apagadas, com o motivo: o FSR, por exemplo, precisa do renderizador Vulkan.

| Opção na tela | Chave no ini | Valores | O que faz |
|---|---|---|---|
| Tela cheia | `fullscreen` | `0` / `1` | começa em tela cheia |
| Limite de FPS | `fps` | `60` (padrão), `120`, `144`, `0` | `0` acompanha a taxa do monitor (vsync) |
| Resolução | `size` | `1280x720` (padrão), `native` | `native` desenha na resolução do monitor |
| Renderizador | `renderer` | `gl` (padrão), `vulkan`, `d3d11` | `vulkan` e `d3d11` usam o ANGLE, incluído no pacote |
| Anti-aliasing | `aa` | `off`, `msaa2/4/8`, `ssaa2/4` | veja a tabela abaixo |
| AMD FSR | `fsr` | `0` / `1` (FSR 3.1) / `4` (FSR 4) | anti-aliasing temporal; precisa de `renderer = vulkan` e substitui o `aa`. O FSR 4 só roda em placas RDNA 4 (RX 9000) |
| AMD Anti-Lag 2 | `antilag` | `0` / `1` | menos atraso de entrada; precisa de `renderer = vulkan` |
| Português no menu de idiomas | `ptbr` | `0` (padrão) / `1` | o menu Language passa a ter English, Español e Português/BR |
| Loja de Penhores aberta | `pawnshop` | `0` (padrão) / `1` | abre a loja e a carreira Criminosa ([por quê](#loja-de-penhores-e-carreira-criminosa)) |

No ini, `game = <pasta>` indica onde estão `apk\` e `obbx\`, e `save = <pasta>` muda a pasta dos saves.
Toda chave também existe na linha de comando (`sims3port.exe --help`), e a linha de comando tem prioridade.

**Anti-aliasing:**

| Modo | O que suaviza |
|---|---|
| `msaa2` / `msaa4` / `msaa8` | bordas de objetos e paredes; plantas e grades usam *alpha-to-coverage* |
| `ssaa2` / `ssaa4` | tudo, inclusive cabelo e folhagem: o 3D é desenhado com 2× ou 4× mais pixels; a interface fica na resolução normal |
| FSR | bordas e serrilhado em movimento, usando os quadros anteriores |

Numa RX 9070 XT em 1440p nenhum desses modos custou FPS mensurável, porque o jogo é limitado pela CPU. Uma
boa combinação para começar é `fps = 0`, `size = native` e `aa = ssaa4`.

> **FSR com o pacote do GitHub:** as DLLs do FSR têm licença própria da AMD e não vêm no zip. Baixe o
> [FidelityFX SDK 2.4](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases) e copie
> `amd_fidelityfx_loader_vk.dll` e `amd_fidelityfx_upscaler_vk.dll` de `Kits/FidelityFX/signedbin/` para a
> pasta do jogo. Sem elas o jogo abre normalmente e o FSR fica desligado.

---

## Loja de Penhores e carreira Criminosa

No jogo original, a Pawn Shop mostra *"Pawn Shop - closed until further notice."* para quase todo mundo,
mesmo para quem completou todos os objetivos que conseguiu.

O motivo está no código do jogo. A loja e a carreira Criminosa dependem de uma única marcação no save, e o
jogo só a liga quando o número de objetivos concluídos chega ao total de **73**. Esse total inclui os 55
objetivos gerais **e os 18 objetivos de persona das seis personas**, não só os da persona do seu Sim.

Com **`pawnshop = 1`** (ou "Loja de Penhores aberta" na tela `F10`), a loja passa a abrir. Na porta
aparecem a oferta de emprego da carreira Criminosa (o primeiro cargo é "Thug", com a chefe Nina) e os
itens da loja, como o carro vermelho. A opção não altera o save: desligada, o jogo volta a se comportar
como o original.

A investigação completa, com os endereços no código, está no [`NOTES.md`](NOTES.md).

---

## Desempenho

Medido com `tools/bench_scenes.py` (mediana de 15 segundos) num Ryzen 7 9800X3D com Radeon RX 9070 XT,
em 1440p a 180 Hz:

| Cena | GL sem vsync | Vulkan sem vsync | Vulkan com vsync |
|---|---|---|---|
| Create-a-Sim | 229 FPS | 226 FPS | 182 FPS |
| Casa (lote cheio) | 193 FPS | 213 FPS | 177–180 FPS |
| Mapa da cidade | 572 FPS | 506 FPS | 186 FPS |

A imagem do Vulkan é praticamente igual à do GL (diferença média de 0,05 em 255 níveis de cor). As
chamadas gráficas custam de 0,15 a 0,33 ms por quadro: quase todo o tempo é o próprio jogo executando, por
isso a CPU é quem limita.

---

## Como funciona

```
 ┌──────────────────────────┐
 │  The Sims 3.s3e (ARM)    │  o binário original, nunca modificado no disco
 └────────────┬─────────────┘
              │ loader XE3U: descompacta (LZMA), aplica relocações, resolve 334 imports
              ▼
 ┌──────────────────────────┐
 │  CPU ARM emulada         │  dynarmic (JIT ARM→x64, padrão) ou Unicorn (--interp, referência)
 └────────────┬─────────────┘
              │ cada import do Marmalade vira uma chamada a uma função C++ do port (HLE)
              ▼
 ┌──────────────────────────────────────────────────────────────────────┐
 │  HLE do Marmalade: s3eDevice, s3eFile (.dz), s3eAudio (MP3),         │
 │  s3eSound, s3ePointer, s3eKeyboard, s3eTimer, s3eThread, EGL, GLES 2 │
 └────────────┬─────────────────────────────────────────────────────────┘
              ▼
 ┌──────────────────────────┐   ┌───────────────────────────────────────┐
 │  SDL2: janela, entrada,  │   │  GLES do driver  ─ ou ─  ANGLE         │
 │  áudio, tela cheia       │   │  (Vulkan / D3D11) + FSR + Anti-Lag 2  │
 └──────────────────────────┘   └───────────────────────────────────────┘
```

- **Loader próprio.** O formato `.s3e` foi entendido a partir do binário e do runtime do Marmalade
  ([`docs/s3e-format.md`](docs/s3e-format.md)), assim como os pacotes de recursos `.dz`
  ([`docs/dz-format.md`](docs/dz-format.md)).
- **Dois motores de CPU.** O [dynarmic](https://github.com/azahar-emu/dynarmic) é o padrão, pela velocidade.
  O Unicorn fica como referência: o teste diferencial `S3E_DIFF` repete trechos do jogo no Unicorn e
  compara o resultado com o do dynarmic.
- **Ponto flutuante nativo.** O jogo foi compilado para ARM sem FPU, então toda conta com `float` passava
  por rotinas de software. O port troca essas rotinas por float do PC, validado contra as originais.
- **Superfície virtual.** O jogo desenha numa "tela de celular" que na verdade é um framebuffer do port,
  depois escalado e apresentado na janela.
- **Base de conhecimento** em [`docs/kb/`](docs/kb/): cada API do Marmalade usada pelo jogo, com a origem
  de cada informação.

### Correções no código do jogo

Cada correção é aplicada na memória, só depois de conferir que as instruções originais estão onde deveriam
(`src/hle/game_patches.cpp`):

- **Fade de tela que travava acima de ~140 FPS.** O jogo avançava o fade com `tempo_do_quadro / 8` em
  número inteiro. Com quadros de menos de 8 ms, o resultado era zero e o fade nunca terminava. A correção
  acumula o tempo que sobra entre quadros e avança em passos inteiros, sem os quadros tingidos que uma
  correção mais simples causava.
- **Contador de dinheiro preso à taxa de quadros.** A animação andava no mínimo 1 unidade por quadro, então
  ficava três vezes mais rápida a 180 FPS. Agora o passo mínimo é por tempo: dura os mesmos 167 ms em
  qualquer FPS.
- **Loja de Penhores** (opcional, desligada por padrão): a função que responde se a loja está aberta passa
  a responder sim. Veja [a seção acima](#loja-de-penhores-e-carreira-criminosa).

Procurei no binário outros padrões de lógica presa à taxa de quadros e testei a 60, 144 e 180 FPS. Não
apareceu nenhum outro.

### Vulkan, FSR e Anti-Lag

O renderizador opcional usa o [ANGLE](https://chromium.googlesource.com/angle/angle), a camada que o Chrome
usa para rodar OpenGL ES sobre Vulkan e Direct3D, compilado da fonte oficial por `tools/build_angle.ps1`.
Sobre ele roda o AMD FidelityFX SDK 2.4:

- **Vetores de movimento.** O jogo não gera vetores de movimento, então o port reescreve os shaders dele
  (GLSL ES 1.00 → 3.00) com uma saída extra e calcula, para cada objeto, onde ele estava no quadro anterior.
- **Jitter só na cena 3D**, para a interface não tremer.
- **FSR dentro do dispositivo Vulkan do ANGLE**, entre o fim da cena 3D e o começo da interface, que é
  desenhada depois, nítida.
- **FSR 3.1 ou FSR 4.** O FSR 4 (`fsr = 4`, exclusivo das RX 9000) usa cerca de 500 MB a mais de memória que
  o 3.1; numa imagem 720p a diferença é pequena, então vale comparar e escolher.
- **Anti-Lag 2** ativado no ANGLE por um patch pequeno aplicado pelo script de build.

O Frame Generation do FSR ficou de fora: ele exige trocar o *swapchain*, que pertence ao ANGLE, e o jogo
já roda no limite do monitor.

---

## Compilando

Só é preciso para mexer no código. Para jogar, use o pacote da aba Releases.

**Requisitos:** Visual Studio 2022 Build Tools (C++ e Windows SDK), CMake, Ninja, o vcpkg que vem com o VS
(o `build_env.cmd` aponta para ele), Git e Python 3.

```bat
:: 1. dependências (SDL2, Unicorn, liblzma, zlib, minimp3, boost) via vcpkg
deps.cmd

:: 2. o JIT dynarmic, num commit fixo (Git Bash ou WSL)
sh tools/fetch_dynarmic.sh

:: 3. compilar → build\RelWithDebInfo\sims3port.exe
build.cmd
```

**Opcional, para Vulkan, FSR e Anti-Lag:**

```powershell
# ANGLE com Vulkan + D3D11, da fonte oficial (baixa alguns GB)
pwsh tools\build_angle.ps1

# FidelityFX SDK 2.4 (cabeçalhos + DLLs assinadas da AMD), fora do git
git clone --depth 1 --branch v2.4.0 https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK refs\fidelityfx-sdk-2.4

build.cmd
```

Sem o SDK da AMD o port compila normalmente e `--fsr` só avisa que não está disponível.

`pwsh tools\package_release.ps1` monta o pacote em `dist\` com o executável, as DLLs, o runtime do
Visual C++, as licenças e o `source.zip` do commit exato, como a GPL pede.

### Ferramentas

| Ferramenta | Para que serve |
|---|---|
| `tools/bench_scenes.py` | benchmark de três cenas pesadas, com e sem vsync |
| `tools/stutter_check.py` | procura engasgos acima de 33 ms e mede a memória |
| `tools/aa_compare.py` | compara os modos de anti-aliasing |
| `tools/fade_tint_test.py`, `tools/transition_test.py`, `tools/hud_counter_test.py` | testes das correções de alto FPS |
| `tools/framelock_scan.py` | procura lógica presa à taxa de quadros |
| `tools/s3e_dump.py`, `tools/dz_extract.py` | inspecionam o binário e os pacotes de recursos |

Para investigar o jogo em execução:

| Variável | O que faz |
|---|---|
| `S3E_WATCH_TEXT="texto"` | acha o texto na memória e registra quem o lê |
| `S3E_WATCH=<endereço>` | registra acessos a um endereço de memória (`S3E_WATCH_READS=1` inclui leituras) |
| `S3E_WATCH_BT=1` | junta a cadeia de chamadas a cada acesso registrado |
| `S3E_PROBE=<endereço>,...` | registra cada passagem por uma instrução, com os registradores |
| `S3E_DIFF=<ms>` | a cada intervalo, repete um trecho no Unicorn e compara com o dynarmic |

O diário do projeto, com cada decisão, endereço e medição, está em [`NOTES.md`](NOTES.md).

---

## Créditos

- **[OlhaGatito/The-Sims-3-Android-port](https://github.com/OlhaGatito/The-Sims-3-Android-port)** (MIT):
  loader nativo deste mesmo jogo para handhelds Linux ARM e a principal fonte sobre o que o jogo espera do
  Marmalade.
- **[LeithSilver/mgsm](https://github.com/LeithSilver/mgsm)** (GPL-2.0+): port de *Metal Gear Solid Mobile*,
  outro jogo Marmalade, para PC. A arquitetura deste projeto segue a dele.
- **[knot126/Marmalade-Modding](https://github.com/knot126/Marmalade-Modding)**, **S3ELoader** e
  **[resident-evil-degeneration-arm64](https://github.com/yogiags56/resident-evil-degeneration-arm64)**:
  documentação de formatos e ferramentas.
- **[dynarmic](https://github.com/azahar-emu/dynarmic)** (0BSD), **[Unicorn](https://www.unicorn-engine.org/)**
  (GPL-2.0), **[SDL2](https://www.libsdl.org/)** (zlib), **[minimp3](https://github.com/lieff/minimp3)**
  (CC0), **liblzma** e **zlib**.
- **[ANGLE](https://chromium.googlesource.com/angle/angle)** (BSD-3) e o **Vulkan Loader** da Khronos
  (Apache-2.0).
- **[AMD FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK)**: cabeçalhos usados na
  compilação. As DLLs da AMD têm licença própria e não fazem parte deste repositório.

As licenças completas vão na pasta `licenses\` do pacote.

## Licença

O Sims3Port é software livre sob a **GNU GPL versão 2 ou posterior** ([`COPYING`](COPYING)). A licença vem
do Unicorn, ao qual o port se liga.

*The Sims* e *The Sims 3* pertencem à Electronic Arts. Este projeto não é afiliado nem endossado pela EA e
não distribui nenhum arquivo do jogo. Para jogar, use a sua própria cópia.
