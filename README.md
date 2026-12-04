<div align="center">

# 🏡 Sims3Port

### The Sims 3 de celular, rodando nativo no Windows. Rápido, nítido e no seu monitor de 180 Hz.

*Um port não oficial e feito por amor da versão Android (Marmalade) de The Sims 3 para Windows x64.
Não é emulador de Android, nem máquina virtual, nem gambiarra de tela espelhada: o executável do jogo é
carregado, traduzido e conversa direto com a sua placa de vídeo.*

![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011%20x64-0078D6?logo=windows&logoColor=white)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white)
![Licença](https://img.shields.io/badge/licen%C3%A7a-GPL--2.0--or--later-blue)
![FPS](https://img.shields.io/badge/at%C3%A9-180%20FPS-brightgreen)
![Vulkan](https://img.shields.io/badge/Vulkan-via%20ANGLE-AC162C?logo=vulkan&logoColor=white)
![AMD FSR](https://img.shields.io/badge/AMD-FSR%203.1-ED1C24?logo=amd&logoColor=white)

</div>

---

> **Antes de tudo:** este repositório **não contém o jogo** e nunca vai conter. Nenhum APK, OBB, `.s3e`,
> `.dz`, textura, som ou trecho de código da EA vive aqui. Você usa os arquivos da **sua própria cópia**
> de The Sims 3 para Android e o port faz o resto. *The Sims* é marca registrada da Electronic Arts; este
> projeto não tem nenhuma relação com a EA.

---

## ✨ Por que isso existe

Na virada para a década de 2010 a EA lançou um The Sims 3 para celular que é uma pequena joia. Você cria seu Sim, arruma a
casa, vai trabalhar, faz amigos, briga com o vizinho e cuida das necessidades. Tudo em pequenas sessões
pensadas para a tela do telefone. O jogo foi feito com o **Marmalade SDK** (da Ideaworks3D), que empacota
tudo num binário ARM próprio, o `.s3e`. Os celulares mudaram, as lojas tiraram o jogo do ar, e ele foi
ficando cada vez mais difícil de jogar.

A ideia deste projeto foi simples de dizer e trabalhosa de fazer: **pegar esse binário ARM e fazê-lo rodar
no PC como se tivesse nascido lá**. Com janela redimensionável, tela cheia, mouse no lugar do dedo,
saves numa pasta normal do Windows e, já que estamos aqui, muito mais quadros por segundo e imagem mais
bonita do que qualquer celular daquela época conseguiria.

## 🎮 O que você ganha

| | No celular | No Sims3Port |
|---|---|---|
| **Taxa de quadros** | até 60 FPS | **até 180 FPS** com vsync (mais de 200 sem vsync nas cenas pesadas) |
| **Resolução** | a da tela do aparelho | 1280×720 por padrão, ou a **nativa do monitor** (1440p, 4K…) |
| **Anti-aliasing** | nenhum | **MSAA 2/4/8×**, **SSAA 2/4×** ou **AMD FSR 3.1** temporal |
| **Renderizador** | OpenGL ES 2 do aparelho | OpenGL ES do driver, **Vulkan** ou **Direct3D 11** (via ANGLE) |
| **Latência** | — | **AMD Anti-Lag 2** opcional |
| **Controle** | toque | mouse (clique = toque, arrastar = deslizar), Esc = Voltar |
| **Janela** | tela inteira do celular | janela redimensionável, F11 / Alt+Enter para tela cheia |
| **Saves** | armazenamento interno | `%APPDATA%\Sims3Port`, fácil de copiar e guardar |
| **Instalação** | loja de apps (que já nem tem o jogo) | descompactar, arrastar dois arquivos, jogar |

E o melhor: **nada do comportamento do jogo foi inventado**. O port interpreta as chamadas que o jogo faz
ao Marmalade e as atende com o equivalente no Windows. Onde o jogo original tinha lógica presa à taxa de
quadros e quebrava acima de 60 FPS, há correções cirúrgicas, verificadas instrução por instrução (veja
[Correções no jogo](#-correções-no-jogo-para-alto-fps)).

---

## 🚀 Jogando em 3 passos

### Você vai precisar de

- **Windows 10 ou 11, 64 bits.**
- Uma **placa de vídeo atual** (AMD, NVIDIA ou Intel) com driver que ofereça OpenGL ES 3. Praticamente
  qualquer placa dedicada ou integrada recente serve. Para o modo Vulkan, um driver Vulkan atualizado.
- Os arquivos da **sua cópia** do The Sims 3 para Android: o **`.apk`** e o **`.obb`** (o OBB tem um nome
  parecido com `main.1006011.com.eamobile.sims3_row_qwf.obb`).

Não há nada para instalar: o runtime do Visual C++ já vem dentro da pasta.

### Passo a passo

1. **Baixe o pacote** na aba [Releases](../../releases) e descompacte onde quiser, por exemplo em
   `D:\Jogos\Sims3Port`.
2. **Arraste o `.apk` e o `.obb`** para cima do `instalar_jogo.cmd`. Ele extrai só o que o jogo precisa e
   deixa a pasta assim:

   ```
   Sims3Port\
     sims3port.exe, *.dll, sims3port.ini, LEIA-ME.txt
     apk\assets\The Sims 3.s3e        ← vem do APK
     obbx\assets\HighRes\res.dz       ← vem do OBB
     obbx\assets\LowRes\res.dz
     obbx\assets\audio\*.mp3
   ```

   Prefere fazer à mão? APK e OBB são arquivos `.zip`. Copie o conteúdo de `assets\` do APK para
   `apk\assets\` e o de `assets\` do OBB para `obbx\assets\`.
3. **Abra o `sims3port.exe`.** Pronto. Bem-vindo de volta a Sunset Valley. 🌅

### Controles

| Tecla / ação | O que faz |
|---|---|
| Clique do mouse | Toque na tela |
| Clicar e arrastar | Deslizar: girar o Sim, rolar listas, mover a câmera |
| `Esc` | Botão **Voltar** do celular |
| `F11` ou `Alt+Enter` | Alterna janela / tela cheia |
| `F3` | Painel de desempenho |
| `F10` | Abre a tela de configurações do port |

Também dá para abrir as configurações pela **engrenagem** no topo da tela, no centro. Para não atrapalhar o
jogo, ela fica escondida e só aparece quando você deixa o mouse parado em cima dela por um instante. Se
preferir que ela nunca apareça, desligue "Engrenagem no topo" na própria tela (o `F10` continua
funcionando).

A janela pode ser redimensionada à vontade: a imagem acompanha e mantém a proporção, com faixas pretas
quando preciso.

---

## ⚙️ Deixando do seu jeito (`sims3port.ini`)

O jeito mais fácil é a **tela de configurações** (`F10`). Ela foi desenhada no estilo dos menus do jogo e
grava tudo no `sims3port.ini` para você. Tela cheia, limite de FPS e a engrenagem mudam na hora. O resto
vale quando você abrir o jogo de novo, e a tela avisa quando é o caso. Opções que não combinam entre si
aparecem apagadas, com o motivo ao lado: o FSR, por exemplo, pede o renderizador Vulkan.

Se preferir editar à mão: o `sims3port.ini` fica ao lado do executável e já vem com todas as opções comentadas. **Tire o `;` da
frente da linha para ativar.** Toda opção também existe na linha de comando (`sims3port.exe --help`), e a
linha de comando tem prioridade sobre o ini.

```ini
; Começar em tela cheia
fullscreen = 1

; Renderizar na resolução do monitor (o padrão é 1280x720)
size = native

; Limite de quadros: 60 (padrão, como no celular), 120, 144... ou 0 = acompanha o monitor (vsync)
fps = 0

; Anti-aliasing clássico
aa = ssaa4

; Renderizador: gl (padrão), vulkan ou d3d11
renderer = vulkan

; Só com renderer = vulkan:
fsr = 1        ; anti-aliasing temporal AMD FSR 3.1 (substitui o "aa")
antilag = 1    ; AMD Anti-Lag 2

; Loja de Penhores e carreira Criminosa abertas (veja "O mistério da Loja de Penhores")
pawnshop = 1

; Esconder a engrenagem do topo (o F10 continua abrindo as configurações)
gear = 0
```

> **Para usar `fsr = 1` com o pacote do GitHub:** as DLLs do FSR são da AMD, com licença própria (não GPL),
> e por isso não vêm no zip. Baixe o [FidelityFX SDK 2.4](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases)
> e copie `amd_fidelityfx_loader_vk.dll` e `amd_fidelityfx_upscaler_vk.dll` da pasta
> `Kits/FidelityFX/signedbin/` para a pasta do jogo. Sem elas, o jogo abre normalmente e apenas avisa no log
> que o FSR ficou desligado.

### Qual combinação eu escolho?

- **"Só quero jogar bonito":** `fps = 0`, `size = native`, `aa = ssaa4`. Imagem lisinha, inclusive em cabelo
  e plantas, e a interface continua perfeitamente nítida (o SSAA é aplicado só no 3D).
- **"Quero brincar com tecnologia nova":** `renderer = vulkan` e `fsr = 1`. O FSR é um anti-aliasing
  temporal: usa os quadros anteriores e vetores de movimento para alisar as bordas sem custar quase nada.
- **"Meu PC é modesto":** deixe tudo no padrão. O jogo roda a 60 FPS como no celular, só que mais estável.

### Os modos de anti-aliasing, explicados

| Modo | O que suaviza | Observações |
|---|---|---|
| `off` | nada | o visual original |
| `msaa2` / `msaa4` / `msaa8` | bordas de objetos e paredes | recortes alfa (plantas, grades) ganham *alpha-to-coverage* |
| `ssaa2` / `ssaa4` | **tudo**: bordas, cabelo, folhagem, texturas finas | renderiza o 3D com 2× ou 4× mais pixels e reduz; a UI fica na resolução normal |
| `fsr = 1` | bordas e serrilhado temporal | precisa de `renderer = vulkan`; usa o FSR 3.1 da AMD em modo NativeAA |

Numa RX 9070 XT em 1440p **nenhum** desses modos custou FPS mensurável: este jogo é limitado pela CPU,
e a GPU passa a maior parte do tempo esperando.

---

## 📊 Números de verdade

Tudo abaixo foi medido com as ferramentas do próprio repositório (`tools/bench_scenes.py`, mediana de
uma janela de 15 segundos), num **Ryzen 7 9800X3D + Radeon RX 9070 XT**, monitor 1440p a 180 Hz.

### Renderizador: OpenGL × Vulkan

| Cena | GL sem vsync | Vulkan sem vsync | Vulkan com vsync | p99 (GL → Vulkan) |
|---|---|---|---|---|
| Create-a-Sim | 229 FPS | 226 FPS | 182 FPS | 5,96 → 5,61 ms |
| Casa (lote cheio) | 193 FPS | **213 FPS** | 177–180 FPS | 6,33 → 5,76 ms |
| Mapa da cidade | 572 FPS | 506 FPS | 186 FPS | 3,73 → 3,15 ms |

- A imagem do Vulkan é praticamente idêntica à do GL: diferença média de **0,05 níveis de cor** (em 255).
- O tempo gasto em chamadas gráficas fica entre 0,15 e 0,33 ms por quadro. O resto é o jogo pensando.

### Por que a CPU manda aqui

O jogo foi escrito para um processador ARM de celular. No PC, cada instrução ARM é traduzida para x86-64
em tempo real pelo [dynarmic](https://github.com/azahar-emu/dynarmic), o mesmo JIT usado em emuladores
de console, e as chamadas ao Marmalade viram código nativo do Windows. Quase todo o tempo de cada quadro
é o jogo executando; as chamadas gráficas custam menos de meio milissegundo.

---

## 🔬 Como funciona por dentro

Para quem gosta de abrir o capô:

```
 ┌──────────────────────────┐
 │  The Sims 3.s3e (ARM)    │  o binário original do jogo, nunca modificado no disco
 └────────────┬─────────────┘
              │ loader XE3U: descompacta (LZMA), aplica relocações, resolve 334 imports
              ▼
 ┌──────────────────────────┐
 │  CPU ARM emulada         │  dynarmic (JIT ARM→x64, padrão) ou Unicorn (--interp, referência)
 │  memória do jogo         │  fastmem: o endereço do jogo é um ponteiro do PC
 └────────────┬─────────────┘
              │ cada import do Marmalade é um SVC → função C++ do port (HLE)
              ▼
 ┌──────────────────────────────────────────────────────────────────────┐
 │  HLE do Marmalade: s3eDevice, s3eFile (DTRZ/.dz), s3eAudio (MP3),    │
 │  s3eSound, s3ePointer, s3eKeyboard, s3eTimer, s3eThread, EGL, GLES 2 │
 └────────────┬─────────────────────────────────────────────────────────┘
              ▼
 ┌──────────────────────────┐   ┌───────────────────────────────────────┐
 │  SDL2: janela, input,    │   │  GLES do driver  ─ ou ─  ANGLE         │
 │  áudio, tela cheia       │   │  (Vulkan / D3D11) + FSR + Anti-Lag 2  │
 └──────────────────────────┘   └───────────────────────────────────────┘
```

Algumas peças que deram trabalho (e orgulho):

- **Loader XE3U próprio.** O formato `.s3e` foi entendido a partir do próprio binário e do runtime do
  Marmalade, com cada campo documentado em [`docs/s3e-format.md`](docs/s3e-format.md). O mesmo vale para
  os pacotes de recursos `.dz` em [`docs/dz-format.md`](docs/dz-format.md).
- **Dois motores de CPU.** O dynarmic é o padrão, pela velocidade. O Unicorn fica como referência de
  exatidão, e há um teste diferencial (`S3E_DIFF`) que roda os dois lado a lado e aponta a primeira
  instrução em que discordam.
- **Ponto flutuante de verdade.** O binário foi compilado para ARM sem FPU, então cada conta com `float`
  passava por rotinas de software do próprio jogo. O port troca essas rotinas por float nativo do PC,
  validado contra as originais sem nenhuma divergência.
- **Superfície virtual.** O jogo acredita que desenha numa tela de 1280×720 de celular. Na verdade desenha
  num framebuffer do port, que é escalado, suavizado e apresentado na janela, do tamanho que ela tiver.
- **Base de conhecimento** em [`docs/kb/`](docs/kb/): cada API do Marmalade usada pelo jogo, com o que se
  sabe sobre ela e de onde veio cada informação.

### 🩹 Correções no jogo para alto FPS

Rodar a 180 FPS um jogo pensado para 30 revela bugs que ninguém tinha visto. Cada correção é um *patch*
em memória, aplicado só depois de conferir que as instruções originais estão exatamente onde deveriam
(`src/hle/game_patches.cpp`):

- **Fade de tela que travava acima de ~140 FPS.** O jogo avançava o fade com
  `tempo_do_quadro / 8` em número inteiro. Com quadros de menos de 8 ms, isso dava **zero** e o fade nunca
  terminava. A primeira correção ingênua fazia a tela piscar colorida, porque o valor do fade é uma cor RGB
  inteira e passos fracionários "vazavam" de um canal para o outro. A versão final acumula o tempo que
  sobra entre quadros e só avança em passos inteiros. Resultado: zero quadros tingidos a 60, 120 e 180 FPS.
- **Contador de dinheiro do HUD preso à taxa de quadros.** A animação dos números andava no mínimo 1 unidade
  *por quadro*. A 180 FPS, um gasto pequeno subia três vezes mais rápido que a 60. Agora o passo mínimo é
  por tempo: a animação dura os mesmos 167 ms em qualquer FPS.
- **Varredura geral.** Procurei no binário outros padrões de "tempo inteiro dividido" e contadores por
  quadro, e testei a 60, 144 e 180 FPS. Nenhum outro foi encontrado.

### 🔑 O mistério da Loja de Penhores

Muita gente que jogou no celular lembra da Pawn Shop sempre com a plaquinha *"Pawn Shop - closed until
further notice."*, e de nunca ter conseguido abrir, nem depois de completar "todos" os objetivos. O port
permitiu ir atrás da resposta no próprio código do jogo:

- A loja e a **carreira Criminosa** dependem de um único byte no save. A porta da loja consulta esse byte
  e, se ele estiver zerado, mostra o "Store Closed".
- O jogo só liga esse byte quando o número de objetivos concluídos é igual ao total de objetivos do jogo:
  **73**. Nessa conta entram os 55 objetivos gerais **e os 18 objetivos de persona das seis personas**, não
  só os da persona do seu Sim. É por isso que quem fez tudo o que o próprio Sim podia fazer continuou com a
  loja fechada.
- A opção `pawnshop = 1` (ou "Loja de Penhores aberta" na tela `F10`) faz a pergunta "a loja está
  aberta?" responder sempre que sim. Aí aparecem a oferta de emprego da carreira Criminosa (o primeiro
  cargo é "Thug", com a chefe Nina) e os itens da loja, como o carro vermelho. O byte do save não é
  alterado: desligando a opção, o jogo volta a se comportar exatamente como o original.

O passo a passo da investigação, com cada endereço, está no [`NOTES.md`](NOTES.md).

---

## 🌋 Vulkan, FSR e Anti-Lag: a fase mais recente

O renderizador opcional usa o **[ANGLE](https://chromium.googlesource.com/angle/angle)**, a mesma camada
que o Chrome usa para rodar OpenGL ES sobre Vulkan e Direct3D. O ANGLE é compilado da fonte oficial,
num commit fixo, por um script reproduzível (`tools/build_angle.ps1`).

Sobre ele, o port integra o **AMD FidelityFX SDK 2.4**:

- **Vetores de movimento sintetizados.** O jogo nunca soube o que é um *motion vector*. O port reescreve
  cada shader do jogo de GLSL ES 1.00 para 3.00 e ganha uma segunda saída de cor. Para cada objeto
  desenhado, guarda a matriz de projeção do quadro anterior e calcula de onde cada pixel veio. 99% dos
  objetos são reconhecidos de um quadro para o outro.
- **Jitter de subpixel** aplicado só na cena 3D. A interface nunca treme.
- **FSR rodando dentro do dispositivo Vulkan do ANGLE.** Cor, profundidade e vetores são texturas do jogo
  exportadas como imagens Vulkan. O FSR grava seus comandos na mesma fila do ANGLE, no instante exato entre
  o fim da cena 3D e o começo da interface. A UI é desenhada depois, nítida e sem jitter.
- **FSR 3.1 por padrão.** O FSR 4 (com aprendizado de máquina, exclusivo das RX 9000) também funciona
  (`S3E_FSR_VERSION=4`), mas soma cerca de 500 MB de memória para um ganho pequeno numa imagem 720p.
- **Anti-Lag 2** ligado no dispositivo do ANGLE com um patch de 8 linhas aplicado pelo script de build.

O **Frame Generation** do FSR foi estudado e conscientemente deixado de fora, por dois motivos. Ele exige
substituir o *swapchain*, que aqui pertence ao ANGLE. E o jogo já roda no limite do monitor, então
quadros extras não teriam onde aparecer. Se um dia fizer falta, o **AFMF 2** do driver da AMD cobre esse
caso sem tocar em nada.

---

## 🛠️ Compilando do código-fonte

Para quem quer mexer no código. Para jogar, o pacote pronto da aba Releases basta.

**Requisitos:** Visual Studio 2022 Build Tools (C++ e Windows SDK), CMake, Ninja e o vcpkg que vem com o
VS (o `build_env.cmd` já aponta para ele), Git e Python 3.

```bat
:: 1. dependências (SDL2, Unicorn, liblzma, zlib, minimp3, boost) via vcpkg
deps.cmd

:: 2. o JIT dynarmic, num commit fixo (Git Bash ou WSL)
sh tools/fetch_dynarmic.sh

:: 3. compilar → build\RelWithDebInfo\sims3port.exe
build.cmd
```

**Opcional: Vulkan, FSR e Anti-Lag**

```powershell
# ANGLE com Vulkan + D3D11, da fonte oficial (baixa alguns GB; a primeira vez demora)
pwsh tools\build_angle.ps1

# FidelityFX SDK 2.4 (cabeçalhos + DLLs assinadas da AMD), fora do git
git clone --depth 1 --branch v2.4.0 https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK refs\fidelityfx-sdk-2.4

build.cmd
```

Sem o SDK da AMD o port compila normalmente, e `--fsr` apenas avisa que não está disponível.

**Pacote de distribuição:** `pwsh tools\package_release.ps1` monta `dist\Sims3Port-<versão>\` e o `.zip`,
com o executável, as DLLs, o runtime do Visual C++, as licenças e o `source.zip` do commit exato, como a
GPL pede.

### Ferramentas de teste incluídas

| Ferramenta | Para que serve |
|---|---|
| `tools/bench_scenes.py` | benchmark automatizado de três cenas pesadas, com e sem vsync |
| `tools/stutter_check.py` | procura engasgos acima de 33 ms e mede a memória |
| `tools/aa_compare.py` | compara os modos de anti-aliasing em desempenho e imagem |
| `tools/fade_tint_test.py` | caça quadros com o fade colorido (o bug do fade) |
| `tools/transition_test.py` | mede se as transições de tela duram o mesmo em qualquer FPS |
| `tools/hud_counter_test.py` | confere a velocidade do contador de dinheiro |
| `tools/framelock_scan.py` | procura lógica presa à taxa de quadros |
| `tools/s3e_dump.py`, `tools/dz_extract.py` | inspecionam o binário e os pacotes de recursos |

Para pesquisar o jogo em execução, o emulador tem algumas variáveis de ambiente. `S3E_WATCH_TEXT="texto"`
procura um texto na memória e avisa quem o lê. `S3E_WATCH_BT=1` mostra junto a cadeia de chamadas.
`S3E_PROBE=4a011894,...` registra cada vez que o jogo passa por um endereço do código, com os
registradores. Foram essas ferramentas que acharam a condição da Loja de Penhores.

O diário completo do projeto, com cada decisão, endereço, medição e beco sem saída, está em
[`NOTES.md`](NOTES.md).

---

## 🙏 Créditos e agradecimentos

Este port não teria saído sem o trabalho de muita gente que veio antes:

- **[OlhaGatito/The-Sims-3-Android-port](https://github.com/OlhaGatito/The-Sims-3-Android-port)** (MIT):
  loader nativo deste mesmo jogo para handhelds Linux ARM. Foi a principal fonte de conhecimento sobre o
  que o The Sims 3 espera do Marmalade.
- **[LeithSilver/mgsm](https://github.com/LeithSilver/mgsm)** (GPL-2.0+): port de *Metal Gear Solid
  Mobile*, outro jogo Marmalade, para PC. A arquitetura deste projeto (CPU emulada, trampolins por SVC,
  loader XE3U) segue o caminho que ele abriu.
- **[knot126/Marmalade-Modding](https://github.com/knot126/Marmalade-Modding)**, **S3ELoader** e
  **[resident-evil-degeneration-arm64](https://github.com/yogiags56/resident-evil-degeneration-arm64)**:
  documentação de formatos e ferramentas.
- **[dynarmic](https://github.com/azahar-emu/dynarmic)** (0BSD), **[Unicorn](https://www.unicorn-engine.org/)**
  (GPL-2.0), **[SDL2](https://www.libsdl.org/)** (zlib), **[minimp3](https://github.com/lieff/minimp3)**
  (CC0), **liblzma** e **zlib**.
- **[ANGLE](https://chromium.googlesource.com/angle/angle)** (BSD-3) e o **Vulkan Loader** da Khronos
  (Apache-2.0).
- **[AMD FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK)**: cabeçalhos da API
  usados na compilação. As DLLs assinadas da AMD têm licença própria de redistribuição binária e não fazem
  parte deste repositório.

As licenças completas de cada componente vão na pasta `licenses\` do pacote.

## 📜 Licença

O Sims3Port é **software livre** sob a **GNU GPL versão 2 ou posterior** (veja [`COPYING`](COPYING)). A
licença vem do Unicorn, ao qual o port se liga. Você pode estudar, modificar e redistribuir à vontade,
mantendo a mesma liberdade para quem receber.

*The Sims*, *The Sims 3* e todos os elementos do jogo pertencem à **Electronic Arts**. Este projeto não é
afiliado, endossado ou patrocinado pela EA e **não distribui nenhum arquivo do jogo**. Para jogar, use a
sua cópia legítima.

<div align="center">

---

*Feito com paciência, muito café e mais horas olhando assembly ARM do que seria saudável.*

**Sul sul!** 💎

</div>
