#!/usr/bin/env python3
"""Generate the import inventory (docs/api-inventory.md) and the C++ import table
(src/generated/imports.inc) from the .s3e's import list + signatures.

  gen_api.py "apk/assets/The Sims 3.s3e"

Signature sources:
  gl*/egl*  Khronos headers in refs/khronos (gl32.h = GLES 3.2, gl.h = GLES 1.x, egl.h)
  s3e*      S3E table below (Marmalade API; cross-checked with the Sims 3 Linux loader, refs/)

Arg kind letters (guest AAPCS soft-float, every arg is one 32-bit slot unless noted):
  i int32  u uint32  p pointer  s const char*  f float (raw bits)  x GLfixed  l 64-bit (aligned pair)
Return kinds: v void, i/u/p/f/x as above, l 64-bit in r0:r1.
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import s3e_dump  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# name: (ret, args, module, priority, note)
#   priority: boot | game | ignore
S3E = {
    # memory
    's3eMallocBase': ('p', 'u', 'Memory', 'boot', 'malloc do heap guest'),
    's3eReallocBase': ('p', 'pu', 'Memory', 'boot', ''),
    's3eFreeBase': ('v', 'p', 'Memory', 'boot', ''),
    's3eMemoryHeapCreate': ('i', 'u', 'Memory', 'boot', 'cria heap N (MemSizeN do ICF)'),
    's3eMemorySetUserMemMgr': ('i', 'p', 'Memory', 'boot', 'struct de callbacks malloc/realloc/free do jogo'),
    's3eMemoryGetInt': ('i', 'u', 'Memory', 'boot', 'S3E_MEMORY_SIZE/FREE/USED/LFB/HEAP'),
    's3eMemorySetInt': ('i', 'ui', 'Memory', 'boot', 'S3E_MEMORY_HEAP = heap ativo'),
    # device
    's3eDeviceGetInt': ('i', 'u', 'Device', 'boot', 'OS, arch, mem, idioma...'),
    's3eDeviceSetInt': ('i', 'ui', 'Device', 'game', 'backlight etc.'),
    's3eDeviceGetString': ('s', 'u', 'Device', 'boot', 'ponteiro para string em memória guest'),
    's3eDeviceYield': ('v', 'i', 'Device', 'boot', 'bombeia eventos SDL'),
    's3eDeviceYieldUntilEvent': ('v', 'i', 'Device', 'boot', ''),
    's3eDeviceCheckQuitRequest': ('i', '', 'Device', 'boot', ''),
    's3eDeviceRequestQuit': ('v', '', 'Device', 'game', ''),
    's3eDeviceRegister': ('i', 'upp', 'Device', 'boot', 'callbacks pause/unpause/exit (chamados no guest)'),
    's3eDeviceUnRegister': ('i', 'up', 'Device', 'boot', ''),
    's3eDeviceExit': ('v', 'i', 'Device', 'game', 'encerra o processo'),
    's3eDeviceAbort': ('v', '', 'Device', 'game', ''),
    # surface / GL
    's3eSurfaceGetInt': ('i', 'u', 'Surface', 'boot', 'WIDTH/HEIGHT/PITCH/PIXEL_TYPE/BLIT_DIRECTION...'),
    's3eSurfacePtr': ('p', '', 'Surface', 'boot', 'framebuffer de software (splash do loader)'),
    's3eSurfaceShow': ('v', '', 'Surface', 'boot', ''),
    's3eSurfaceSetup': ('i', 'iiip', 'Surface', 'game', ''),
    's3eSurfaceRegister': ('i', 'upp', 'Surface', 'boot', 'S3E_SURFACE_SCREENSIZE (resize/rotação)'),
    's3eSurfaceUnRegister': ('i', 'up', 'Surface', 'boot', ''),
    's3eGLGetInt': ('i', 'u', 'GL', 'boot', 'S3E_GL_VERSION / MUST_SUSPEND...'),
    's3eGLGetNativeWindow': ('p', '', 'GL', 'boot', 'handle opaco p/ eglCreateWindowSurface'),
    's3eGLRegister': ('i', 'upp', 'GL', 'boot', 'suspend/resume do contexto'),
    's3eGLUnRegister': ('i', 'up', 'GL', 'boot', ''),
    # file
    's3eFileOpen': ('p', 'ss', 'File', 'boot', 'mapeia ram://, rom://, raiz; monta res.dz (derbh)'),
    's3eFileOpenFromMemory': ('p', 'pu', 'File', 'boot', ''),
    's3eFileClose': ('i', 'p', 'File', 'boot', ''),
    's3eFileRead': ('u', 'uuup', 'File', 'boot', 'retorna nº de ITENS lidos'),
    's3eFileWrite': ('u', 'puup', 'File', 'game', 'saves'),
    's3eFileGetChar': ('i', 'p', 'File', 'boot', ''),
    's3eFileSeek': ('i', 'pii', 'File', 'boot', 'S3E_FILESEEK_SET/CUR/END'),
    's3eFileTell': ('i', 'p', 'File', 'boot', ''),
    's3eFileGetSize': ('i', 'p', 'File', 'boot', ''),
    's3eFileCheckExists': ('i', 's', 'File', 'boot', ''),
    's3eFileGetError': ('i', '', 'File', 'boot', ''),
    's3eFileGetFileInt': ('l', 'su', 'File', 'game', 'S3E_FILE_ISFILE/ISDIR/SIZE/MODIFIED_DATE (int64)'),
    's3eFileMakeDirectory': ('i', 's', 'File', 'game', 'pasta de saves'),
    's3eFileAddUserFileSys': ('i', 'p', 'File', 'boot', 'derbh registra o FS do res.dz (struct de callbacks)'),
    # compression (derbh)
    's3eCompressionDecomp': ('i', 'pupp', 'Compression', 'boot', '(src,len,&dst,&dstlen,type) — 5º arg na pilha'),
    's3eCompressionDecompInit': ('p', 'u', 'Compression', 'boot', 'contexto de streaming (LZMA/zlib)'),
    's3eCompressionDecompRead': ('i', 'ppupp', 'Compression', 'boot', ''),
    's3eCompressionDecompFinal': ('i', 'p', 'Compression', 'boot', ''),
    # config
    's3eConfigGetInt': ('i', 'ssp', 'Config', 'boot', 'lê app.icf'),
    's3eConfigGetString': ('i', 'ssp', 'Config', 'boot', 'out buffer S3E_CONFIG_STRING_MAX=128'),
    # timer
    's3eTimerGetMs': ('l', '', 'Timer', 'boot', 'uint64 ms'),
    's3eTimerGetUTC': ('l', '', 'Timer', 'boot', 'uint64 ms desde epoch'),
    's3eTimerGetLocaltimeOffset': ('l', 'p', 'Timer', 'game', ''),
    's3eTimerSetTimer': ('i', 'upp', 'Timer', 'game', 'callback guest'),
    # pointer / keyboard / accel
    's3ePointerUpdate': ('v', '', 'Pointer', 'boot', ''),
    's3ePointerGetX': ('i', '', 'Pointer', 'game', ''),
    's3ePointerGetY': ('i', '', 'Pointer', 'game', ''),
    's3ePointerRegister': ('i', 'upp', 'Pointer', 'game', 'BUTTON/MOTION/TOUCH/TOUCH_MOTION'),
    's3ePointerSetInt': ('i', 'ui', 'Pointer', 'game', ''),
    's3eKeyboardGetState': ('i', 'u', 'Keyboard', 'game', 'Back = Esc'),
    's3eKeyboardSetInt': ('i', 'ui', 'Keyboard', 'game', ''),
    's3eKeyboardRegister': ('i', 'upp', 'Keyboard', 'game', ''),
    's3eAccelerometerStart': ('i', '', 'Accelerometer', 'ignore', 'retornar erro/sem sensor'),
    's3eAccelerometerStop': ('i', '', 'Accelerometer', 'ignore', ''),
    's3eAccelerometerGetX': ('i', '', 'Accelerometer', 'ignore', ''),
    's3eAccelerometerGetY': ('i', '', 'Accelerometer', 'ignore', ''),
    's3eAccelerometerGetZ': ('i', '', 'Accelerometer', 'ignore', ''),
    's3eAccelerometerGetInt': ('i', 'u', 'Accelerometer', 'ignore', ''),
    # sound / audio
    's3eSoundGetInt': ('i', 'u', 'Sound', 'game', 'NUM_CHANNELS, OUTPUT_FREQ...'),
    's3eSoundGetFreeChannel': ('i', '', 'Sound', 'game', ''),
    's3eSoundChannelPlay': ('i', 'ipii', 'Sound', 'game', '(ch, int16* samples, nsamples, repeat, loopfrom) — 5º na pilha'),
    's3eSoundChannelStop': ('i', 'i', 'Sound', 'game', ''),
    's3eSoundChannelSetInt': ('i', 'iui', 'Sound', 'game', 'VOLUME/PITCH'),
    's3eSoundChannelUnRegister': ('i', 'iu', 'Sound', 'game', ''),
    's3eAudioPlay': ('i', 'su', 'Audio', 'game', 'MP3 do OBB (audio/*.mp3)'),
    's3eAudioStop': ('v', '', 'Audio', 'game', ''),
    's3eAudioPause': ('i', '', 'Audio', 'game', ''),
    's3eAudioResume': ('i', '', 'Audio', 'game', ''),
    's3eAudioGetInt': ('i', 'u', 'Audio', 'game', ''),
    's3eAudioSetInt': ('i', 'ui', 'Audio', 'game', ''),
    's3eAudioIsCodecSupported': ('i', 'u', 'Audio', 'game', ''),
    # debug
    's3eDebugIsDebuggerPresent': ('i', '', 'Debug', 'boot', 'retorna 0'),
    's3eDebugGetInt': ('i', 'u', 'Debug', 'boot', ''),
    's3eDebugTraceLine': ('v', 's', 'Debug', 'boot', 'log'),
    's3eDebugOutputString': ('v', 's', 'Debug', 'boot', 'log'),
    's3eDebugPrint': ('v', 'iisi', 'Debug', 'ignore', '(x,y,str,wrap)'),
    's3eDebugErrorShow': ('i', 'us', 'Debug', 'boot', 'log + continuar'),
    's3eDebugAssertShow': ('i', 'us', 'Debug', 'boot', 'log + ignorar'),
    # ext / misc
    's3eExtGetHash': ('i', 'upi', 'Ext', 'boot', 'extensões EDK (licença EA, ads, billing): retornar falha'),
    's3eSocketClose': ('i', 'p', 'Socket', 'ignore', 'rede'),
}

C_TYPE_KIND = [
    (r'\*', 'p'),
    (r'\b(GLfloat|GLclampf)\b', 'f'),
    (r'\b(GLfixed|GLclampx)\b', 'x'),
    (r'\b(GLint64|GLuint64|EGLTime|EGLuint64KHR)\b', 'l'),
    (r'\b(GLuint|GLenum|GLbitfield|EGLenum)\b', 'u'),
    (r'\bvoid\b', 'v'),
]


def kind_of(ctype, name=''):
    ctype = ctype.strip()
    if 'GLchar' in ctype and ctype.count('*') == 1 and 'const' in ctype:
        return 's'
    if re.search(r'\bEGL(Display|Config|Surface|Context|ClientBuffer|Sync|Image)\b|EGLNative\w+Type', ctype):
        return 'p'
    for pat, k in C_TYPE_KIND:
        if re.search(pat, ctype):
            return k
    return 'i'


def parse_header(path, prefix_re):
    sigs = {}
    text = open(path, encoding='utf-8').read()
    for m in re.finditer(prefix_re + r'\s+(.+?)\s*(?:GL_APIENTRY|EGLAPIENTRY|APIENTRY)\s+(\w+)\s*\(([^)]*)\)\s*;',
                         text, re.S):
        ret, name, args = m.group(1), m.group(2), m.group(3)
        ret = ret.replace('GL_APICALL', '').replace('GL_API', '').replace('EGLAPI', '').strip()
        rk = kind_of(ret)
        if ret.strip() == 'void':
            rk = 'v'
        aks = ''
        args = args.strip()
        if args and args != 'void':
            for a in args.split(','):
                a = a.strip()
                # strip parameter name
                t = re.sub(r'\w+\s*$', '', a) if re.search(r'[\w\*]\s+\w+\s*$', a) or '*' in a else a
                aks += kind_of(t or a)
        sigs[name] = (rk, aks, ret + ' ' + name + '(' + ' '.join(args.split()) + ')')
    return sigs


def gl_module(name, es1, es3):
    if name in es1 and name not in es3:
        return 'GL ES1'
    return 'GL ES2/3'


def main():
    s3e_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'apk', 'assets', 'The Sims 3.s3e')
    data = s3e_dump.decompress(open(s3e_path, 'rb').read())
    hdr, symbols, blocks, relocs = s3e_dump.parse(data)

    kh = os.path.join(ROOT, 'refs', 'khronos')
    es3 = parse_header(os.path.join(kh, 'gl32.h'), r'GL_APICALL')
    es1 = parse_header(os.path.join(kh, 'gl.h'), r'GL_API')
    egl = parse_header(os.path.join(kh, 'egl.h'), r'EGLAPI')

    rows = []
    for idx, name in enumerate(symbols):
        if name in S3E:
            ret, args, mod, prio, note = S3E[name]
            proto = ''
        elif name.startswith('egl') and name in egl:
            ret, args, proto = egl[name]
            mod, prio, note = 'EGL', 'boot', ''
        elif name in es3 or name in es1:
            ret, args, proto = es3.get(name) or es1[name]
            mod = gl_module(name, es1, es3)
            prio, note = 'game', ''
        else:
            raise SystemExit(f'no signature for import {name}')
        rows.append((idx, name, ret, args, mod, prio, note, proto))

    # C++ table
    gen = os.path.join(ROOT, 'src', 'generated')
    os.makedirs(gen, exist_ok=True)
    with open(os.path.join(gen, 'imports.inc'), 'w', newline='\n') as f:
        f.write('// Generated by tools/gen_api.py - do not edit.\n')
        f.write('// IMPORT(name, return kind, arg kinds, module)\n')
        for idx, name, ret, args, mod, prio, note, proto in rows:
            f.write(f'IMPORT({name}, "{ret}", "{args}", "{mod}")\n')

    # Markdown
    by_mod = {}
    for r in rows:
        by_mod.setdefault(r[4], []).append(r)
    out = ['# Inventário da API importada pelo The Sims 3.s3e', '',
           'Gerado por `tools/gen_api.py` a partir da tabela de símbolos do XE3U (bloco tipo 0) — '
           f'{len(rows)} imports. Prioridade: **boot** (necessário para chegar ao menu), **game** '
           '(gameplay), **ignore** (stub que retorna erro/0 é suficiente).', '',
           'Tipos de argumento (ABI guest AAPCS soft-float, um slot de 32 bits cada; args 5+ na pilha): '
           '`i` int32, `u` uint32, `p` ponteiro guest, `s` string guest, `f` float (bits), `x` GLfixed, '
           '`l` 64 bits (par de registradores alinhado). Retorno `l` = r0:r1.', '',
           '## Resumo', '', '| módulo | imports | boot | game | ignore |', '|---|---|---|---|---|']
    for mod, rs in sorted(by_mod.items()):
        c = lambda p: sum(1 for r in rs if r[5] == p)  # noqa: E731
        out.append(f'| {mod} | {len(rs)} | {c("boot")} | {c("game")} | {c("ignore")} |')
    out += ['', '## Calling convention', '',
            '- Guest: ARM (ARMv5TE+, interworking com Thumb), **soft-float** — ver docs/s3e-format.md §6.',
            '- Retorno de 64 bits (`s3eTimerGetMs`, `s3eTimerGetUTC`, `s3eFileGetFileInt`) em r0 (low) : r1 (high).',
            '- Floats GL (`glClearColor`, `glUniform*f`...) chegam como bits inteiros em r0–r3/pilha.',
            '- Callbacks registrados pelo jogo (`s3eDeviceRegister`, `s3ePointerRegister`, `s3eTimerSetTimer`, '
            'user filesystem do derbh, `s3eMemorySetUserMemMgr`) são ponteiros guest: o host precisa '
            'chamá-los executando a CPU emulada (`(systemData, userData)` → int32).', '']
    for mod, rs in sorted(by_mod.items()):
        out += [f'## {mod}', '', '| # | função | ret | args | prioridade | notas |', '|---|---|---|---|---|---|']
        for idx, name, ret, args, mod_, prio, note, proto in rs:
            n = note or (f'`{proto}`' if proto else '')
            out.append(f'| {idx} | `{name}` | {ret} | `{args}` | {prio} | {n} |')
        out.append('')
    open(os.path.join(ROOT, 'docs', 'api-inventory.md'), 'w', encoding='utf-8', newline='\n').write('\n'.join(out))
    print(f'{len(rows)} imports; modules: ' + ', '.join(f'{m}={len(r)}' for m, r in sorted(by_mod.items())))


if __name__ == '__main__':
    main()
