#!/usr/bin/env python3
"""Small ARM32 disassembly helper for libs3e_android.so / unpacked .s3e analysis.

Usage:
  armdis.py FILE dis ADDR [COUNT] [--thumb] [--base B]   disassemble at vaddr
  armdis.py FILE xref ADDR [--base B]                    find ARM/Thumb LDR-literal loads of the
                                                         word at ADDR, and BL/BLX calls to ADDR
  armdis.py FILE strref TEXT                             find literal-pool words pointing at TEXT
For ELF files vaddr == file offset for this .so (all PT_LOAD segments are identity-mapped below
.data); for raw blobs use --base to give the vaddr of file offset 0.
"""
import struct
import sys

from capstone import CS_ARCH_ARM, CS_MODE_ARM, CS_MODE_THUMB, Cs


def load(path, base):
    data = open(path, 'rb').read()
    return data, base


def u32(d, o):
    return struct.unpack_from('<I', d, o)[0]


def dis(data, base, addr, count, thumb):
    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB if thumb else CS_MODE_ARM)
    off = addr - base
    out = []
    for ins in md.disasm(data[off:off + count * 4], addr):
        extra = ''
        if ins.mnemonic.startswith('ldr') and '[pc' in ins.op_str:
            try:
                imm = int(ins.op_str.split('#')[-1].rstrip(']'), 0)
                pcv = (ins.address + (4 if thumb else 8)) & ~3
                lit = pcv + imm
                extra = f'   ; =0x{u32(data, lit - base):08x} @0x{lit:x}'
            except (ValueError, IndexError, struct.error):
                pass
        out.append(f'{ins.address:08x}: {ins.bytes.hex():<10} {ins.mnemonic:<8} {ins.op_str}{extra}')
        if len(out) >= count:
            break
    return out


def xref(data, base, target):
    hits = []
    n = len(data)
    # ARM LDR literal: cond 01 0 1 U 0 0 1 1111 Rt imm12  (ldr Rt,[pc,#+-imm])
    for o in range(0, n - 3, 4):
        w = u32(data, o)
        a = o + base
        if (w & 0x0F7F0000) == 0x051F0000:
            imm = w & 0xFFF
            lit = a + 8 + (imm if (w >> 23) & 1 else -imm)
            if lit == target:
                hits.append(('arm-ldr', a))
        if (w & 0x0E000000) == 0x0A000000:  # B/BL
            imm = w & 0xFFFFFF
            if imm & 0x800000:
                imm -= 0x1000000
            if a + 8 + imm * 4 == target:
                hits.append(('arm-b/bl', a))
        if (w & 0xFE000000) == 0xFA000000:  # BLX imm
            imm = w & 0xFFFFFF
            if imm & 0x800000:
                imm -= 0x1000000
            h = (w >> 24) & 1
            if a + 8 + imm * 4 + h * 2 == target:
                hits.append(('arm-blx', a))
    for o in range(0, n - 1, 2):
        h = struct.unpack_from('<H', data, o)[0]
        a = o + base
        if (h & 0xF800) == 0x4800:  # thumb ldr rt,[pc,#imm8*4]
            lit = ((a + 4) & ~3) + (h & 0xFF) * 4
            if lit == target:
                hits.append(('thumb-ldr', a))
        if (h & 0xF800) == 0xF000 and o + 3 < n:
            h2 = struct.unpack_from('<H', data, o + 2)[0]
            if (h2 & 0xE800) == 0xE800 or (h2 & 0xF800) == 0xF800:
                off = ((h & 0x7FF) << 12) | ((h2 & 0x7FF) << 1)
                if off & 0x400000:
                    off -= 0x800000
                dest = a + 4 + off
                if (h2 & 0x1000) == 0:  # BLX -> ARM
                    dest &= ~3
                if dest == target:
                    hits.append(('thumb-bl/blx', a))
    return hits


def main():
    args = [a for a in sys.argv[1:]]
    thumb = '--thumb' in args
    base = 0
    if '--base' in args:
        i = args.index('--base')
        base = int(args[i + 1], 0)
        del args[i:i + 2]
    args = [a for a in args if a != '--thumb']
    data, base = load(args[0], base)
    cmd = args[1]
    if cmd == 'dis':
        count = int(args[3], 0) if len(args) > 3 else 40
        print('\n'.join(dis(data, base, int(args[2], 0), count, thumb)))
    elif cmd == 'xref':
        for kind, a in xref(data, base, int(args[2], 0)):
            print(f'{kind:14} 0x{a:x}')
    elif cmd == 'strref':
        s = args[2].encode()
        i = data.find(s + b'\0')
        while i >= 0:
            print(f'string @0x{i + base:x}')
            for kind, a in xref(data, base, i + base):
                print(f'  {kind:14} 0x{a:x}')
            for o in range(0, len(data) - 3, 4):
                if u32(data, o) == i + base:
                    print(f'  word-ptr @0x{o + base:x}')
            i = data.find(s + b'\0', i + 1)


if __name__ == '__main__':
    main()
