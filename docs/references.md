# Referências (Fase 0.5)

Clonadas em `refs/` (fora do git). Commit clonado entre parênteses. Pesquisa feita em 2026-12-03.

| Projeto | O que faz | Estado | Licença | Ling. | Aproveitamento |
|---|---|---|---|---|---|
| [OlhaGatito/The-Sims-3-Android-port](https://github.com/OlhaGatito/The-Sims-3-Android-port) (8aa4a53) — espelho idêntico em [fabriciodutra649-bot/The-Sims-3-Android-port](https://github.com/fabriciodutra649-bot/The-Sims-3-Android-port) | Loader nativo **deste mesmo jogo** para Linux ARMv7 (handhelds muOS/PortMaster). Descompacta o .s3e (LZMA), mapeia XE3U no endereço base original, resolve imports para funções C do host, executa ARM nativamente. HLE S3E em C: `s3e_runtime.c`, `s3e_file.c`, `s3e_gl.c`, `s3e_audio.c`(ALSA), `s3e_input.c`, `s3e_config.c`, `derbh.c` (DTRZ). | Ativo (out/2026), afirma "jogável em muOS sem falhas" | MIT | C | **Fonte principal de conhecimento HLE específico do Sims 3**: quais imports importam, valores de propriedades, quirks do jogo, formato DTRZ, áudio. Não dá para usar direto: roda ARM nativo (ponteiro guest = ponteiro host, ABI softfp). |
| [OlhaGatito/need-for-speed-shift-Android-Port](https://github.com/OlhaGatito/need-for-speed-shift-Android-Port) (8a28421) | Mesmo loader adaptado a NFS Shift (outro jogo Marmalade). Mostra imports chamados por "thunk direto" (slot `b .` = 0xEAFFFFFE executado como código). | Ativo | MIT | C | Casos alternativos de import; comparar. |
| [LeithSilver/mgsm](https://github.com/LeithSilver/mgsm) (4e6d91c) | Port nativo de *Metal Gear Solid Mobile* (Ideaworks3D, N-Gage) — binário **XE3U/S3E** rodando em **Unicorn** no Windows (também dynarmic e nativo em 3DS/Vita). HLE do runtime S3E em `runtime.cpp`, GLES1, heap guest, VFS, SDL3. | Ativo (out/2026) | GPL-2.0+ (por causa do Unicorn) | C++17 | **Referência de arquitetura**: interface `Cpu` (Unicorn/dynarmic/nativo), trampolins `SVC #idx; BX LR` por import, leitura de args AAPCS, heap guest, loader XE3U (`loader.cpp`). Versão antiga do S3E (GLES1, Symbian), então a API difere. |
| [knot126/S3ELoader](https://codeberg.org/knot126/S3ELoader) (bf5058d) | Loader de S3E para Ghidra (protótipo Java). | Parado (2024) | MIT | Java | Interpretação do header/fixups para cruzar com a nossa. |
| [knot126/Marmalade-Modding](https://github.com/knot126/Marmalade-Modding) (ddad722) | `dump_s3e.py` (header/config/relocs), `dzextract.py` (DTRZ parcial), `docs/Dzip format.md`, `disable_sig_check.py`. | Parado (2025) | MIT | Python | Doc do formato DTRZ; dump de header. |
| [yogiags56/resident-evil-degeneration-arm64](https://github.com/yogiags56/resident-evil-degeneration-arm64) (27657f1) | Pesquisa de port de RE: Degeneration (Marmalade) para ARM64 Android. Extrator DTRZ Python verificado (`tools/dtrz_extract.py`), parser de fixups XE3U, dispatcher AAPCS32. | Ativo, não boota o jogo | MIT | Python/C | Extrator DTRZ testado; prova que `s3eFileRead` retorna nº de itens. |
| [timskillman/Marmalade_SDL2](https://github.com/timskillman/Marmalade_SDL2) (bb4a288) | Subconjunto da API Marmalade (s3e/IwGx/Iw2D) reimplementado em SDL2 para recompilar código-fonte. | Abandonado (2017) | MIT | C++ | `include/s3e.h`, `s3eTypes.h`: enums (S3E_SURFACE_*, etc.) parcialmente. |
| Marmalade docs: [dzip and Derbh](http://docs.marmalade.shop/display/MD/dzip+and+Derbh) | Documentação oficial (espelho) do dzip/derbh. | — | — | — | Semântica do derbh. |
| [XDA: How to open .dz (DTRZ)](https://xdaforums.com/t/q-how-to-open-dz-dtrz-files.3089949/), [ZenHAX: s3e file extracting](https://www.zenhax.com/viewtopic.php@t=14791.html), [knot126/Marmalade-Modding#4](https://github.com/knot126/Marmalade-Modding/issues/4) | Discussões de fórum sobre DZ/S3E. | — | — | — | Contexto apenas. |

Não encontrado: headers oficiais completos do SDK Marmalade (s3e*.h) publicamente. Enums serão
inferidos do `libs3e_android.so` e das referências acima (Sims3 loader + mgsm já mapearam vários).

## Decisão (ver NOTES.md)
Não há projeto que rode **este .s3e no Windows x64**. Os dois mais próximos cobrem metades diferentes:
- mgsm = arquitetura certa (Unicorn em Windows, XE3U, HLE por SVC), jogo/versão de S3E diferentes.
- Sims3 Linux loader = jogo certo, HLE correto para este binário, mas execução nativa ARM.

Plano: projeto novo em C++ com a **arquitetura do mgsm** (interface Cpu + backend Unicorn, trampolins
SVC, memória guest plana) e o **conhecimento HLE do loader Sims3** portado para o modelo de memória
emulada. Licença do projeto: GPL-2.0-or-later (obrigatória ao linkar Unicorn; compatível com o código
MIT/GPL reaproveitado, com atribuição em cada arquivo derivado).
