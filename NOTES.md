# Sims 3 (Android / Marmalade) -> Windows x64 native port — NOTES

## Status
- [x] Fase 0 — setup/extração
- [x] Fase 0.5 — referências (docs/references.md)
- [x] Fase 1 — formato .s3e (docs/s3e-format.md, tools/s3e_dump.py)
- [x] Fase 2 — inventário de API (docs/api-inventory.md, src/generated/imports.inc)
- [x] Fase 3 — loader + CPU (src/, build.cmd)
- [x] Fase 4 — HLE até primeira tela (splash EA/Sims + tela de idioma renderizando, toque funciona)
- [x] Fase 5 — input/áudio/save (smoke test completo: criar Sim, jogar, salvar, carregar)
- [ ] Fase 6 — polimento: QoL, pacote de release e sessão longa feitos; falta o teste manual do usuário

## Arquivos do jogo (não versionados)
Pasta do projeto: `C:\Users\luis1\sims3port` (sem hífen).

| arquivo | tamanho | sha256 |
|---|---|---|
| sims3.apk | 2494273 | 55838a6652a3771d1b12ea244eb8f4a6d2f514f6d76db1b2c8bf3d55278d2f66 |
| obb/main.1006011.com.eamobile.sims3_row_qwf.obb | 104470809 | 371166624b179611c50f6e770e5f929e75832ccf116a9e619a52e3599a82056d |
| apk/assets/The Sims 3.s3e | 712278 | f47e38c778718957beddd08c8ff5b483fe1e8b18ac317a4ebf3f64ac0b3830ac |
| apk/lib/armeabi/libs3e_android.so | 1201688 | e7feeeb29584696695c51bc2eadb13ec8ad1d040818df1d2d18250a9353646c0 |
| obbx/assets/HighRes/res.dz | 33202072 | e35f8c32c6578de59f2446f53531a7f7b52951183dc263da0e39d7480e539230 |
| obbx/assets/LowRes/res.dz | 32364220 | 4706931fce04828f17bad5f123a88bf44063a3aaaddac76e1b07108bd5c842be |
| apk/assets/app.icf | 1228 | 39af202d5f9a17048960b16911156861bcaf4855fe51221a0cd227e92b2a72f6 |
| apk/assets/s3e.icf | 3743 | d16ef2dc8d38f2db5d4de0555f1837161b0ad89055e96446bb158c379fbcd73c |

OBB extraído (`obbx/assets/`): `HighRes/res.dz`, `LowRes/res.dz`, `HighRes|LowRes/images/splash_{ea,sims}.png`,
`audio/*.mp3` (músicas BGM em MP3 soltas — fora do .dz).

APK assets: `The Sims 3.s3e`, `app.icf`, `s3e.icf`, `licenseserver/*.txt`, `mbizglobal_info.dat`,
`mo_lang_global.dat`, `softkey`, `splash_ea*.jpg`.

## Descobertas iniciais
- `The Sims 3.s3e` é **LZMA** (cabeçalho LZMA-alone de 13 bytes: props=0x5d, dict=0x10000,
  size=0x1F0CD0 = 2034896). `lzma.FORMAT_ALONE` do Python rejeita; decodificar como RAW LZMA1
  (lc=3,lp=0,pb=2) a partir do offset 13 funciona e termina com EOF exato.
- Descomprimido começa com magic `XE3U`; logo após o header (0x54) há uma tabela de strings com
  nomes de imports (`s3eMallocBase`, `glBindFramebuffer`, ...) → imports **por nome**.
- `res.dz` começa com magic `DTRZ` seguido de uma lista de nomes de arquivos
  (`anim2d.bin`, `anim3d.bin`, `animdata.bin`, `color.bin`, `image.bin`, ...) → formato derbh.
- `s3e.icf` menciona WIN10/WS81/TVOS → Marmalade 7.x/8.x (tardio). `app.icf`: `SysGlesVersion=2`
  (GLES 2), `DispFixRot=FixedLandscape`, `MemSize0=70000000`.
- Músicas são MP3 soltos no OBB (provavelmente via s3eAudioPlay).

## Ferramentas
- Python 3.12 (capstone 5.0.9, unicorn 2.1.4, lief, pyelftools)
- VS 2022 Build Tools 17.14: MSVC 14.44, clang-cl, CMake, Ninja, vcpkg embutido
  (`C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\vcpkg`)
- JDK 8/21/25 disponíveis (para Ghidra headless se necessário)

## Decisão pós-pesquisa (Fase 0.5)
Achados que mudam o plano (detalhes em docs/references.md):
1. **OlhaGatito/The-Sims-3-Android-port** (MIT): loader + HLE S3E em C para ESTE jogo, rodando ARM
   nativo em Linux ARMv7 (afirma jogável). Não serve como base de fork para x64 (exige CPU ARM e
   assume ponteiro guest == host, imports chamados com ABI softfp), mas é a melhor fonte de verdade
   sobre *quais* imports/valores/quirks o Sims 3 precisa.
2. **LeithSilver/mgsm** (GPL-2.0+): port Windows de um jogo S3E/XE3U (MGS Mobile, N-Gage) usando
   Unicorn, com interface Cpu, trampolins `SVC #idx; BX LR` por import, heap guest, camada GLES.
   Arquitetura que queremos, mas S3E antigo e código muito específico do MGS.

**Decisão:** não fazer fork de nenhum dos dois. Projeto novo com a arquitetura do mgsm (reaproveitando
`cpu.h`/`cpu_unicorn.cpp` com atribuição) + HLE do loader Sims3 portado para memória emulada.
Licença GPL-2.0-or-later (Unicorn é GPLv2). Toda afirmação de formato ainda será verificada contra
`libs3e_android.so` (Fase 1) — as referências discordam entre si sobre os blocos de fixup.

## Fase 1 — resultados (detalhes em docs/s3e-format.md)
- Loader do runtime: so:0x13818 (Ghidra FUN_00023818); handler tipos 2/4: so:0x12c50.
- XE3U v4.40.0, base **0x4A000000**, entry = base+0, texto 0x4A000000–0x4A1DC000,
  dados –0x4A1E6EA8, bss –0x4A202EA8 (code_mem_size 0x202EA8).
- 334 imports, todos via slots absolutos (tipo 4, 342 slots); 8204 relocs internas; sem assinatura.
- Imports: 227 gl*, 13 egl*, 94 s3e*. Nenhum import de libc (CRT próprio do jogo).
- ABI: ARM, soft-float AAPCS.
- Ghidra 12.1.4 headless funciona com JDK 21 (`tools/ghidra_decomp.sh`); REA não decompila ELF no Windows.

## Fase 2 — resultados
- `tools/gen_api.py` gera docs/api-inventory.md e src/generated/imports.inc (tabela X-macro
  `IMPORT(name, ret, args, module)`) a partir do .s3e + headers Khronos (refs/khronos: gl32.h, gl.h,
  egl.h baixados do KhronosGroup) + tabela S3E própria.
- Módulos: GL ES2/3=163, GL ES1=64 (IwGL importa ambos; app.icf pede SysGlesVersion=2), EGL=19,
  File=14, Device=11, Memory=7, Audio=7, Debug=7, Sound=6, Surface=6, Accelerometer=6, Pointer=5,
  Timer=4, Compression=4, GL(s3eGL*)=4, Keyboard=3, Config=2, Ext=1, Socket=1.
- ABI soft-float: floats chegam como bits em r0–r3/pilha; 64 bits em pares alinhados.

## Fase 3 — resultados
Build: `deps.cmd` (vcpkg manifest: unicorn 2.1.4, sdl2 2.32, liblzma, minimp3 → build/vcpkg_installed),
`build.cmd [Debug|RelWithDebInfo]` → `build/<cfg>/sims3port.exe`. Rodar de `run/`:
`..uild\RelWithDebInfo\sims3port.exe --game .. --stats [--log trace]` (log também em run/sims3port.log).

Arquitetura (src/):
- `emu.*`: Unicorn ARM (modelo Cortex-A15), espaço guest de 1,5 GB reservado no host com
  `uc_mem_map_ptr` → ponteiro guest→host = `base + addr` (HLE e GL usam ponteiros diretos).
  Heap guest first-fit próprio. Imports = trampolins `SVC #idx; BX LR`; hook UC_HOOK_INTR decodifica
  args AAPCS soft-float a partir de `src/generated/imports.inc` e chama `HLE(nome)`; sem HLE → stub
  que loga nome+args e retorna 0. `CallGuest` = host→guest (aninhado, salva/restaura contexto).
- `loader.*`: LZMA-alone (liblzma raw) + XE3U parse + relocs tipos 1–4.
- `hle/*.cpp`: módulos HLE registrados por nome com a macro `HLE(fn)`.

Mapa de memória guest: scratch 0x00010000 (1 MB, strings internadas), pilha 0x01000000–0x01800000,
heap 0x10000000–0x30000000, trampolins 0x49F00000 (+ return trap 0x49F0FFF0), imagem 0x4A000000.

Primeira execução: `_IwMain` → s3eExtGetHash (precisa retornar S3E_RESULT_ERROR=1, não 0) →
s3eMemorySetUserMemMgr (alloc=0x4a187ecc realloc=0x4a187f04 free=0x4a187ee8; s3eMallocBase passa
a chamar o alocador do jogo via CallGuest — 41 alocações OK) → s3eConfigGetString("derbh","autoload")
→ s3eFileCheckExists → s3eDeviceGetString(0x24) retorna NULL e o jogo crasha (lr 0x4a185ca0).
Lição: stubs genéricos retornando 0 = S3E_RESULT_SUCCESS para funções s3eResult.

## Resultados da Fase 4

- HLE: config (ICF), device/timer, file (ram:// -> %APPDATA%\Sims3Port, res.dz montado em memória,
  docs/dz-format.md), s3eCompressionDecomp (zlib/gzip/deflate/LZMA; alg 2 = zlib), janela SDL2 +
  contexto GLES nativo (AMD: "OpenGL ES 3.2" via WGL_EXT_create_context_es2_profile; ANGLE não foi
  necessário), 156 wrappers GL gerados (tools/gen_gl.py) + manuais (ShaderSource, VertexAttribPointer,
  DrawElements, GetString com lista de extensões filtrada).
- Extensão s3eThread (hash 0xcc0b4a28, 20 slots) é obrigatória: sem ela todo pthread_mutex_lock do jogo
  falha -> __concurrence_lock_error -> abort. Mapeamento dos slots: src/hle/ext_thread.cpp.
- eglGetProcAddress devolve só imports do próprio .s3e (fallback OES/EXT -> core). O IwGL chama
  ponteiros de extensão sem checar NULL (crash com glDebugMessageCallbackKHR) -> extensões filtradas.
- Callbacks de ponteiro entregues em s3eDeviceYield. Ferramentas de teste: --autotap T1,T2 (toque no
  centro + capturas tap<T>_before/after.bmp), S3E_SHOT=frames, S3E_RUN_MS=ms (watchdog),
  S3E_CALLERS=1 (histograma import+lr no --stats).
- 30 s com --autotap 3000,6000,10000,15000: splash EA -> splash Sims -> tela "Language"; sons de UI
  (s3eSound*) e s3eAudioPlay(bgm_loading_1/bgm_menu_1.mp3) chamados (ainda stubs).
- s3eThread.GetCurrent (665k chamadas/30 s, um único lr 0x4a188fe4) bate com malloc+free+realloc
  (~627k) -> é o lock do alocador, não spin-wait (inferido pelas contagens). Nenhuma chamada aos
  slots 0-2 (criação de thread).
- Armadilha: `cmd //c build.cmd` a partir do bash NÃO acha o script (build fica velho em silêncio);
  usar PowerShell: `cmd /c C:\Users\luis1\sims3port\build.cmd`.

## Próximo passo
(atualizado 2026-12-03) Ordem pedida pelo usuário:
1. Teste manual do usuário: caixa "Name Your Sim" digitada à mão (só testada via S3E_OSREADSTRING).
2. Sessão longa (feito): ver "Sessão longa", com a lista de stubs atingidos.
3. QoL (feito): ver "Qualidade de vida".
4. Pacote de release (feito): ver "Empacotamento".
Recompilador estático: opcional, último item do arquivo.

## Divergências HLE × docs/kb (regra: consultar docs/kb/api antes de mexer em HLE)

- `s3eDeviceGetInt(S3E_DEVICE_OS)`: devolvemos 18. O header oficial (dump do s3eGooglePlayGames)
  diz `S3E_OS_ID_ANDROID = 19`; mantemos 18 porque é o valor do próprio libs3e_android.so do jogo
  (e do boz-vita). Reavaliar se algo depender disso.
- `s3eSurfaceGetInt` 4/5 = DEVICE_WIDTH/HEIGHT (kb/api/s3eSurface.md). Antes devolvíamos 0 — corrigido.
- Callbacks de ponteiro (BUTTON=0, MOTION=1) agora são entregues dentro de `s3eDeviceYield`/
  `YieldUntilEvent` (kb/blocker-splash.md H1). Teclado/Device/Surface ainda não disparam.
- `s3eThread.GetCurrent` ~350×/frame = lock do alocador (ver Resultados da Fase 4); kb H3 descartada.

## Cores lavadas (corrigido)
O driver AMD (contexto ES via WGL) entrega backbuffer sRGB com GL_FRAMEBUFFER_SRGB (0x8DB9) ligado por
padrão: as cores sRGB do jogo eram re-codificadas (medido: 164->210, 79->151, 36->105 = encode
linear->sRGB). Correção em egl_gl.cpp: SDL_GL_FRAMEBUFFER_SRGB_CAPABLE=0 + glDisable(0x8DB9) após criar
o contexto. Verificado: captura == PNG original pixel a pixel.

## --autotap com coordenadas
`--autotap=T[@X,Y];...` (coordenadas da surface, padrão = centro). Em 1280x720: "English" na tela de idioma
≈ (640,272) (o centro (640,360) é "Français"); "ACCEPT" nos termos EA ≈ (960,605). A tela de idioma só
aparece se %APPDATA%\Sims3Port\sim3set não existir (apagar para testar). Sequência observada com sim3set
presente: splash -> loading ("Planting trees.") -> termos EA com a cidade 3D ao fundo.

## Fase 5 — teclado
- s3eKey: valores oficiais (doxygen Marmalade em refs/raw, docs/kb/api/s3eKeyboard.md): Back=126,
  Menu=127, AbsOk=208, AbsBSK=210, Esc=1, Enter=4, setas 9-12, 0-9=13.., A-Z=23.. Estados: DOWN=1,
  PRESSED=2, RELEASED=4.
- O jogo importa só s3eKeyboardGetState/SetInt/Register (sem s3eKeyboardUpdate): estados e bordas
  avançam a cada s3eDeviceYield, e callbacks KEY_EVENT (s3eKeyboardEvent {m_Key, m_Pressed}) são
  entregues ali. Mapeamento: Esc -> Back (+AbsBSK), Enter -> Enter (+AbsOk), F1 -> Menu, letras,
  dígitos, setas, espaço, tab, backspace.
- Teste: `--autotap=T@back` pressiona Esc. Verificado: Back sai da tela de idioma e o jogo segue para o
  carregamento. Cuidado: os tempos das telas variam entre execuções (o idioma apareceu ~10 s numa e
  >20 s noutra) -> toques por tempo podem cair na tela errada.
- `--save DIR` separa saves; instância manual do usuário roda de run_manual/ (cópia do exe, para não
  travar o build).

## Fase 5 — licença, áudio, escurecimento
- Licença: o APK pede com.android.vending.CHECK_LICENSE (LVL), mas a checagem fica no loader Java do
  Android, que o port substitui; o .s3e não tem código/strings de licença nem ads (verificado no binário).
  Nada a neutralizar. Extensões pedidas e negadas: s3eAndroidJNI (0xa3eccaf2), s3eVFS (0x17f48c9f) ->
  ASSERT ignorado, o jogo segue. (kb: docs/kb/boot-license-softkey.md)
- Áudio (src/hle/audio.cpp, valores oficiais em docs/kb/api/s3eSound.md / s3eAudio.md): um device SDL
  44,1 kHz estéreo; 16 canais PCM 16-bit reamostrados da RATE de cada canal (o jogo usa 11025);
  repeat 0 = infinito; loopfrom = 1ª palavra da pilha. Música: MP3 decodificado com minimp3 numa thread
  (STATUS = PLAYING durante a decodificação), repeat 0 = infinito / 1 = uma vez. Sem callbacks (o jogo
  não importa ChannelRegister/AudioRegister). Verificado por log; não ouvido.
- Divergência KB: o agente cita uma página de 2012 com AbsGameA..AbsBSK = 130..140 implícitos; a cópia
  do doxygen em refs/raw tem valores EXPLÍCITOS 200..210 -> mantidos 200..210.
- Escurecimento ao mover a janela (relato do usuário): stall simulado de 3 s (`--autotap=T@stall`) NÃO
  reproduz (salto de tempo descartado). Hipótese aplicada: movimento do mouse sem botão chegava ao jogo
  como MOTION de toque (touch não tem hover). Agora MOTION só com o botão esquerdo pressionado.
  Aguardando confirmação do usuário.

## Overlay de performance (F3) e som mudo
- src/overlay.cpp: desenhado no framebuffer padrão antes do swap, com programa/VAO/textura próprios;
  salva e restaura todo o estado GL que toca (IwGL guarda cache de estado). Mostra FPS, tempo de frame
  (média/máx), divisão de tempo ARM / GL / HLE / WAIT (WAIT = eglSwapBuffers + s3eDeviceYield*),
  chamadas HLE e draws por frame. Medida no menu: 174 FPS, ARM 40%, GL 1%, HLE 0%, WAIT 59%,
  413 chamadas HLE e 37 draws por frame -> Unicorn não é gargalo no menu.
- `S3E_SHOT_OVERLAY=1` inclui o overlay nas capturas (padrão: capturas sem overlay).
- Som mudo na instância manual: o jogo inicializa o volume da música (em %, setter 0x4a077bb0 /
  getter 0x4a077bd0: pct = s3eAudioGetInt(VOLUME)*100/256) a partir do volume do aparelho no 1º boot e
  grava no sim3set. O save run_manual/saves foi criado quando s3eAudioGetInt era stub (0) -> música 0%.
  Save novo com o build atual: volume 256, efeitos com pico > 0. Saves antigos de teste têm música 0%.

## Fase 5: pausa/retomada e resize
- Janela redimensionável. O jogo renderiza num FBO offscreen (1280x720, RGBA8 + D24S8) que faz o papel
  do framebuffer 0 (glBindFramebuffer(0) -> FBO, glGetIntegerv(FRAMEBUFFER_BINDING) devolve 0 de volta).
  A cada swap o FBO é escalado na janela com letterbox (glBlitFramebuffer); o mouse é mapeado pelo
  mesmo retângulo. Testado: `--autotap=22000@resize1600x900;27000@resize900x700` (barras corretas).
- S3E_SURFACE_SCREENSIZE: medido, o jogo registra o callback mas ignora (continua desenhando em
  1280x720 com viewport fixo). Por isso a superfície mantém o tamanho inicial (--size) e não disparamos.
- Minimizar -> S3E_DEVICE_PAUSE (0) + áudio pausado; restaurar -> UNPAUSE (1). Entregues pelo
  s3eDeviceYield (fila HostDeliverSystem), que dorme enquanto minimizado. Ainda não testado com o jogo.

## Load lento / escurecimento (bug do Luis) e float por software
- Load lento e "tela escurecendo" são o mesmo fenômeno: depois de New Game o jogo faz fade-out
  enquanto carrega; com o loop parado (arrastar janela) o fade salta. Baseline (Unicorn puro):
  New Game -> Create-a-Sim ~80 s a 180 FPS (ARM 93%); Create-a-Sim ~40 FPS.
- S3E_PROFILE=<arquivo> (profiler de blocos, UC_HOOK_BLOCK): 65% do tempo do load em libgcc soft-float
  (__aeabi_fmul 0x4a1b2364 34%, __aeabi_fadd 0x4a1b2120 30.5%). O jogo é armeabi sem FPU; todo código
  executado é ARM (0 blocos Thumb). Função quente seguinte: FUN_4a103ed4 (7%, 59 fmul + 43 fadd).
- Entradas libgcc identificadas (disassembly, build/sims3_image.bin): frsub 0x4a1b2114, fsub 211c,
  fadd 2120, fmul 2364, fdiv 24fc, gtsf2 265c, ltsf2 2664, cmpsf2 266c, cfrcmple 26d0, cfcmple 26e0,
  fcmpeq 26f4, fcmplt 2708, fcmple 271c, fcmpge 2730, fcmpgt 2744, f2iz 2758, ui2f 22b0, i2f 22b8.
- src/hle/softfloat.cpp troca essas entradas por float do host (`b thunk`). Opt-in S3E_SOFTFLOAT_HLE=1:
  load ~80 s -> ~3 s, mas Create-a-Sim 40 -> 16 FPS (a saída do Unicorn por chamada custa mais que a
  rotina emulada). Diferencial (S3E_SOFTFLOAT_DIFF=1, motor de referência separado): 0 divergências
  bit a bit em ~90 s de load+CAS (~2 M chamadas/s comparadas). Em modo diff o jogo usa o resultado do
  guest e mesmo assim o load ficou rápido -> a diferença do load vem de ritmo/tempo, não de resultado
  numérico. A investigar (como o loader dosa o trabalho por frame).
- Crash do Unicorn 2.1.4 (tb_gen_code, escrita em página de guarda) com milhões de uc_emu_start:
  resume_all_vcpus invalida o TB do endereço `until` a cada execução -> cache enche -> crash no flush.
  Contorno no RefEngine: parar pelo SVC do trap no hook e passar um `until` nunca atingido.
  CallGuest do motor principal ainda usa `until` (baixa frequência; revisar antes do modo híbrido).
- Ferramentas novas: crash handler (src/crash.cpp: exceção, stack do host com símbolos, estado do guest),
  overlay completo (F3 cicla completo/compacto/off; FPS/min/max/p99, gráfico de frame time, ARM/GL/
  FLOAT/FILE/HLE/WAIT, saídas do Unicorn/s, draws e chamadas GL por frame, CPU do processo, RAM, top 4
  chamadas do host), S3E_PERF_LOG=arquivo.csv (mesmos dados a cada 0,5 s), S3E_TCG_MB, --interp.
- Recompilador: tools/recomp/arm2cpp.py + src/recomp/recomp.h (rascunho, ainda fora do build);
  build/functions.txt exportado do Ghidra (tools/ghidra/ExportFunctions.java, 5005 funções, todas ARM).
- Multinúcleo: o jogo nunca cria threads (s3eThread create recusado e nunca chamado); a lógica é
  single-thread por natureza. Áudio/MP3 já rodam em outras threads; GL é ~1% do tempo.

## Load lento: RESOLVIDO (limite de 60 FPS)
- Overlay/CSV com contadores do laço mostraram que, no modo original, depois de New Game o jogo não lê
  nenhum arquivo por ~80 s: o load nem começa, ele fica no fade a ~190 FPS. O tempo de fade/animação do
  jogo se comporta mal muito acima de 60 FPS (consistente com passo de tempo em ms inteiros que perde o
  resto); com menos FPS (float via HLE, ~100 FPS) o load começava em ~1,5 s — daí o "mistério".
- Fix: limite de quadros em HostSwap (S3E_FPS, padrão 60 como o vsync dos celulares; 0 = sem limite).
  Medido sem soft-float HLE: load começa ~1,5 s após o toque; Create-a-Sim 42 FPS (ARM 98%).
- Overlay colorido: painel arredondado, cores por categoria (ARM/GL/FLOAT/FILE/HLE/WAIT) com barra
  empilhada, verde/amarelo/vermelho por faixa, seções GAME LOOP / IO / GPU / AUDIO / PROC, top do host
  por tempo e por chamadas, CAP atual. CSV (S3E_PERF_LOG) com yields, sleep pedido, timers, IO etc.

## Volume fixo em 100%
- O jogo não tem opção de volume: grava o volume do aparelho (s3eAudioGetInt(VOLUME), docs/kb/api/s3eAudio.md:
  "Device volume") no sim3set e reaplica no boot com s3eAudioSetInt(VOLUME, v). Saves criados quando
  s3eAudioGetInt era stub guardaram 0 -> música muda para sempre (%APPDATA%\Sims3Port, run_manual/saves,
  run/test_saves_*: byte 8 do sim3set = 0x00000000; saves2 novo = 0x3f800000).
- Decisão do usuário: volume sempre 100%. s3eAudioSetInt(VOLUME), s3eSoundSetInt(VOLUME) e o volume por
  canal (s3eSoundChannelSetInt VOLUME) são ignorados; os Get devolvem 0x100. Verificado com save de música 0:
  "s3eAudioSetInt(0, 0)" e mixer com pico 24069.

## Backend dynarmic (S3E_CPU=dynarmic)
- tools/fetch_dynarmic.sh baixa o fork azahar-emu/dynarmic (0BSD, commit fixado) em build/deps/dynarmic;
  CMake opção S3E_DYNARMIC (ON se a árvore existir). Dependência nova: boost-icl/boost-variant (só headers).
- src/cpu_dynarmic.cpp: um Jit por nível de aninhamento (Run não é reentrante), page table compartilhada
  apontando para a arena do guest, SVC -> Emu::HandleSvc, `svc #0xffff` em kReturnTrap -> HaltExecution.
  ArchVersion v7 por padrão (mesma semântica do Unicorn Cortex-A15; S3E_DYN_ARCH=5/6 para testar).
- Medido (limite 60 FPS): menu -> New Game -> Create-a-Sim completo, imagem correta. Create-a-Sim:
  ARM 8,1 ms/quadro (dynarmic) vs 23,5 ms (Unicorn) = ~2,9x. Sem profiler de blocos nesse modo.
- Pendente: teste diferencial dynarmic x Unicorn (RefEngine), medir sem limite de FPS, gameplay longo.

## Teste diferencial dynarmic x Unicorn e acessos desalinhados
- src/dyn_diff.cpp (S3E_DIFF=<ms>, com S3E_CPU=dynarmic): após uma SVC, copia registradores + toda a memória
  guest para uma arena sombra; o dynarmic segue; na SVC seguinte do mesmo nível um Unicorn privado
  (Cortex-A15) reexecuta o mesmo trecho na sombra e compara r0-r15, NZCV e cada byte da memória.
  Entre duas SVCs o código é determinístico (tempo/entrada/arquivos só chegam por HLE).
- Resultado (menu -> New Game -> Create-a-Sim, 75 s, S3E_DIFF=300): 248 trechos, 0 divergências, 0 falhas.
- Desalinhados: o dynarmic não tem opção de rotação ARMv5 (frontend A32 sempre faz o acesso real; o
  arch_version só muda decodificação/ALUWritePC). S3E_UNALIGNED=log|v5 desvia os acessos desalinhados
  para os callbacks (detect_misaligned_access_via_page_table) e conta; "v5" aplica a semântica ARMv5.
  Censo da execução inteira: 1 único acesso — LDRH r3,[r3] (0xe1d330b0) em pc=0x4a17a9f0 lendo
  0x4a1d35a5 (achado com S3E_WATCH=4a1d35a5 no Unicorn). Bytes 0x4a1d35a4..a6 = 00 00 00 (fim da string
  "CIwResHandler", sims3_image.bin @0x1d35a4), então v7 real, ARM9 (alinha) e ARM7 (rotaciona) dão 0:
  nenhuma divergência possível. Nenhum LDR/STR/STRH desalinhado. Mantido v7 (mesma semântica dos
  celulares ARMv7 em que o jogo rodava). Referência ARMv5 (melonDS/DeSmuME): docs/kb/armv5-vs-dynarmic.md.
- S3E_WATCH=<hex>: watchpoint de memória no Unicorn (pc, instrução, lr, valor).

## Overlay suave
- Medição continua em janelas de 0,5 s (CSV igual). A exibição separa cada linha em texto + números; os
  números deslizam até o valor novo (suavização exponencial, ~0,15 s) e o painel é redesenhado até ~60x/s.
  Fundo do painel em cache e largura que não encolhe (evita tremer). Se o texto da linha muda (outro nome
  no top), a linha troca na hora.

## --cputest: semântica ARMv5TE x Unicorn A15 x dynarmic (v5TE / v7)
- `sims3port --cputest` (src/cputest.cpp) roda 32 casos de uma instrução nos 3 motores e compara com o
  esperado no ARMv5TE/ARM9 (GBATEK / melonDS / DeSmuME; detalhes e fontes em docs/kb/armv5-vs-dynarmic.md).
- Resultado (dynarmic azahar a466015, Unicorn 2.1.4):
  * LDR/LDRH/LDRSH/STR/STRH desalinhados: os 3 fazem o acesso real (v7); nenhum rotaciona como ARMv5,
    nem com ArchVersion v5TE. O jogo inteiro faz 1 só acesso desalinhado, com resultado igual em qualquer
    semântica (seção acima) -> nada a emular.
  * LDM com writeback e a base na lista: Unicorn = instrução inválida; dynarmic (v5TE e v7) = exceção
    Unpredictable (load_store.cpp:801). No ARMv5/ARM9 é definido. O jogo nunca executa isso (rodaria em
    erro explícito: ExceptionRaised -> log + Stop). Se aparecer, tratar no ExceptionRaised.
  * STM com a base na lista (primeira ou não): os 3 guardam a base antiga = ARMv5.
  * MOV pc,rX com bit0=1: ARMv7 (Unicorn, dynarmic v7) troca para Thumb; ARMv5 (dynarmic v5TE) não.
    O código do jogo é todo ARM e o GCC v5T usa BX para interworking; mantido v7 (= celulares e oráculo).
  * LDR pc / LDM {pc} / BLX com interworking, QADD/QSUB/QDADD/QDSUB + Q, SMLAxy/SMULxy/SMULWy/SMLALxy,
    CLZ, MULS/UMULLS preservando C/V, shifts por registrador >= 32, RRX, SWP: os 3 iguais ao ARMv5.

## Smoke test de gameplay (baseline) — dynarmic, 2026-12-03
Fluxo completo automatizado (autotap; coordenadas na superfície 1280x720), save de teste com música 0:
1. Menu -> Start Game (880,360) -> card New Game (427,300) -> Create-a-Sim. OK.
2. Popup de boas-vindas do CAS: X (366,256). ✓ do CAS em (1214,650), não (1275,715).
3. Persona: ✓ (480,656). Traits: itens em x=908, y=280/360/440/520; lista rola com `T@drag908,560,908,300`;
   traços opostos se desmarcam (Shy x Conversationalist, Vain x Modest). 5 traços -> ✓ (1160,656).
4. Name Your Sim (640,658): s3eOSReadString (ver abaixo). Com nome, ✓ (1184,624) -> "Are you sure..." ✓ (734,474).
5. Load da cidade ~8 s -> casa, 60 FPS (ARM ~41%). "Play the tutorial?" X (542,474); popup Edit Appearance X (366,246).
6. Gameplay: geladeira (280,160) -> menu Cheap Fridge (Quick snack / Walk to); Quick snack (900,242): Sim anda,
   §700 -> §690; New Wish (Watch TV) ✓ (734,552); relógio do jogo andando.
7. Menu "..." (66,654): Options / Help & About / Save and Continue / Save and Quit to menu (638,510) ->
   confirmação ✓ (734,474) -> volta ao menu; sim3dat0/sim3set regravados.
8. Processo novo, mesmo save: Select Game mostra o card "Luis"; carregar (427,300) -> casa em ~6 s, §690,
   sem pergunta de tutorial, relógio continua. Salvar/carregar OK.
- Diferencial durante os testes longos (S3E_DIFF=1000): +320 trechos, 0 divergências.
- Pendentes: tutorial, sair do lote/cidade, opções, tempo longo de jogo, pausa por minimizar no gameplay.

## s3eOSReadString (nome do Sim) e s3eThread slot 3
- Hash 0x9fe3ea45 = s3eOSReadString (refs/raw/garrulous-moo_iwtrace.txt:41), tabela de 16 bytes (4 slots).
  Slot 0 = s3eOSReadStringUTF8(prompt, flags): stub do jogo 0x4a188d64 chama table[0] com 2 args; único
  chamador 0x4a0b2e54 passa (buffer, 0) e usa o retorno em strlen ou, se NULL, o caminho de cancelar.
  Slots 1-3 seguem a ordem do header do SDK [inferred]; o jogo não os chama.
- O jogo abre esse diálogo numa thread: 0x4a0be684 -> wrapper 0x4a188e88 -> s3eThread slot 3 (entry 0x4a0b2e10,
  userdata), depois slot 6 no handle. Slot 3 = create (medido aqui; antes devolvia 0 sem rodar nada e o botão
  não fazia nada). Como o guest é single-threaded, a entry roda até o fim na hora (o diálogo bloqueia de
  qualquer jeito) e devolvemos um handle. É o único uso de thread create no jogo até aqui.
- Diálogo: caixa centralizada sobre o último quadro (fonte do overlay), digitação via SDL_TEXTINPUT,
  Enter = OK, Esc = cancelar (retorna NULL). Testes: S3E_OSREADSTRING=<texto> responde sem diálogo.

## dynarmic padrão
- Com dynarmic compilado (S3E_DYNARMIC, padrão), a CPU guest é o dynarmic. Unicorn: `--interp` ou
  S3E_CPU=unicorn. Unicorn continua aberto para RefEngine / S3E_DIFF / S3E_WATCH / S3E_PROFILE (estes dois
  últimos só funcionam com o backend Unicorn).

## Qualidade de vida (2026-12-03)
- Tela cheia sem borda: `--fullscreen` ou `fullscreen = 1` no ini; F11 ou Alt+Enter alterna a qualquer
  momento (SDL_WINDOW_FULLSCREEN_DESKTOP). Toque/mouse continuam certos (mapeamento pelo letterbox).
- Resolução: `--size native` = resolução do desktop (testado 2560x1440: UI do jogo se adapta, 60 FPS,
  ARM igual). Janela sempre redimensionável; o tamanho inicial é reduzido para caber em 90% da área
  útil do monitor.
- FPS: `--fps N` / `fps = N` (padrão 60; env S3E_FPS continua valendo e tem prioridade).
  Medido com `--fps 120` (com outra instância rodando em paralelo, chegou a ~85-90 FPS reais):
  o relógio do jogo andou igual a 60 FPS (08:25 -> 08:57 nos mesmos 32 s; o tempo do jogo é por
  tempo real, não por quadro) e o fade do New Game foi normal (CAS em 32 s). Sem limite (0) continua
  quebrando os fades (~190 FPS). Padrão fica 60; 120 documentado como seguro até onde medido.
- `sims3port.ini` ao lado do exe: `chave = valor` vira `--chave valor` (booleans: 1/true/yes/on);
  caminhos relativos de game/save são relativos ao exe. A linha de comando tem prioridade.
- Pasta do jogo: se `--game` não for dado, usa a pasta atual se ela tiver apk/assets, senão a do exe.
  Se o .s3e não existir, mostra uma caixa de erro explicando onde pôr os arquivos.
- Autotap: `T@shot` (só captura), `S3E_AUTOTAP_QUIET=1` (sem capturas por toque),
  `--autotap-file F` (uma entrada por linha). tools/soak_taps.py gera toques para sessão longa.

## Empacotamento (tools/package_release.ps1)
`pwsh tools\package_release.ps1` -> `dist\Sims3Port-<git describe>\` + `.zip` (~6 MB). Conteúdo:
- sims3port.exe + SDL2.dll, unicorn.dll, liblzma.dll, libz.dll (dumpbin /dependents: o resto é do
  Windows) + runtime VC++ app-local (msvcp140, msvcp140_atomic_wait, vcruntime140, vcruntime140_1,
  da pasta VC\Redist\MSVC\...\Microsoft.VC143.CRT).
- LEIA-ME.txt (instalação, controles, ini, saves), sims3port.ini (tudo comentado),
  instalar_jogo.cmd/.ps1: arrastar o .apk e o .obb em cima; extrai só `assets/` de cada zip para
  apk\assets e obbx\assets (identifica pelo conteúdo: `assets/The Sims 3.s3e` / `assets/*/res.dz`).
- COPYING.txt (GPL-2), licenses\ (unicorn, SDL2, liblzma, zlib, minimp3, dynarmic e externals
  linkados: fmt, mcl, robin-map, xbyak, zycore, zydis), source.zip (`git archive HEAD`).
- Trava de segurança: o script falha se achar *.s3e/*.dz/*.apk/*.obb/*.so no pacote. dist/ no .gitignore.
- Testado: cópia do pacote + instalar_jogo com o apk/obb -> 22 + 19 arquivos; exe aberto sem
  `--game` de outra pasta achou o jogo pela pasta do exe, backend dynarmic, tela de idioma (save novo).

## Sessão longa (2026-12-03) — dynarmic, 2 x 40 min
Execuções simultâneas (S3E_MUTE=1, S3E_AUTOTAP_QUIET=1, --stats, S3E_PERF_LOG), save "Luis" em gameplay:
- soak4 (exploratória, `tools/soak_taps.py OUT 40 7`): toque pseudoaleatório a cada 2,5 s + botões de
  popup. Cobriu: radiais de objetos (lâmpada, geladeira, chuveiro, árvore), painéis Wishes/Status,
  popups de tutorial (Recipes, Edit Appearance), mapa da cidade ("Do you want to go home?"), andar até
  lote vizinho ("Action Failed: The door is locked!"), voltar para casa.
- soak5 (tempo correndo): só fecha popups a cada 10 s. Relógio do jogo Mon 11:45 -> Wed 12:35:
  **duas viradas de dia**, Sim dormindo, contas descontadas (§690 -> §640), necessidades caindo até o
  fim natural: "Starving" e "In Memoriam: Your Sim has starved to death!" (ninguém alimentou o Sim).
Resultados:
- Sem crash, sem travamento; as duas chegaram ao fim (S3E_RUN_MS) e salvaram.
- FPS médio 59,8 / 60,0. Mínimo 4,5 na soak4 (carregamento do mapa da cidade, um quadro) e 43,8 na soak5.
- Memória: working set do processo estável, 310-330 MB do minuto 5 ao 35 (depois cai para ~200-260 MB,
  o Windows apara). Sem vazamento visível. Texturas GL: glGenTextures = glDeleteTextures (46/46 na
  soak1). O heap do guest é um pool do gerenciador de memória do próprio jogo (s3eMemorySetUserMemMgr),
  então o vazamento interno dele não é visível pelo host; o working set é o sinal.
- Uma sessão anterior (soak1) terminou aos 11 min por "window closed" (SDL_QUIT, janela fechada por
  fora); o jogo salvou e saiu limpo. Ver também a sessão de 2 instâncias com som: o usuário pediu
  silêncio -> S3E_MUTE=1 para execuções automáticas (mistura e mede, manda silêncio para o dispositivo).

### Stubs e recusas atingidos (tools/stub_report.py sobre 47 logs de run/)
- Imports sem HLE (stub genérico, retorna 0): **nenhum** foi chamado em nenhuma execução.
- Extensões recusadas (s3eExtGetHash -> indisponível), o jogo segue sem elas:
  - 0x17f48c9f (tabela 16 B) e 0xa3eccaf2 (4 B): pedidas em todo boot; o jogo registra os asserts
    "error loading extension: s3eAndroidJNI" e "s3eVFS" (correspondência hash<->nome não verificada).
  - 0xc121bcf7 (8 B) = **s3eOSExec** (refs/raw/garrulous-moo_iwtrace.txt:36, "registering extension:
    s3eOSExec [0xc121bcf7]"): pedida uma vez na soak5, por volta da morte do Sim / popup In Memoriam
    (abrir URL externa). Recusada sem efeito visível. Candidato futuro: abrir a URL no navegador.
  - 0x9fe3ea45 = s3eOSReadString: agora fornecida (só aparece em log antigo).
- Slots-placeholder de extensão: s3eThread slot 6 (depois do create do diálogo de nome; devolve 0).
- Outros avisos: eglGetProcAddress("glIsVertexArrayOES") -> NULL (o jogo segue sem VAO OES).

## Meta 144 FPS (2026-12-03) — atingida; o usuário considera 120 suficiente
Máquina: Ryzen 7 9800X3D, RX 9070 XT, monitor 2560x1440 a 180 Hz.
Medição: `python tools/bench_scenes.py OUT [--fps 144,0] [--scenes cas,house,town] [--env K=V]`. É uma
instância só, sem som. Navega a 60 FPS e troca o limite na hora (`T@fpsN`). Pega a mediana de 15 s do
S3E_PERF_LOG. Colunas em ms por quadro:
- arm = código do jogo no dynarmic (inclui o custo das saídas);
- float = soft-float por HLE com despacho completo;
- gl;
- hle = demais imports;
- present = blit + overlay;
- swap = SDL_GL_SwapWindow (driver/vsync);
- cap = sono do limitador;
- yield = resto do s3eDeviceYield.

O CSV ganhou as colunas present_ms, swap_ms e cap_ms.

Antes (dynarmic padrão, page table):
| cena | cap | fps | frame | arm | gl | hle | present | swap | cap |
|---|---|---|---|---|---|---|---|---|---|
| Create-a-Sim | 0 | 107 | 9.38 | 8.79 | 0.12 | 0.02 | 0.34 | 0.04 | 0 |
| casa | 0 | 118 | 8.46 | 7.65 | 0.28 | 0.08 | 0.35 | 0.05 | 0 |
| cidade | 0 | 161 | 6.22 | 2.09 | 0.16 | 0.09 | 0.24 | 3.60 | 0 |
| cidade | 144 | 144 | 6.95 | 2.14 | 0.17 | 0.09 | 0.25 | 0.04 | 4.16 |

Passos:
1. **fastmem** (`fastmem_pointer` = base da arena). A reserva do host passou a cobrir os 4 GiB inteiros + 64 KiB,
   para nenhum endereço de 32 bits sair dela. Também `absolute_offset_page_table`.
   - Resultado: arm de 8.79 para 7.88 ms (CAS) e de 7.65 para 6.66 ms (casa).
   - S3E_DIFF com fastmem: 378 trechos, 0 divergências. Desligar: S3E_DYN_FASTMEM=0, S3E_DYN_ABSPT=0.
2. **Otimizações unsafe** do dynarmic (S3E_DYN_UNSAFE=1): sem efeito, porque o jogo não usa VFP. Ficam
   desligadas.
3. **Soft-float.** Com a HLE de despacho completo aparecem 331 mil chamadas por quadro no CAS (275 mil na
   casa). O jogo é ARMv5 sem FPU, e quase todo o "código do jogo" era libgcc soft-float rodando no JIT.
   - Novo caminho rápido: `Emu::SetFastSvc(idx, fn)`. O CallSVC do dynarmic chama
     `fn(regs)` direto nos registradores, sem medir tempo, decodificar argumentos ou contar ns.
   - softfloat.cpp passou a ter funções cruas (a, b) -> r0, com adaptadores Slow (Unicorn / modo diff) e
     Fast.
   - Ligado por padrão com dynarmic; `S3E_SOFTFLOAT_HLE=0` desliga. Com Unicorn segue opt-in.
   - Validação: S3E_SOFTFLOAT_DIFF=1 no CAS sem nenhuma divergência; antes já eram 0 em ~90 s.
4. As saídas restantes (s3eThread.GetCurrent ~350 por quadro, s3eMemorySetInt, lock) somam menos de 0,1 ms
   (coluna hle). Não valeu o fast path; fica a infraestrutura SetFastSvc se precisar.

Depois (sem limite = vsync do monitor):
| cena | fps | frame | arm | gl | hle | present | swap (vsync) |
|---|---|---|---|---|---|---|---|
| Create-a-Sim | 180 | 5.56 | 3.28 | 0.07 | 0.01 | 0.18 | 1.95 |
| casa | 180 | 5.56 | 3.08 | 0.19 | 0.06 | 0.19 | 2.00 |
| cidade | 180 | 5.56 | 1.06 | 0.11 | 0.07 | 0.19 | 4.07 |

144 estáveis com folga (cerca de 3,3 ms de CPU por quadro na pior cena). Sem limite casa com o monitor
(180). O recompilador estático não é necessário.

### Jogo em FPS alto
- **Transições de tela travadas acima de ~125 FPS: RESOLVIDO com patch.**
  - O laço principal (0x4a1217ec) lê s3eTimerGetMs, calcula dt em ms e limita a ≥ 0.
  - 0x4a010150 limita dt a 135 ms. O fade de tela faz `fade += (dt >> 3) * rate` (0x4a0101cc:
    `asr r0,r5,#3; mul r1,r1,r3; cmp r3,#0; mla r3,r0,r1,r2`).
  - Com quadro abaixo de 8 ms, dt>>3 = 0: o fade não anda e a UI ignora toques enquanto está "em
    transição". Medido: 135 FPS ok, 140 lento, 144 e 180 travados para sempre na tela Select Game.
  - Patch (src/hle/game_patches.cpp, conferido palavra a palavra): `bl fade_steps` no host conta os
    passos de 8 ms e guarda o resto dos ms para o quadro seguinte (por objeto de fade, r4). Depois
    vem a conta original `fade += passos*rate`.
  - **Cuidado, o fade é uma cor RGB** (0x00RRGGBB, cheio = branco) e rate é múltiplo de 0x010101. Ele só
    pode andar em múltiplos inteiros de rate. As duas primeiras versões do patch (`dt*rate>>3` e
    `dt*(rate>>3)`) criavam frações que "vazam" entre os bytes. Resultado: a tela piscava em
    vermelho/verde/azul ao abrir o Create-a-Sim e ao carregar o mundo (relato do usuário em 2026-12-04,
    com vídeo). Medido: 7 de 159 capturas tingidas com a v1/v2, 0 sem patch e 0 com a v3, a 60, 120 e
    sem limite, no dynarmic e no Unicorn.
  - Depois do patch: New Game até o Create-a-Sim em 2 s a 60, 144 e 180 FPS (tools/transition_test.py).
    S3E_GAME_PATCHES=0 desliga.
  - Esta era a causa real do "load lento" antigo a ~190 FPS.
- **Tempo real, iguais em 60/144/180:** relógio do jogo (08:28, 08:30, ... nos mesmos instantes),
  câmera, caminhada do Sim até a geladeira e o instante da compra (§690 -> §680 a ~44,7 s nas duas
  taxas).
- **Contador de dinheiro da HUD: RESOLVIDO com patch (hud-counter-step, 2026-12-04).**
  - Como achei: S3E_WATCH no dynarmic, recurso novo. A página vigiada sai da page table e o fastmem é
    desligado; a escrita logada traz r0-r5 e lr. O dinheiro real fica em +0x790 do objeto da família.
  - A compra passa por 0x4a0c4b24 AddFunds(obj, delta): limita em 999999 e soma o gasto em +0x794. Não
    avisa a HUD; com S3E_WATCH_READS=1 apareceram 811 leituras por polling, todas de 0x4a091578.
  - 0x4a091578 é a atualização da HUD (this, dt). Ela faz
    `[this+0x238] = 0x4a08dfe4([this+0x238], dinheiro, dt, 9)`.
  - 0x4a08dfe4(cur, alvo, dt, shift): `passo = (alvo-cur)*dt >> shift`, uma aproximação exponencial por
    tempo, mas nunca menos que 1 por chamada. Subindo, um passo 0 vira sign(diff) (0x4a05c300);
    descendo, o asr arredonda para -1.
  - Em diferenças pequenas (os §10 da compra) isso dava 1 por quadro: 167 ms a 60 FPS e ~55 ms a 180.
    O outro chamador, 0x4a099128 (shift 8), tem o mesmo defeito.
  - Patch: `b thunk` na entrada e a função inteira passa para o host. O passo é o mesmo; o mínimo de 1 por
    chamada vira 1 a cada 1/60 s, com o tempo que sobra levado ao quadro seguinte (por ponto de
    chamada = lr).
  - Medido com tools/hud_counter_test.py (S3E_LOG_HUDSTEP=1): §690 -> §680 em 167 ms a 60, 144 e 180 FPS
    (10, 24 e 30 chamadas).
- **Varredura de lógica presa a quadro** (tools/framelock_scan.py, 2026-12-04):
  - Método: na mesma sessão, 3 dumps a 60 FPS e 3 depois de `T@fps0` (~170-197 FPS), 5 s de intervalo.
  - Conta só palavra int32/float que avança linearmente nas duas fases, ou seja acumuladores; rotações
    e fases de animação oscilam e ficam de fora.
  - Frame-based = a taxa por ms cresce na razão do FPS; time-based = a taxa se mantém.
  - Resultado: casa 0 frame-based / 100 time-based, CAS 0 / 22, cidade 0 / 91.
  - O único clamp de dt no binário (`cmp rN,#0x87`) é o do fade.
  - Limite do método: estado transitório (animações curtas como o contador) não aparece. Esse tipo foi
    achado por observação (vídeo/capturas) + watch.
  - Fora o fade e o contador (os dois corrigidos), nada preso a quadro foi encontrado.
- Ferramentas novas: `T@fpsN` (troca o limite na hora), `T@memdump` (o log traz quadro e ticks); o --stats
  lista até 400 chamadores com S3E_CALLERS=1. S3E_WATCH funciona nos dois backends (no dynarmic desliga o
  fastmem).

## Anti-aliasing (2026-12-04)
`--aa off|msaa2|msaa4|msaa8|ssaa2|ssaa4` (ini `aa =`, env S3E_AA). Código em hle/egl_gl.cpp ("Anti-aliasing").
- **MSAA:** o FBO que substitui o framebuffer 0 vira multisample e é resolvido num FBO de 1 amostra
  antes do present. O jogo nunca troca de framebuffer (glBindFramebuffer 1 vez no soak), então tudo
  passa por ele.
  - Alpha-to-coverage é ligado nos draws cujo programa faz alpha test e que estão sem blend.
  - O template padrão do IwGx tem o texto `discard` em toda variante; só conta com `#define ALPHA_TEST`.
  - Medido: 0 draws com A2C na casa e no CAS. Os recortes do jogo (cabelo, plantas) usam blend, então o
    MSAA só suaviza bordas de geometria (diff off x msaa8: paredes, móveis e mesa mudam; o cabelo não).
- **SSAA:** FBO com N vezes os pixels (sqrt(N) por eixo). glViewport e glScissor do jogo são escalados
  (glGetIntegerv devolve os valores originais).
  - A UI fica nativa. No primeiro draw sem depth test depois de um com depth test (começo da HUD), a
    cena 3D é reduzida (blit linear, cor e profundidade) para o FBO nativo, e o resto do quadro é
    desenhado ali sem escala.
  - O split acontece na casa/CAS. "Draws com depth depois do split" = 282, só nos menus iniciais: o
    3D desses draws sai sem supersampling. A UI fica idêntica ao off (diferença média menor que 0,3
    nível nos recortes de HUD).
- **Custo** (RX 9070 XT, 2560x1440, tools/aa_compare.py; S3E_VSYNC=0 mostra o custo real):

  | aa | casa sem vsync | CAS sem vsync | casa com vsync |
  |---|---|---|---|
  | off | 275 FPS (3,63 ms) | 289 | 180 |
  | msaa2 | 285 | 280 | 180 |
  | msaa4 | 281 | 281 | 180 |
  | msaa8 | 285 | 291 | 180 |
  | ssaa2 | 282 | 287 | 180 |
  | ssaa4 (5120x2880) | 280 | 286 | 181 |

  - Todos os modos ficam dentro do ruído. O quadro é limitado pela CPU (arm ~3,2 ms) e a GPU sobra
    até no SSAA 4x. Recomendação: `aa = ssaa4`.
- **Ferramentas:** S3E_SHOT_SURFACE=1 (captura na resolução da superfície, depois do resolve, sem
  overlay), S3E_VSYNC=0, S3E_DUMP_SHADERS=1, `bench_scenes.py --tapscale 2` (toques em 1440p),
  S3E_AA_A2C=0, S3E_AA_UI_NATIVE=0.

## Plano da fase futura (Vulkan + FSR), aprovado em 2026-12-04
O usuário mandou executar até o fim, parando só se algo impedir. Critérios de aceite do renderer
Vulkan (propostos e aceitos):
- 180 FPS com vsync nas três cenas pesadas, ou seja ≥ ~200 FPS sem vsync; piso de 144;
- coluna GL ≤ ~1 ms;
- p99 no máximo +10 %;
- nenhum quadro > 33 ms no jogo já aquecido, e nenhum na segunda execução (cache);
- imagem igual à do GL (diferença média < 1 nível, sem tinta de fade);
- +200 MB de memória no máximo;
- soak de 30 min sem crash.

Fases:
- **A. ANGLE com backend Vulkan.** Build reproduzível da fonte oficial (tools/build_angle.ps1, depot_tools),
  `--renderer vulkan` carregando libEGL/libGLESv2 do ANGLE, o GL nativo como padrão.
- **B. Validação.** Smoke das cenas, fade_tint_test, transition_test, capturas ×GL, bench com/sem vsync,
  travadas de shader (1ª e 2ª execução), AA, soak.
- **C. KB.** Baixar o FidelityFX SDK 2.4 e fechar as lacunas da seção 9 (dilatação, eixo Y dos MV, Resource
  Lifetime, Swapchain/VRR, mínimos de Vulkan).
- **D. Entradas do FSR.**
  - Interop: o ANGLE expõe a VkImage das texturas e o VkDevice/VkQueue (EGL_ANGLE_vulkan_image /
    EGL_ANGLE_device_vulkan).
  - Hudless: o split 3D/UI que já existe no SSAA.
  - Depth da cena.
  - Motion vectors sintetizados das matrizes de câmera (reprojeção pela profundidade). Objetos que se
    mexem ficam sem MV próprio: primeira versão só de câmera.
  - Jitter de subpixel na projeção.
- **E. FSR Upscaling 4 (Native AA 1.0×) + Frame Generation + Anti-Lag 2**, cada um ligável por flag e medido.
- **F. Comparação com o AFMF 2.** Ele é ligado no Adrenalin; a comparação é medida/documentada, e o
  toggle no driver pode depender do usuário.

## Fase futura: FSR SDK 2.4 — pesquisa pausada (2026-12-04)
O usuário mandou parar a pesquisa e não começar nada. Quando parou, o agente da KB já tinha
terminado; nada ficou rodando. Resultado: docs/kb/fsr-sdk-inputs.md (fontes e tags de confiança).
A implementação não foi começada.
- **Coberto na KB:**
  - a versão do SDK (v2.4.0, 2026-10-28);
  - as entradas do FSR Upscaling 4.1.2: MV, depth, jitter, reactive/T&C, exposure;
  - as entradas do Frame Generation 4.0.x / 3.1.x e do Swapchain, incluindo hudless;
  - Anti-Lag 2 via `VK_AMD_anti_lag`;
  - interop do ANGLE (`EGL_ANGLE_vulkan_image`);
  - licença: MIT só nos headers e nas DLLs assinadas; o resto é proprietário. Revisar antes de
    juntar com GPL.
- **AFMF 2:** suporta OpenGL, Vulkan, DX11 e DX12 (confirmado pelo usuário: release notes do Adrenalin
  24.9.1 e imprensa). A GPU alvo é a RX 9070 XT (RDNA 4), que atende o FG 4.x. O AFMF 2 pode ser
  comparado direto no renderer GL atual.
- **Onde parou (lacunas, seção 9 da KB):**
  - mínimos de driver e de Vulkan para FSR/FG não encontrados;
  - conflito sobre RX 6000 no 4.1.2 (release notes x documentação) em aberto; não afeta a 9070 XT;
  - requisitos de dilatação de `dilatedDepth` / `dilatedMotionVectors` não descritos;
  - eixo Y dos motion vectors e escala NDC não fechados (testar com a debug view);
  - export GL texture -> EGLImage -> VkImage no ANGLE não testado (`EGL_KHR_gl_texture_2D_image` não
    conferido);
  - não lidos por inteiro: no Swapchain do FG, as seções "Min framerate" e "VSync and VRR"; na API do
    FG, "Resource Lifetime" e letterboxing; o código de exemplo;
  - nenhum sample compilado e nada medido.
- **Para retomar:** fechar essas lacunas na KB, depois o passo 1 do plano (`--renderer vulkan` via ANGLE).

## (Opcional) Recompilador estático ARM -> C++
Rebaixado a item opcional, último da lista (pedido do usuário, 2026-12-03). Depois da seção
"Meta 144 FPS" (soft-float pelo caminho rápido) deixou de ser necessário: 180 FPS no monitor. Motivo original: com o dynarmic
padrão o jogo já roda a 60 FPS travado com ARM em ~40-55% do quadro em gameplay e ~8 ms/quadro no
Create-a-Sim (era 23,5 ms no Unicorn); não há gargalo de CPU visível no uso normal.
Estado: rascunho em tools/recomp/arm2cpp.py + src/recomp/recomp.h (fora do build) e
build/functions.txt (5005 funções do Ghidra, todas ARM).
Se for retomado: medir antes com o profiler sobre o dynarmic (o S3E_PROFILE atual só funciona com o
backend Unicorn: precisa de um equivalente no dynarmic, ex. amostragem do PC por timer) e só recompilar
as funções quentes, validando com o teste diferencial (S3E_DIFF) contra o Unicorn.

## Fase futura — resultado (2026-12-04)
Tudo atrás de opções; o padrão continua `renderer = gl` sem FSR.

### A. Renderer Vulkan via ANGLE (`--renderer vulkan|d3d11`, `renderer =` no ini)
- tools/build_angle.ps1 compila o ANGLE 6a70f1e0 da fonte oficial, com Vulkan e D3D11, e grava em build/angle-bin.
  Ajustes necessários nesta máquina:
  - o script faz o bootstrap do depot_tools;
  - args.gn é gravado direto, porque o PowerShell tira as aspas de `target_cpu="x64"`;
  - SDK_VERSION e NTDDI_VERSION do Chromium apontam para o SDK instalado (10.0.26100 / NTDDI_WIN11_GE);
  - wgpu e DXC desligados, porque o DXC do Dawn pede ATL;
  - vulkan-1.dll (loader Khronos compilado junto) vai ao lado do exe; o ANGLE só procura na própria pasta.
- O CMake copia os DLLs para o exe; package_release.ps1 os inclui, com licenças em licenses/ANGLE.txt e
  licenses/vulkan-loader.txt.
  Atenção: a cópia é um POST_BUILD, então só roda quando o exe é religado. Depois de recompilar só o ANGLE,
  copie build/angle-bin/*.dll à mão.
- O contexto agora é sempre GLES 3.0, que é retrocompatível com o jogo; o driver AMD já entregava 3.2.
  Com o ANGLE: "OpenGL ES 3.2 (ANGLE 2.1.29739) | Vulkan 1.4.359 AMD Radeon RX 9070 XT".

### B. Validação (RX 9070 XT, 9800X3D, 1280x720 interno)
bench_scenes.py, mediana da janela de 15 s:

| cena | GL sem vsync | Vulkan sem vsync | Vulkan com vsync | GL ms (VK) | p99 GL → VK |
|---|---|---|---|---|---|
| CAS | 229 | 226 | 182 | 0.15 | 5.96 → 5.61 |
| casa | 193 | 213 | 177–180 | 0.33 | 6.33 → 5.76 |
| cidade | 572 | 506 | 186 | 0.19 | 3.73 → 3.15 |

- Critérios cumpridos: ≥200 sem vsync na casa e no CAS; GL < 1 ms; p99 igual ou melhor.
- Imagem (S3E_SHOT_SURFACE, GL × Vulkan): diferença média de 0.05 níveis na casa e 0.13 no CAS. Menos de 0.1 %
  dos pixels diferem mais que 16 níveis.
- Picos (tools/stutter_check.py, depois do carregamento):
  - 0 quadros acima de 33 ms em 4 de 5 execuções Vulkan da casa;
  - uma execução isolada teve um pico de 665 ms, que não se repetiu;
  - o pico de ~150 ms na cidade existe igual no GL (154 ms), então vem do jogo.
- Memória: Vulkan 350–380 MB, contra GL ~310 MB.
- Soak de 31 min (Vulkan + FSR 3.1 + Anti-Lag, casa, vsync; run/soak1):
  - 180 FPS do início ao fim;
  - memória estável em 339 MB de 5 min até 30 min;
  - 1 linha de 0.5 s acima de 33 ms (249.8 ms aos 1109 s) em 3691;
  - sem erro; o dump "CPU state (exit)" no fim é o normal do S3E_RUN_MS.
- fade_tint_test (fps 0): 0 quadros tingidos em 159, tanto no Vulkan quanto no Vulkan + FSR.
- transition_test no Vulkan: CAS aparece 2 s depois de New Game, a 60 e a sem limite (igual ao GL).
- `renderer = d3d11`: GLES 3.0 sobre D3D11, casa a 180 FPS, diferença média de 0.26 níveis para o GL.
- MSAA 4× e SSAA 4× no Vulkan: 180 FPS, imagens coerentes (diferença média de 0.6 e 1.5 para o GL sem AA,
  que vem das bordas suavizadas).

### C. KB
docs/kb/fsr-sdk-inputs.md §10 traz os achados do SDK 2.4 local e da interop do ANGLE.

### D. Entradas do FSR (S3E_MV=1; S3E_MV_VIEW=1 mostra os vetores)
- Os shaders do jogo (ESSL 1.00) são reescritos para ESSL 3.00 com uma segunda saída RG16F. O ESSL 1.00 do
  driver AMD recusa GL_EXT_draw_buffers.
- Cada draw da cena (depth test ligado, sem blend) grava `0.5*(prevNDC - curNDC)`.
  - prev = PMV do mesmo draw no quadro anterior × PMV atual⁻¹.
  - O draw é identificado por programa, buffers, offset, contagem e ocorrência; 99 % casam entre quadros.
  - Cobre câmera e objetos inteiros. A animação de ossos (inSkinMats) não é coberta.
- O jitter é aplicado em gl_Position só nos draws de cena antes do ponto do FSR; a UI não recebe jitter.
- Câmera em movimento (`@drag` na casa, captura 250 ms depois do início do arrasto; run/mvdrag_*):
  - S3E_MV_VIEW=1 mostra um gradiente suave e contínuo sobre toda a cena, como se espera de um pan de câmera;
  - com o FSR, a parede de tijolos e o batente não mostram fantasma nem rastro no meio do pan.

### E. FSR, Anti-Lag 2 e Frame Generation
- `--fsr` / `fsr = 1` (requer renderer vulkan; desliga o `aa`) — src/hle/fsr_vk.cpp.
  - Cor, depth, MV e saída são texturas GL exportadas como VkImage (eglExportVkImageANGLE).
  - O FSR é gravado num command buffer próprio e submetido na fila do ANGLE (eglLockVulkanQueueANGLE), entre
    glReleaseTexturesANGLE e glAcquireTexturesANGLE.
  - A imagem de saída precisa de storage: um compute de 1 texel faz o ANGLE recriá-la com STORAGE_BIT antes
    da exportação.
  - Roda no primeiro draw da UI (depth test desligado depois da cena), copia o resultado de volta e a UI é
    desenhada por cima, sem jitter.
  - Cor: tratar como linear e com visão UNORM deu a imagem correta. A flag NON_LINEAR_SRGB ou a visão sRGB
    escurecem e lavam a imagem (testado).
  - Versões disponíveis: 4.1.2, 3.1.6 e 2.3.4. O padrão é 3.1.6: o 4.1.2 (ML) somou ~500 MB ao processo,
    contra ~45 MB do 3.1.6, para um ganho pequeno nesta imagem 720p. `S3E_FSR_VERSION=4` escolhe o FSR 4.
  - Custo: ~0.3 ms de CPU por quadro, sem espera de fence. Casa com vsync: 180 FPS. Sem vsync, a mediana variou
    149–196 entre execuções; a variação está no tempo ARM, não no FSR.
  - Qualidade: as bordas (batente, plumbob) ficam suaves como no SSAA, com textura um pouco mais macia.
    `S3E_FSR_SHARPNESS=0..1` liga o RCAS.
- `--antilag` / `antilag = 1`: VK_AMD_anti_lag ligado no VkDevice do ANGLE, por um patch de 8 linhas que o
  build_angle.ps1 aplica em vk_renderer.cpp.
  - vkAntiLagUpdateAMD é chamado com INPUT no início do quadro e PRESENT antes do swap.
  - Funciona e não custa FPS.
  - A medida aproximada (início do quadro → swap retornado) não mudou: 5.5 ms nos dois casos. O motivo é que
    o swap com vsync sempre bloqueia cerca de 1 quadro. A latência real precisa de PresentMon ou similar, que
    não está instalado.
- Frame Generation: não implementado, por dois motivos:
  1. O FG do SDK só existe como swapchain substituto (frame-interpolation-swap-chain.md; os 2 caminhos de
     integração passam por ele), e o swapchain aqui é do ANGLE (WindowSurfaceVk). Seria preciso reescrever a
     apresentação do ANGLE.
  2. O jogo já roda no limite do monitor (180 Hz) nas três cenas, então quadros interpolados não teriam onde
     aparecer. O AFMF 2 do driver cobre o caso se um dia precisar.

### F. AFMF 2
Depende de ligar no Adrenalin; não dá para automatizar daqui. Como o jogo já atinge 180 FPS, o AFMF só faria
sentido com o limite de quadros baixo (por exemplo, fps = 90 → 180 exibidos). Fica para o usuário testar.

## Loja de Penhores / carreira Criminosa (2026-12-04)
- Uma flag só: mundo+0x4b8, lida via 0x4a011894 {ldrb r0,[r0,#0x4b8]; bx lr} (9 chamadores: porta da loja
  0x4a0a8790 com destino tipo 0x9b, lista de carreiras 0x4a0d0164, ...). Fechada -> popup 0xb51/0xb50
  ("Store Closed" / "Pawn Shop - closed until further notice.") em 0x4a0a879c.
- Abertura: 0x4a015208 (strb 1) chamado só por 0x4a0a3c30 (popup 0xb52/0xb1d) quando tela+0x6f5 != 0,
  ligado por 0x4a098354, chamado de 0x4a0c4a5c quando popcount(mascaras mundo+0x4d0 | mundo+0x4f0, 128 bits,
  0x4a011b7c) == contagem de objetivos [gerente+0x1a0] = 73 (simsdata.bin 0x253): exige os objetivos de
  persona das 6 personas (18) além dos 55 gerais. Achado com S3E_WATCH_TEXT + S3E_PROBE (log do usuário).
- Patch opcional `pawnshop = 1` (game_patches.cpp ApplyPawnShop): o getter vira mov r0,#1. Testado: oferta
  da carreira Criminosa ("Thug", Pawn Shop, chefe Nina) e loja vendendo "Car (Red)" §2000.
- Ferramentas novas: S3E_WATCH_TEXT=<ascii> (acha o texto UTF-16 e vigia), S3E_WATCH_BT=1 (backtrace
  heurístico, Emu::LogBacktrace), S3E_PROBE=<hex,...> (+S3E_PROBE_MAX) trampolim svc nos slots de thunk.
- Em aberto: se trocar de persona (Editar Sim) acumula as máscaras, os 73 são alcançáveis sem patch.

## Linha "Configurações do port" no Options do jogo (2026-12-04)

- O Options do menu principal e o do "●●●" no jogo são montados por 0x4a08b494 com
  0x4a010db4(lista, id): 0x835 Sound, 0x836 Music, 0x838 Tutorials, 0x839 Autonomous (bl em 0x4a08b8b8).
  A lista do jogo (tela+0x110) é cópia dessas 4; a do menu principal (tela+0xfc) acrescenta 1 Language
  (quando disponível) e 0x83c Reset Data (bl em 0x4a08bc88). Vibration (0x837) existe no código mas não é
  adicionada.
- Linha mostra a string (id - 0x800) de strings_generic.bin; ids que o getter de opção não conhece viram
  botão (sem ✗/✓). Toque chama 0x4a08d8e4(tela, id) (`push {r3,r4,r5,lr}; mov r4, r1`), que ignora ids
  desconhecidos.
- strings_generic.bin: u16 LE com a contagem (1256 em todas as línguas) + strings terminadas em '\n'.
  O port acrescenta a string 1256 (hle/file.cpp AddPortStrings). Armadilha: o jogo dimensiona o buffer
  com fstat -> s3eFileGetFileInt(path, SIZE) (loader 0x4a0273c0), então esse HLE tem de devolver o tamanho
  já com a string extra; com o tamanho original o texto saía nulo e o desenho da linha lia 0x8 (crash em
  0x4a034950).
- Patches options-port-row (0x4a08b8b8: bl para host que adiciona 0x839 e 0xce8) e options-port-tap
  (0x4a08d8e8: mov r4, r1 + SettingsRequestOpen se id == 0xce8). Verificado nos dois menus (run/opt19,
  run/opt20). Com a tela do port aberta, S3E_RUN_MS não encerra a execução (só nos testes).
- Emu::DumpState agora também imprime o backtrace heurístico (LogBacktrace).

## Português no menu de idiomas e degrau nas bordas dos painéis (2026-12-04)

- O pacote de línguas vem de app.icf `[Game] Language=efigs`. Tabela no binário (0x4a1b5e7c): efigs,
  all_lang, all_lang+ptBR, pt_BR, latam, latam_fr, euko. O .obb só tem en, fr_FR, it, de, es_ES e pt_BR:
  `latam` mostra English, Español e Português/BR (testado: popup vira "Idioma", carrega l10n/pt_BR);
  all_lang+ptBR crasha (faltam zh/ko). `ptbr = 1` (--ptbr 1) faz s3eConfigGet devolver latam.
- Degrau nas bordas dos painéis (canto x borda do 9-slice, ~8 px a 1280x720): aparece com a arte HighRes
  (o jogo escolhe HighRes a partir de ~1024 px de largura; 854x480 usa LowRes e fica limpo). Forçando
  LowRes a 1280x720 o degrau cai para ~2 px. Os atlas (texture_quad_hud_group*.m3g, Image2D RGBA) têm o
  mesmo layout em HighRes e LowRes (contorno do painel em group01 idêntico em 2x); anim2d.m3g é o mesmo
  nos dois. (A conclusão provisória "erro de posicionamento no código" estava errada: são as UVs, ver a
  seção "Degrau nas bordas dos painéis corrigido".)

## FSR 4 como opção, engrenagem removida, tela de configurações cabendo na janela (2026-12-04)

- `fsr = 0 / 1 / 4` (ini) e `--fsr4`: 1 = FSR 3.1.6 (padrão), 4 = FSR 4.1.2 (ML, RDNA 4). Na tela F10 a linha
  "AMD FSR" tem Desligado / FSR 3.1 / FSR 4. Verificado: --fsr4 -> "FSR upscaler ready: 4.1.2", --fsr -> 3.1.6.
  S3E_FSR_VERSION continua sobrepondo.
- Engrenagem do topo removida (código, `--gear`, `gear =`, docs): a tela abre com F10 ou pela linha
  "Configurações do port" no Options do jogo. `gear =` em inis antigos é ignorado (não vira argumento).
  SettingsGearEvent virou SettingsKeyEvent (só F10).
- Com 9-10 linhas o painel (92 + 60/linha + 84) passava de 720 e saía da janela (relato do usuário). A altura
  lógica agora é max(720, painel + 60) e tudo é escalado para caber.

## Degrau nas bordas dos painéis corrigido (2026-12-04)

- Causa: dados do jogo, não o port. Cada peça do 9-slice é uma Mesh em anim2d.m3g com texcoords int16 em
  1/1024 do atlas (VertexBuffer scale 1/1024, bias 0; textura 24 = texture_quad_hud_group01, 1024x1024,
  idêntica byte a byte ao Image2D do arquivo, lida da GPU). Geometria limpa: as peças encostam em pixels
  inteiros (S3E_DRAWLOG_AT). Mas as UVs param antes da arte nos dois lados de cada costura: painel de
  Options (meshes 1071..1079) corta o canto em u=47 e começa o meio em u=55; no atlas HighRes a arte vai
  até o texel 49, calha transparente em 50..51, arte de novo a partir de 52. Os texels pulados fazem a
  curva da borda saltar (~3 px a 1280x720; reproduzido montando o 9-slice só com o atlas, fora do jogo).
  No LowRes a calha fica em u 50..53 e quase nada é pulado.
- Correção: tools/gen_panel_seams.py lê os res.dz HighRes/LowRes, agrupa as costuras por linha da grade
  (mesmo eixo e mesmas bordas de UV, folga de 4 a 12) e acha a calha no atlas; todas as peças da linha
  recebem as mesmas bordas novas (meio texel antes da calha). Sem isso, uma peça sem calha (1079/1076, arte
  contínua) ficava com faixa de v diferente da vizinha e o degrau voltava. Se a linha não for coerente em
  algum atlas, nada muda. Saída: src/generated/panel_seams.inc (90 meshes HighRes, 2 LowRes).
- file.cpp FixPanelSeams: ao abrir anim2d.m3g (membro do res.dz HighRes ou LowRes, conforme o caminho do
  dz), as meshes da tabela passam a texcoords em 1/2048 (valores x2, scale do VertexBuffer pela metade) com
  as bordas novas. As seções desse arquivo vêm sem compressão (comp 0), o Adler-32 é da seção inteira
  (verificado nas duas seções); o tamanho não muda. S3E_NO_SEAMFIX=1 desliga; S3E_DUMP_SEAMFIX=1 grava
  anim2d_fixed.m3g.
- Verificado: Options do menu principal e do jogo, menu do jogo, diálogo, mapa, Desejos, a 1280x720 e
  2560x1440 (cantos contínuos; diff de pixels só nos painéis); LowRes 854x480 sem mudança visível.
- Linha fina na emenda direita (relato do usuário, 2560x1440): a coluna de arte colada na calha pode ser
  semitransparente (Options, u=425: alfa 240, a vizinha 255). Encostar a peça nela deixava o fundo
  aparecer (azul 245 -> 230 em 3 px). O gerador agora conta essa coluna como calha (alfa < 248 na maior
  parte da faixa onde a vizinha de dentro é 255); mudou 4 bordas (1072/1075/1078 u 423 -> 424,5; 1307).
- S3E_DRAWLOG_AT=ms (egl_gl.cpp, pesquisa): registra todas as draws de um frame (programa, textura,
  uniforms, matriz, vértices lidos de volta) e grava as texturas usadas como texN_WxH.rgba.

## Caixa da dica rolante na tela de carregamento (2026-12-04)

- Relato do usuário: retângulo mais escuro, de bordas retas, em volta da dica. S3E_DRAWLOG_AT na tela de
  carregamento (textura 1 = texture_quad_hud_group08_loadscreen.m3g, um Image2D RGBA 512x512, seção sem
  compressão): o fundo é a faixa u 481..511 / v 225..511 (texels) esticada na altura toda (v 511 no topo),
  um degradê vertical; depois do texto o jogo desenha duas máscaras (u 449..507 / v 97..149, v 149 em
  y=666) de x 152 a 1128, y 666 a 720 (layout 1280x720, igual em 2560x1440). A parte opaca da máscara é
  uma cor só (65,78,129), a última linha do degradê; na altura da dica o fundo vai de (69,84,135) a
  (65,78,129), daí o retângulo. Defeito da arte original.
- file.cpp FixLoadscreenTicker: ao abrir esse arquivo, cada linha da máscara recebe a cor do fundo na
  mesma altura da tela (alfa mantido; coordenadas em fração da imagem; confere a cor plana antes de
  mexer). Medido: a borda de cima passou de (65,78,129) sobre (69,83,135) para igual ao fundo (1 nível de
  diferença numa coluna). S3E_NO_SEAMFIX=1 também desliga esta correção.

## Emendas dos painéis: desalinhamento da arte e calhas preenchidas (2026-12-04)
- Relato: mesmo sem o degrau, cada canto do painel de Opções (e do vidro do menu principal, mesmas malhas
  1071..1079) ainda mostrava uma linha na emenda. Duas causas, medidas no atlas HighRes
  texture_quad_hud_group01.m3g (img 1024x1024):
  - Os cantos direitos estão desenhados 1 texel fora do pedaço do meio na vertical. Comparando a última
    coluna de arte do meio (u=424) com a primeira do canto (u=429), deslocada s linhas, diferença média
    pré-multiplicada: pedaço de baixo s=0 14.5, s=+1 1.9; de cima s=0 13.1, s=-1 2.9. No lado esquerdo
    (49 contra 53) o melhor é s=0 (6.1 e 3.9). A arte do canto direito é movida 1 linha no atlas.
  - Com as bordas UV meio texel antes da calha, o filtro bilinear não mistura os dois lados: a coluna 49
    vira 53 sem a meia transição que existe entre texels vizinhos (no azul claro de dentro: salto de
    108 para 100 em 2560x1440). A calha também tem uma cópia da coluna vizinha como enchimento (u=52 igual
    a 53, v=339 igual a 338, u=428 igual a 429), que não é arte.
- Correção (tools/gen_panel_seams.py, agora gera também src/generated/panel_atlas.inc; file.cpp
  FixPanelAtlas ao abrir o atlas): as bordas UV vão para as bordas dos texels (a última arte de um lado,
  a primeira do outro, sem as cópias de enchimento) e os texels entre elas recebem a arte vizinha do
  outro lado (o mais perto de A copia B e vice-versa), mais até 4 texels transparentes além do pedaço
  para cobrir os cruzamentos das linhas. Peças cuja borda bate melhor com deslocamento de 1..2 texels
  (erro < 35% do s=0) são movidas antes; move-se a menor. Emendas "sólidas" numa linha com calha também
  são preenchidas: "sólida" só quer dizer que algum texel do vão não é transparente (na coluna direita,
  v 339..341 é quase toda transparente, e ler meio texel dela deixava uma linha fina).
- Resultado: 2 peças movidas e 27 calhas preenchidas no group01, 18 no group03, 20 no group05 (HighRes),
  1 no group03 LowRes. Opções em 2560x1440: emendas contínuas, sem salto de tom no azul de dentro
  (105,160,204 dos dois lados). Vidro do menu principal: as linhas verticais nas emendas sumiram. Painel
  Wishes dentro do jogo: idêntico pixel a pixel. S3E_NO_SEAMFIX=1 desliga tudo.
- Fica de fora: a curva da borda muda de ângulo na emenda porque o meio é esticado e o canto não. Isso é
  da forma do 9-slice; uma simulação com escala suave no meio mudava o formato do painel e foi descartada.

## Pescaria pelo teclado: A / D / Espaço (2026-12-04)

- Problema relatado: clicar no ícone do anzol não fisga. Medido: sem sensor (s3eAccelerometerStart falha), o
  jogo mostra setas na tela e espera um arrasto para cima começando no ícone do anzol; toque simples não faz
  nada. Rótulos: "Premi la freccia..." -> "Aspetta un momento..." -> "Tiralo su!".
- O laço principal (FUN_4a120afc) lê o acelerômetro a cada quadro: GetY (lr 0x4a1216f0), GetX negado
  (lr 0x4a12170c), GetZ (lr 0x4a121724), convertidos para float e divididos por 1000.0 (constante 0x447a0000
  em 0x4a121be0). Teste: Y = +1500 por 150 ms durante "Tiralo su!" fisga o peixe mesmo com Start falhando
  (o jogo continua no modo de toque). O modo sensor (Start com sucesso) também fisga, mas tira as setas e
  troca a culinária por "sacudir o aparelho", por isso ficou desligado.
- Setas: o ícone é um quad de 4 vértices em arrays do cliente, texcoord int16 u 961..1023 v 897..959
  (atributo 5), posição int16 (atributo 0) levada à tela por g_WorldViewProjection (S3E_DRAWLOG_AT no
  minigame). Em 1280x720: esquerda em (100,319), direita em (1500,319), fora da tela. Por isso só com o mouse
  não dá para girar a vara para a direita; um toque injetado em (1500,319) gira (testado: A, D, A alternam
  a vara).
- Implementado: egl_gl.cpp FishingArrowScan acha as duas setas em glDrawArrays(count 4) e input.cpp
  FishingKey: com as duas setas desenhadas nos últimos 300 ms, A / D seguram a seta (toque no centro dela,
  solta ao soltar a tecla) e Espaço manda o pico de 150 ms em GetY. Fora da pescaria as teclas não fazem
  nada a mais. Autotap ganhou `T@keyNOME,MS` (segura uma tecla SDL por MS ms) para testar isso.
- Teste: dois saves na pesca, A/D giram a vara, Espaço em "Tiralo su!" dá "L'abilità del tuo Sim è
  aumentata". Um único Espaço antes de "Tiralo su!"
  encerra a pesca sem peixe ("Non hai accresciuto la tua abilità"), como o puxão cedo demais no celular.

## Dois dedos: testado, o jogo não reage (2026-12-05)

- Registro de callbacks do boot até a casa (S3E_LOG=debug, save do usuário): Pointer 0 (0x4a11e93c) e
  Pointer 1 (0x4a11e8e4) apenas; nenhum TOUCH_EVENT / TOUCH_MOTION_EVENT (2 / 3), e s3ePointerGetInt /
  GetTouch* nem são importados. Ou seja, o jogo não tem canal para um segundo dedo.
- Teste pelo único canal (autotap novo T@pdown / T@pmove / T@pup, eventos crus): segundo pdown com o
  primeiro ainda apertado e os movimentos dos dois dedos intercalados. Giro (dedo 2 em arco de 90 graus em
  volta do dedo 1) e pinça (dedos se afastando 400 px): câmera parada nos dois. Controle: arrasto de um
  dedo de 200 px move a câmera (run/sweep1..3).
- O "Toque a câmera com dois dedos e mova-os para girar a câmera" da ajuda em pt_BR não corresponde ao
  jogo; en/fr/it/de/es mandam usar o botão de giro na tela.

## Varredura geral, ações de porta, telefone, rádio/TV e o simsdata.bin (2026-12-05)

Retomada: os itens "Pendente" desta seção são a fila de trabalho. Ordem combinada com o usuário no fim:
decifrar o simsdata.bin primeiro (destrava o proxy de lojas e a ação nova no rádio).

### Varredura (logs, textos, imports)
- 241 execuções em run/: os únicos crashes (run/opt10, opt11 em 0x4a034950; lang_all_langPptBR em
  0x4a0453b0) são de experimentos já corrigidos/documentados (string 1256 e all_lang+ptBR).
- Imports não-GL do jogo: só s3eAccelerometer*, Audio, Compression, Config, Debug, Device, ExtGetHash,
  File, Free/Malloc/Realloc, GL*, Keyboard, Memory, Pointer (GetX/GetY/Register/SetInt/Update), Socket
  (Close), Sound, Surface, Timer. Todos com HLE. Nada de câmera, loja, vibração ou multitoque. Textos de
  loja / foto / importar Sim / "Biblioteca Musical" são sobras da versão iPhone (não verificado se há código).
- Minigames e o que pedem (strings_generic.bin en): pesca (inclinar/puxão; feito: A/D/Espaço), culinária
  ("sacudir o aparelho"; sem sensor: "mova o dedo na tela"), conserto (arrastar peças), limpeza (esfregar).
  Culinária/conserto/limpeza NÃO testados: a casa do save do usuário não tem fogão e só tem §149.

### Bugs achados (pendentes)
1. Idioma por posição: o save guarda o índice no menu de idiomas. Com `ptbr = 1` a lista é English,
   Español, Português; sem ele é English, Français, Italiano, Deutsch, Español. Quem escolheu Português e
   roda sem ptbr abre em italiano (foi o que fez os testes do autotap rodarem em italiano; nav.sh agora
   passa --ptbr 1).
2. Seta direita da pescaria desenhada fora da tela em 16:9 (x 1436..1564 a 1280x720): só o D alcança.

### QoL pendentes
- Roda do mouse: barra de zoom (lado direito), listas e o catálogo de compra (carrossel horizontal, 1 item
  por arrasto; ~10 arrastos para percorrer Cozinha).
- Ajuda de câmera em pt_BR: "Toque a câmera com dois dedos..." -> trocar pela frase do botão de giro.

### Ações de porta (testado no save do usuário, casa de Nina, qua 14h)
- Porta de outra casa: Bater (0x164 = string 356), Invadir (0x165 = 357), Andar até. "A porta está
  trancada!" (0x166) é o estado 0x2e nos handlers de resultado de ação 0x4a058fd0 / 0x4a059cf8.
- Bater: bate e espera, ninguém atendeu. Invadir: abre a porta e o Sim fica parado na soleira (>40 min de
  jogo). Pendente: saber se é regra (dono fora de casa) ou bug; testar com o dono em casa.
- Rota de navegação (1280x720, save do usuário): 22000@880,360;26000@427,300;38000@1215,670 (●●●);
  41000@1025,425 (cidade); 47000@735,470 (confirma); 62000@440,200 (Casa de Nina); 65000@905,243
  (Visitar); 70000/75000@735,472 (confirma); ~100000 no lote; porta em 310,180.

### Telefone, lojas e fila de ações
- Telefone de parede: Chamar para conversar, Convidar, Procurar emprego, Andar até. Não compra nada.
  Strings 343-347 incluem "Upgrade house..." e "Buy furniture..." (não aparecem no menu).
- Lojas: Lj. de Passatempos (Ir às Compras: kits pesca/limpeza/reparo, regador, fertilizante, sementes),
  Mercado Tend-tudo, Bistrô Corso (Comprar Receitas / Comida para Casa), Concessionária, Casa de Penhores.
  Strings 230-259 e 362-371.
- Pedido do usuário: proxy do telefone para todas as lojas (opção por loja que abre a tela da loja sem
  viajar). Precisa: tabela de ações por objeto (simsdata.bin) + o código da ação "Shop" (patch).
- Fila de ações: limite não encontrado. Teste com 6 ações falhou (a câmera segue o Sim e os toques erram).
  Pedido: dobrar/triplicar. Procurar o limite no código.

### Dois dedos: ver seção "Dois dedos: testado, o jogo não reage".

### Rádio e TV (viabilidade, pedido do usuário)
- Rádio: o som toca audio/bgm_stereo_{classical_divert,electro_born,indie_catmouse,kids_nimbo,latin_salsa,
  pop_ramooned}.mp3 via s3eAudioPlay (log + strings no binário). Plano aceito em princípio: pasta
  `musicas` ao lado do exe + opção no F10 (do jogo / minhas / misturar; subpastas por estação). Menu
  próprio dentro do rádio só depois da tabela de ações.
- TV: texture_fx_tv_screen.m3g = Image2D 256x256 RGB (formato 99; antes anotado como RGBA, errado), 4 colunas x 8 linhas de quadros 64x32 (canais);
  object_tv_*.m3g trocam a UV. Viável: substituir a textura por frames de vídeo (decodificar no host, p.ex.
  Media Foundation), inclusive em resolução maior. Som do vídeo: trocar sfx_tv_action/comedy.raw, difícil.

### simsdata.bin (22030 bytes) — leitor encontrado
- Aberto por `/bin/simsdata.bin` via o carregador genérico 0x4a0274c0 (lr do open 0x4a186284).
- Parser: FUN_4a0d4ce4 (0x4a0d4ce4-0x4a0d889c, ~2345 linhas decompiladas, 121 chamadas de leitura) e
  FUN_4a0dabac. Achado com S3E_LOG_READS=1 S3E_OPEN_BT=simsdata (backtrace em cada leitura).
- Primitivas, todas BIG-ENDIAN: 0x4a023d04 / 0x4a023fcc byte, 0x4a024310 u16, 0x4a0241a4 u32,
  0x4a024068 bloco. (A leitura anterior com '<H' estava com a ordem de bytes errada.)
- Plano: tools/simsdata_dump.py repetindo a sequência de leituras do parser, com o endereço de cada campo
  como evidência; critério de pronto = terminar exatamente no byte 22030.
- Descompilação completa (5005 funções): `PROJ=s3e tools/ghidra_decomp.sh sims3_image.bin <out> all`
  (~6 min; 8,6 MB). Não versionada (fica em tmp do job).

### Camadas de modificação (resumo dado ao usuário)
dados (simsdata/simsui/anim*/soundevents/color/image/minigame_repairing_board .bin; strings) -> código ARM
(comportamento; patches em game_patches.cpp) -> arte e som (.m3g, mp3, raw) -> port (troca no caminho:
arquivos, texturas GL, áudio, entrada, menus próprios). Próximos: simsdata.bin, funções das ações, outros
.bin, formato do save sim3dat0.

### Ferramentas novas nesta sessão
- Autotap: T@keyNOME,MS; T@pdown/T@pmove/T@pup X,Y (eventos crus).
- file.cpp: lr no log de open de membro do .dz; S3E_OPEN_BT=<trecho do nome> faz backtrace no open e
  (com S3E_LOG_READS=1) em cada leitura; o log de leitura mostra o lr.
- Saves: backup do usuário em %APPDATA%\Sims3Port_backup_20261205_144828 (restaurado) e o save do teste
  limpo em %APPDATA%\Sims3Port_teste_limpo_20261205.

## Modding, Camada 1: dados (docs/MODDING_GOAL.md) — 2026-12-05

Infra:
- `S3E_OVERRIDE=<dir>` (file.cpp OverrideRead/MemberRead): serve `<dir>/<caminho do membro>` no lugar do
  membro do res.dz, no open, no tamanho (s3eFileGetFileInt) e no FileReadAll do áudio. Só vale para
  caminhos que existem no .dz. Log: `override: <membro> <- <arquivo>`. Base do teste em jogo de cada formato.
- `tools/smoke.sh SAVE_DIR [OUT]`: boot -> casa -> "..." -> Salvar e Sair -> confirma -> novo processo ->
  carrega -> casa. PASS exige o sim3dat0 regravado e as 3 capturas. Rodar depois de cada mudança no port.
- Dados de bin/ e l10n/ são idênticos no HighRes e no LowRes (SHA-1 de todos os membros não-arte).

### simsdata.bin — liberado
- Spec: docs/formats/simsdata.md. Ferramenta: tools/simsdata.py (extract/pack/roundtrip).
- 24 seções: 14 do leitor 0x4a0d4ce4, 8 de 0x4a0eac98, 1 de 0x4a0e7940; termina no byte 22030.
- Campos ref = índice na tabela de ids estática 0x4a1c4194 (1736 entradas); ids >= 0x800 são strings.
- Ida e volta idêntica. Teste em jogo: T5.w (retângulo no atlas do piso) trocado -> piso e gramado roxos.

### strings_generic.bin / strings_hdr.bin — liberados
- Spec: docs/formats/strings.md. Ferramenta: tools/strings.py. Leitores 0x4a041d38 (generic, u16 LE + linhas
  '
', sem checar limite) e 0x4a0452b0 (hdr, magia «Strings», str u16 BE, u32 BE contagem).
- Ida e volta idêntica nos 12 arquivos. Em jogo: "Jogar (mod)", "Objetivos (mod)", "Português (mod)",
  "Idioma (hdr)".

### Os .bin pequenos — tools/bindata.py (um esquema por arquivo)
- Ferramenta única extract/pack/roundtrip para anim2d, anim3d, animdata, color, image, simsui, soundevents,
  minigame_repairing_board_0. Ida e volta: os 8 idênticos byte a byte.
- Specs em docs/formats/<nome>.md; ligações entre arquivos em docs/formats/xrefs.md.
- Testes em jogo (S3E_OVERRIDE):
  - anim2d: kind 1 -> 3 deixa os sprites do menu/HUD opacos (caixas pretas).
  - anim3d: b = a+1 em todos os registros -> geladeira e Sim em outra pose (intervalo de quadros).
  - animdata: grupo 9 = texto "-§10" do lanche; ms 200 -> 1000 faz o avanço de item (lr 0x4a00113c no
    probe 0x4a0046bc) cair de 7 para 1 nos mesmos 91 quadros. Medido por log, sem mudança visível.
  - simsui: table_47c = atlas texture_quad_* por máscara de cena; group01 fora da máscara 1 -> painéis
    brancos no menu e no HUD.
  - soundevents: events[].sound = 14 -> todos os sons viram sfx_event_wedding_1.raw (89436 amostras no log
    de s3eSoundChannelPlay com S3E_LOG=debug); = 0 -> nenhum som.
  - minigame_repairing_board_0: lido ao carregar o save; probe 0x4a0ab314 mostra o u32 trocado (0x1234).
    `a` = nível mínimo do tabuleiro. O minigame não foi aberto.
  - minigame_repairing_board_0: S3E_MINIGAME_TEST=2 (game_patches.cpp, desligado sem a variável) abre o
    conserto elétrico no pagamento do lanche (FUN_4a0a9d50(mundo, 2, objeto), caso 0xf de FUN_4a055e70).
    Tabuleiros trocados pelo 9 -> placa com 6 componentes. Port: a tela do minigame mostra faixas de lixo
    gráfico em cima e embaixo (texto/fundo da UI), ainda não investigado.
  - image: vazio; o leitor abre e fecha sem ler (probes 0x4a0051c4/0x4a0051d4), 64 bytes de lixo não mudam nada.
  - color: paleta de 100 RGB, só usada pelo op 10 do animdata (grupos 7/8, índice 64). Grupos 7/8 só tocam na
    sobreposição tipo 10 de fim de ação social. Gancho de pesquisa S3E_FX_TEST=<grupo> (game_patches.cpp,
    desligado sem a variável) cria essa sobreposição junto com o "-§10" do lanche: grupo 7 = estrela de 8
    linhas (op 8) sobre o sim, verde (entrada 64); com a entrada 64 em (255,0,0) a estrela fica vermelha.
    Atenção: `ms` do animdata é s16 (60000 vira negativo e o item acaba na hora).
- fonts/fonts.group.bin: grupo compilado do Marmalade, decodificado até as páginas das fontes
  (tools/fontgroup.py, PNG por página, ida e volta idêntica). Hashes = djb2 do nome em minúsculas (pista:
  tópico do reshax.com sobre .group.bin com arquivos dc3c2177/8081e087). Teste: alfa invertido nas 19
  páginas -> texto em negativo no menu e no HUD. Glifos em <fonte>/glyphs.json (faixas de caracteres, adv/w/x/y
  em campos de bits de 80 bits); teste: 'a'<->'o' trocados -> "Inicior Jaga" no menu. O byte de
  formato é CIwImage::Format: 0x24 = PALETTE4_ABGR_4444, 5 = RGBA_4444 (ordem do enum na doc do SDK; a doc
  do Marmalade só está acessível pelo Wayback Machine, via curl em web.archive.org/web/2015id_/...).
- Inventário do res.dz (docs/formats/inventory.md): 679 membros = 22 .bin (todos com spec e ida e volta),
  287 .m3g, 289 .png, 81 .raw (Camada 2). color sem gancho: falta save com Sim visitante (telefone não serve).
- Cadeia ação -> animação -> som medida no lanche (docs/formats/xrefs.md): FUN_4a052d60(sim, id) ->
  FUN_4a0e3208 -> registro anim3d (0x36 -> 64); FUN_4a04ef78(sim, 0x46) -> soundevents[70] -> sfx_eating.
  Teste: events[70].sound = 14 toca o som do casamento ao comer. S3E_LOG=debug agora mostra o lr de cada
  s3eSoundChannelPlay. Falta (Camada 5): tabela completa interação -> id de animação/evento.

- 2026-12-05: minigame de conserto testado sem gancho (menu Reparar do rádio quebrado, save do usuário com Repair kit; ver docs/formats/minigame_repairing_board_0.md). color.bin: aguardando o usuário reconvidar o visitante com run/visit/start.cmd (color.bin com a entrada 64 vermelha, probes em 0x4a003dd4/0x4a004344 no err.txt).

- 2026-12-05: color.bin: gatilho dos grupos 7/8 não achado no jogo normal (provavelmente sem uso); usuário decidiu parar a busca e ficar com o teste do gancho S3E_FX_TEST. Detalhes e o crash do animdata ampliado em docs/formats/color.md.

## Modding, Camada 4: carregador de mods (docs/MODDING.md) — 2026-12-05
- src/mods.cpp + src/mods.h + src/json.h + src/s3e_mod_api.h. Pasta `mods/` ao lado do exe (`--mods DIR`
  ou `mods =` no ini). Formatos e API em docs/MODDING.md; exemplos em mods/examples (testar com
  `--mods mods/examples`).
- Patches antigos migrados para patches declarativos (endereço + orig + new, recusa se não bater):
  mods embutidos `port-core` (screen-fade-dt, hud-counter-step, options-port-row, options-port-tap) e
  `pawn-shop` (segue `pawnshop` do ini). Tabela kPatches antiga removida de game_patches.cpp.
- Linhas novas nas Opções do jogo (add_option): a lista é um buffer fixo de 10 palavras (11 com
  Idioma) alocado no topo de 0x4a08b494, já cheio com as 4 linhas do jogo + a do port. Sem aumentar,
  a 1ª linha de mod corrompia o heap (crash pc=0 voltando a 0x4a08bccc). Patches `options-list-room`
  (0x4a08b4bc: mov r4,#0x28 / mov r7,#10 -> 0x48 / 18) e `options-list-room-lang` (0x4a08d768:
  0x2c / 11 -> 0x4c / 19): até 8 linhas de mod.
- Textos de mods (add_string) entram nos índices 1257+; AddPortStrings atualiza a contagem e a
  consulta de tamanho (prop 4) já inclui esses textos (sem isso: crash em 0x4a034950, como na string 1256).
- Evidência (run/data1, save do usuário, --mods mods/examples):
  - sobreposição: `override: sounds/sfx_eating.raw <- ...beep-eating... (26460 bytes)` ao comer;
  - dados: botão do menu principal mostra "Jogar (com mods)" (captura); `bin/simsdata.bin: 2 byte(s) em
    16035` (preço do Repair kit 200 -> 100; não conferido na loja);
  - código: `no-breakdowns aplicado em 0x4a04da8c`; mod com orig errado: `wrong-orig: o código em
    0x4a0c4b24 não é o esperado ...; patch recusado` (log e linha vermelha no menu);
  - hook C++: `compra de 10 ignorada (dinheiro continua 149)` e HUD em §149 depois do lanche (sem o mod
    §139); linha "Mod: +§1000" aparece nas Opções do jogo (captura com rolagem);
  - host: estação latin_salsa -> `game:audio/bgm_loading_1.mp3` ao ligar o Som Barato; tecla Q chega
    como `SDL Escape` e fecha o menu do rádio;
  - menu: F10 -> Mods lista 7 mods, conflito de arquivo (laranja), dependência ausente e patch recusado
    (vermelho); reordenar/desligar grava mods/mods.json.
  - smoke test PASS.
- Pendências:
  - vídeo da TV: a imagem é o atlas texture_fx_tv_screen.m3g (quadros 64x32, ver seção da varredura).
    Trocar a imagem estática já funciona por `files/`; vídeo de verdade precisa decodificar no host e
    reenviar a textura a cada quadro. Não implementado.
  - registrar ações novas de Sim (menu de interação) precisa do mapa de funções da Camada 5.
  - patch de dados por registro (JSON com tabela/campo do simsdata) em vez de offset: depende de
    tools/simsdata.py gravar o arquivo de volta; hoje é por offset com `expect`.
  - Lua: não incluído; a DLL pode embutir um interpretador (docs/MODDING.md).
  - "+§1000" e o preço da loja não foram tocados em jogo (só o log da opção registrada).
- Rádio com músicas próprias (testado com som pelo usuário, mod de teste fora do repo): "Próxima música"
  troca de estação (outro bgm_stereo_*.mp3); a posição na lista agora é por lista e não por estação, então
  uma pasta para as seis estações avança a cada clique. Limite: DecodeMp3 decodifica o arquivo inteiro na
  memória; um MP3 de 63 min falhou ("MP3 decode failed"), 21 min funcionou. Pendência: tocar em streaming.

## Vídeo na TV (host.json "tv") — 2026-12-06
- src/hle/tv_video.cpp (Media Foundation, thread de decodificação) + glTexImage2D manual em egl_gl.cpp
  (tools/gen_gl.py MANUAL). Docs em docs/MODDING.md.
- O atlas da TV é enviado à GPU só quando a TV liga (GL_RGB / GL_UNSIGNED_BYTE, igual aos bytes do .m3g);
  as texturas 256x256 enviadas ao carregar o lote são outras (565, ex.: rosto do Sim). Reconhecimento por
  comparação com os pixels lidos do arquivo.
- Defeito achado: o decodificador H.264 entrega linhas de 864 px para um vídeo de 854 (3456 bytes);
  usar MF_MT_DEFAULT_STRIDE (3416) gerava faixas diagonais. Linha = tamanho do buffer / altura.
- Filtro "tv_filter" (padrão ligado), medido nos canais do jogo: 64x32, linha sim/linha não ~16% mais
  escura, bordas a ~55%, cores lavadas e azuladas. Aprovado pelo usuário em jogo.
- Som do vídeo = fonte extra do mixer (AudioExtra*), relógio do vídeo; a música do jogo pausa enquanto
  ela toca (pedido do usuário). "TV ligada" = a textura foi desenhada nos últimos 400 ms, então o vídeo
  pausa quando a TV sai da tela. Testado pelo usuário com um clipe do YouTube (fora do repo).
- Pesquisa: S3E_TV_DEBUG=1 (log dos envios de textura + quadro e captura) e S3E_TV_SELFTEST=<vídeo>
  (decodifica ~4 s e grava tv_frame.rgb sem abrir o jogo).
- Smoke test: uma falha intermitente vista (o Sim foi ver TV sozinho na hora do toque no menu "..."); a
  repetição passou.
