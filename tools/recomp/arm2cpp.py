#!/usr/bin/env python3
"""Static recompiler: ARMv5TE guest functions -> C++ (src/generated/recomp/*.cpp).

  arm2cpp.py [--image build/sims3_image.bin] [--base 0x4a000000] [--functions build/functions.txt]
             [--profile run/prof_newgame.txt] [--all] [--out src/generated/recomp] [--per-file 150]

Input: the unpacked .s3e image and Ghidra's function list (tools/ghidra/ExportFunctions.java).
Function selection: functions executed in the profile (S3E_PROFILE output), or --all.
Each function is decoded by recursive descent from its entry (so literal pools are never decoded as
code). A function containing anything this translator does not handle is skipped as a whole and stays
in Unicorn; the reasons are counted in the report (src/generated/recomp/REPORT.txt).

Semantics: one C++ function per guest function, `void fn_XXXXXXXX(Cpu& s)`. Registers and flags are
locals; they are stored to `s` around calls and at return. Returning sets s.r[15] to the guest return
address. Calls: libgcc soft-float -> inline host float; recompiled functions -> direct C++ call;
everything else -> RecompCall (Unicorn fallback, stops when the guest returns to the call site).
"""
import argparse
import bisect
import os
import struct
import sys
from collections import Counter

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# libgcc ieee754-sf.S entries in this image (verified by disassembly; see NOTES.md).
SOFTFLOAT = {
    0x4a1b2114: 'R0 = rc::W(rc::F(R1) - rc::F(R0));',  # __aeabi_frsub
    0x4a1b211c: 'R0 = rc::W(rc::F(R0) - rc::F(R1));',  # __aeabi_fsub
    0x4a1b2120: 'R0 = rc::W(rc::F(R0) + rc::F(R1));',  # __aeabi_fadd
    0x4a1b2364: 'R0 = rc::W(rc::F(R0) * rc::F(R1));',  # __aeabi_fmul
    0x4a1b24fc: 'R0 = rc::W(rc::F(R0) / rc::F(R1));',  # __aeabi_fdiv
}

CONDS = ['Z', '!Z', 'C', '!C', 'N', '!N', 'V', '!V', '(C && !Z)', '(!C || Z)', '(N == V)', '(N != V)',
         '(!Z && N == V)', '(Z || N != V)', None, None]


class Unsupported(Exception):
    pass


def sx(v, bits):
    return v - (1 << bits) if v & (1 << (bits - 1)) else v


class Func:
    def __init__(self, entry, name, ranges):
        self.entry, self.name, self.ranges = entry, name, ranges

    def contains(self, a):
        return any(lo <= a < hi for lo, hi in self.ranges)


class Translator:
    def __init__(self, image, base, native_entries):
        self.img, self.base = image, base
        self.native = native_entries  # entries that will exist as native functions (direct calls)

    def word(self, a):
        o = a - self.base
        if o < 0 or o + 4 > len(self.img):
            raise Unsupported('address outside image')
        return struct.unpack_from('<I', self.img, o)[0]

    # ------------------------------------------------------------------ helpers
    @staticmethod
    def R(n, addr):
        return f'0x{addr + 8:08x}u' if n == 15 else f'R{n}'

    def imm_shift(self, w, addr):
        """Register operand with immediate shift -> (value_expr, carry_expr)."""
        rm, t, amt = w & 15, (w >> 5) & 3, (w >> 7) & 31
        m = self.R(rm, addr)
        if t == 0:
            return (m, 'C') if amt == 0 else (f'({m} << {amt})', f'(({m} >> {32 - amt}) & 1u)')
        if t == 1:
            return ('0u', f'({m} >> 31)') if amt == 0 else (f'({m} >> {amt})', f'(({m} >> {amt - 1}) & 1u)')
        if t == 2:
            if amt == 0:
                return (f'(uint32_t)((int32_t){m} >> 31)', f'({m} >> 31)')
            return (f'(uint32_t)((int32_t){m} >> {amt})', f'(({m} >> {amt - 1}) & 1u)')
        if amt == 0:
            return (f'(({m} >> 1) | (C << 31))', f'({m} & 1u)')
        return (f'(({m} >> {amt}) | ({m} << {32 - amt}))', f'(({m} >> {amt - 1}) & 1u)')

    def operand2(self, w, addr, pre):
        """Data-processing operand -> (value_expr, carry_expr); may append statements to pre."""
        if w & (1 << 25):
            rot, imm = ((w >> 8) & 15) * 2, w & 0xFF
            v = ((imm >> rot) | (imm << (32 - rot))) & 0xFFFFFFFF if rot else imm
            return (f'0x{v:08x}u', 'C' if rot == 0 else str(v >> 31) + 'u')
        if w & (1 << 4):
            rm, rs, t = w & 15, (w >> 8) & 15, (w >> 5) & 3
            if 15 in (rm, rs, (w >> 16) & 15):
                raise Unsupported('register-shifted operand with pc')
            fn = ['Lsl', 'Lsr', 'Asr', 'Ror'][t]
            pre.append(f'uint32_t sco; uint32_t sv = rc::{fn}(R{rm}, (int)(R{rs} & 0xFFu), C, &sco);')
            return ('sv', 'sco')
        return self.imm_shift(w, addr)

    # ------------------------------------------------------------------ control-flow emitters
    def call(self, target, ret, out):
        """bl/blx to a known target. Emits code; never ends the block."""
        out.append(f'R14 = 0x{ret:08x}u;')
        if target in SOFTFLOAT:
            out.append(SOFTFLOAT[target])
            return
        out.append('SYNC_OUT();')
        if target in self.native:
            out.append(f'fn_{target:08x}(s);')
            out.append(f'if (s.r[15] != 0x{ret:08x}u) RecompResume(s, 0x{ret:08x}u);')
        else:
            out.append(f'RecompCall(s, 0x{target:08x}u, 0x{ret:08x}u);')
        out.append('SYNC_IN();')

    @staticmethod
    def call_reg(expr, ret, out):
        out.append(f'{{ uint32_t t = {expr}; R14 = 0x{ret:08x}u; SYNC_OUT(); RecompCall(s, t, 0x{ret:08x}u); SYNC_IN(); }}')

    @staticmethod
    def ret(expr, out):
        out.append(f'{{ uint32_t t = {expr}; SYNC_OUT(); s.r[15] = t; return; }}')

    @staticmethod
    def jump(expr, out):
        """Computed jump with the current lr: return if it targets lr, else a tail call."""
        out.append(f'{{ uint32_t t = {expr}; SYNC_OUT(); if (t != R14) RecompCall(s, t, R14); else s.r[15] = t; return; }}')

    def tail(self, target, out):
        out.append('SYNC_OUT();')
        if target in self.native:
            out.append(f'fn_{target:08x}(s);')
            out.append('if (s.r[15] != R14) RecompResume(s, R14);')
        else:
            out.append(f'RecompCall(s, 0x{target:08x}u, R14);')
        out.append('return;')

    # ------------------------------------------------------------------ one instruction
    def insn(self, addr, w, fn):
        """-> (stmts, successors, ends_block, local_targets). successors: addresses to keep decoding."""
        cond = w >> 28
        out = []
        nxt = addr + 4
        if cond == 15:
            if (w & 0xFD70F000) == 0xF550F000:  # pld
                return ['/* pld */'], [nxt], False, []
            if (w & 0xFE000000) == 0xFA000000:  # blx imm -> Thumb
                t = (addr + 8 + (sx(w & 0xFFFFFF, 24) << 2) + ((w >> 23) & 2)) | 1
                self.call_reg(f'0x{t:08x}u', nxt, out)
                return out, [nxt], False, []
            raise Unsupported(f'unconditional-space 0x{w:08x}')
        c = CONDS[cond]
        body, succ, end, local = self.insn_body(addr, w, fn)
        if c is None:
            return body, succ, end, local
        # Conditional: the instruction may or may not run; decoding always continues after it.
        stmts = [f'if ({c}) {{'] + ['    ' + s for s in body] + ['}']
        if nxt not in succ:
            succ = succ + [nxt]
        return stmts, succ, False, local

    def insn_body(self, addr, w, fn):
        out = []
        nxt = addr + 4
        op = (w >> 25) & 7
        if (w & 0x0FFFFFD0) == 0x012FFF10:  # bx / blx reg
            rm = w & 15
            if w & 0x20:
                self.call_reg(f'R{rm}', nxt, out)
                return out, [nxt], False, []
            if rm == 14:
                self.ret('R14', out)
            else:
                self.jump(self.R(rm, addr), out)
            return out, [], True, []
        if (w & 0x0FFF0FF0) == 0x016F0F10:  # clz
            out.append(f'R{(w >> 12) & 15} = rc::Clz(R{w & 15});')
            return out, [nxt], False, []
        if op == 0 and (w & 0x0FC000F0) == 0x00000090:  # mul / mla
            rd, rn, rs, rm = (w >> 16) & 15, (w >> 12) & 15, (w >> 8) & 15, w & 15
            e = f'R{rm} * R{rs}' + (f' + R{rn}' if w & (1 << 21) else '')
            out.append(f'R{rd} = {e};')
            if w & (1 << 20):
                out.append(f'N = R{rd} >> 31; Z = R{rd} == 0;')
            return out, [nxt], False, []
        if op == 0 and (w & 0x0F8000F0) == 0x00800090:  # umull/umlal/smull/smlal
            hi, lo, rs, rm = (w >> 16) & 15, (w >> 12) & 15, (w >> 8) & 15, w & 15
            signed, acc = w & (1 << 22), w & (1 << 21)
            if signed:
                e = f'(uint64_t)((int64_t)(int32_t)R{rm} * (int64_t)(int32_t)R{rs})'
            else:
                e = f'(uint64_t)R{rm} * (uint64_t)R{rs}'
            if acc:
                e += f' + (((uint64_t)R{hi} << 32) | R{lo})'
            out.append(f'{{ uint64_t t = {e}; R{lo} = (uint32_t)t; R{hi} = (uint32_t)(t >> 32);')
            if w & (1 << 20):
                out.append(f'  N = R{hi} >> 31; Z = t == 0;')
            out.append('}')
            return out, [nxt], False, []
        if op == 0 and (w & 0x90) == 0x90 and (w & 0x60):  # halfword / signed / doubleword transfers
            return self.halfword(addr, w, out)
        if op == 0 and (w & 0x0F900090) in (0x01000080, 0x01000000) or (w & 0x0F9000F0) == 0x01000050:
            raise Unsupported(f'dsp/status 0x{w:08x}')
        if op in (0, 1):
            return self.dataproc(addr, w, out)
        if op in (2, 3):
            if op == 3 and (w & 0x10):
                raise Unsupported('media/undefined')
            return self.single(addr, w, out)
        if op == 4:
            return self.block(addr, w, out)
        if op == 5:
            target = (addr + 8 + (sx(w & 0xFFFFFF, 24) << 2)) & 0xFFFFFFFF
            if w & (1 << 24):  # bl
                self.call(target, nxt, out)
                return out, [nxt], False, []
            if fn.contains(target):
                out.append(f'goto L_{target:08x};')
                return out, [target], True, [target]
            self.tail(target, out)
            return out, [], True, []
        raise Unsupported(f'coprocessor/swi 0x{w:08x}')

    def dataproc(self, addr, w, out):
        opc, s, rn, rd = (w >> 21) & 15, (w >> 20) & 1, (w >> 16) & 15, (w >> 12) & 15
        if 8 <= opc <= 11 and not s:
            raise Unsupported(f'mrs/msr 0x{w:08x}')
        pre = []
        b, bc = self.operand2(w, addr, pre)
        a = self.R(rn, addr)
        logical = opc in (0, 1, 8, 9, 12, 13, 14, 15)
        body = list(pre)
        res = None
        if logical:
            res = {0: f'{a} & {b}', 1: f'{a} ^ {b}', 8: f'{a} & {b}', 9: f'{a} ^ {b}', 12: f'{a} | {b}',
                   13: b, 14: f'{a} & ~{b}', 15: f'~{b}'}[opc]
            body.append(f'uint32_t res = {res};')
            if s:
                body.append(f'uint32_t nc = {bc}; N = res >> 31; Z = res == 0; C = nc;')
        else:
            if opc in (3, 7):  # rsb / rsc
                x, y = b, a
            else:
                x, y = a, b
            body.append(f'uint32_t x = {x}, y = {y};')
            if opc in (4, 5, 11):  # add adc cmn
                cin = ' + C' if opc == 5 else ''
                body.append(f'uint64_t t = (uint64_t)x + y{cin}; uint32_t res = (uint32_t)t;')
                if s:
                    body.append('N = res >> 31; Z = res == 0; C = (uint32_t)(t >> 32); V = ((~(x ^ y)) & (x ^ res)) >> 31;')
            else:  # sub rsb sbc rsc cmp
                bin_ = ' - (1u - C)' if opc in (6, 7) else ''
                body.append(f'uint32_t res = x - y{bin_};')
                if s:
                    if bin_:
                        body.append('uint32_t nc = (uint64_t)x >= (uint64_t)y + (1u - C);')
                    else:
                        body.append('uint32_t nc = x >= y;')
                    body.append('N = res >> 31; Z = res == 0; C = nc; V = ((x ^ y) & (x ^ res)) >> 31;')
        if 8 <= opc <= 11:
            body.append('(void)res;')
            out.append('{ ' + ' '.join(body) + ' }')
            return out, [addr + 4], False, []
        if rd == 15:
            if s or opc != 13:
                raise Unsupported(f'data-processing write to pc 0x{w:08x}')
            out.append('{ ' + ' '.join(body) + ' ')
            self.jump('res', out)
            out.append('}')
            return out, [], True, []
        body.append(f'R{rd} = res;')
        out.append('{ ' + ' '.join(body) + ' }')
        return out, [addr + 4], False, []

    def single(self, addr, w, out):
        p, u, bb, wb, l = (w >> 24) & 1, (w >> 23) & 1, (w >> 22) & 1, (w >> 21) & 1, (w >> 20) & 1
        rn, rd = (w >> 16) & 15, (w >> 12) & 15
        if not p and wb:
            raise Unsupported('ldrt/strt')
        if w & (1 << 25):
            if (w & 15) == 15:
                raise Unsupported('pc as offset register')
            off, _ = self.imm_shift(w, addr)
        else:
            off = f'{w & 0xFFF}u'
        sign = '+' if u else '-'
        base = self.R(rn, addr)
        writeback = (not p) or wb
        if writeback and rn == 15:
            raise Unsupported('pc writeback')
        if rn == 15 and not (w & (1 << 25)):
            ea = f'0x{(addr + 8 + (w & 0xFFF if u else -(w & 0xFFF))) & 0xFFFFFFFF:08x}u'
        else:
            ea = f'{base} {sign} {off}' if p else base
        st = [f'uint32_t ea = {ea};']
        if l:
            st.append(f'uint32_t val = {"rc::R8(ea)" if bb else "rc::R32(ea)"};')
            if writeback:
                st.append(f'R{rn} = {base} {sign} {off};')
            if rd == 15:
                if bb:
                    raise Unsupported('ldrb pc')
                out.append('{ ' + ' '.join(st))
                if rn == 13:
                    self.ret('val', out)
                else:
                    self.jump('val', out)
                out.append('}')
                return out, [], True, []
            st.append(f'R{rd} = val;')
        else:
            if rd == 15:
                raise Unsupported('str pc')
            st.append(f'{"rc::W8" if bb else "rc::W32"}(ea, R{rd});')
            if writeback:
                st.append(f'R{rn} = {base} {sign} {off};')
        out.append('{ ' + ' '.join(st) + ' }')
        return out, [addr + 4], False, []

    def halfword(self, addr, w, out):
        p, u, i, wb, l = (w >> 24) & 1, (w >> 23) & 1, (w >> 22) & 1, (w >> 21) & 1, (w >> 20) & 1
        rn, rd, sh = (w >> 16) & 15, (w >> 12) & 15, (w >> 5) & 3
        if not p and wb:
            raise Unsupported('halfword post-index with W')
        if i:
            off = f'{((w >> 4) & 0xF0) | (w & 0xF)}u'
        else:
            if (w & 15) == 15:
                raise Unsupported('pc offset register')
            off = f'R{w & 15}'
        sign = '+' if u else '-'
        base = self.R(rn, addr)
        writeback = (not p) or wb
        if writeback and rn == 15:
            raise Unsupported('pc writeback')
        if 15 in (rd,) or (sh in (2, 3) and not l and rd + 1 == 15):
            raise Unsupported('halfword with pc')
        st = [f'uint32_t ea = {base} {sign} {off};' if p else f'uint32_t ea = {base};']
        if l:
            ld = {1: 'rc::R16(ea)', 2: '(uint32_t)rc::RS8(ea)', 3: '(uint32_t)rc::RS16(ea)'}[sh]
            st.append(f'uint32_t val = {ld};')
            if writeback:
                st.append(f'R{rn} = {base} {sign} {off};')
            st.append(f'R{rd} = val;')
        elif sh == 1:
            st.append(f'rc::W16(ea, R{rd});')
            if writeback:
                st.append(f'R{rn} = {base} {sign} {off};')
        elif sh == 2:  # ldrd
            if rd & 1:
                raise Unsupported('ldrd odd')
            st.append('uint32_t v0 = rc::R32(ea), v1 = rc::R32(ea + 4);')
            if writeback:
                st.append(f'R{rn} = {base} {sign} {off};')
            st.append(f'R{rd} = v0; R{rd + 1} = v1;')
        else:  # strd
            if rd & 1:
                raise Unsupported('strd odd')
            st.append(f'rc::W32(ea, R{rd}); rc::W32(ea + 4, R{rd + 1});')
            if writeback:
                st.append(f'R{rn} = {base} {sign} {off};')
        out.append('{ ' + ' '.join(st) + ' }')
        return out, [addr + 4], False, []

    def block(self, addr, w, out):
        p, u, s, wb, l = (w >> 24) & 1, (w >> 23) & 1, (w >> 22) & 1, (w >> 21) & 1, (w >> 20) & 1
        rn, lst = (w >> 16) & 15, w & 0xFFFF
        if s:
            raise Unsupported('ldm/stm ^')
        if rn == 15 or lst == 0:
            raise Unsupported('ldm/stm base pc / empty')
        regs = [r for r in range(16) if lst & (1 << r)]
        n = len(regs)
        if u:
            start = f'R{rn} + 4u' if p else f'R{rn}'
            newb = f'R{rn} + {4 * n}u'
        else:
            start = f'R{rn} - {4 * n}u' if p else f'R{rn} - {4 * n - 4}u'
            newb = f'R{rn} - {4 * n}u'
        st = [f'uint32_t ea = {start}; uint32_t nb = {newb}; (void)nb;']
        if l:
            for k, r in enumerate(regs):
                if r == 15:
                    st.append(f'uint32_t pcv = rc::R32(ea + {4 * k}u);')
                else:
                    st.append(f'uint32_t v{r} = rc::R32(ea + {4 * k}u);')
            if wb and rn not in regs:
                st.append(f'R{rn} = nb;')
            for r in regs:
                if r != 15:
                    st.append(f'R{r} = v{r};')
            if 15 in regs:
                out.append('{ ' + ' '.join(st))
                if rn == 13:
                    self.ret('pcv', out)
                else:
                    self.jump('pcv', out)
                out.append('}')
                return out, [], True, []
        else:
            if 15 in regs:
                raise Unsupported('stm pc')
            for k, r in enumerate(regs):
                st.append(f'rc::W32(ea + {4 * k}u, R{r});')
            if wb:
                st.append(f'R{rn} = nb;')
        out.append('{ ' + ' '.join(st) + ' }')
        return out, [addr + 4], False, []

    # ------------------------------------------------------------------ whole function
    def function(self, fn):
        todo, seen = [fn.entry], {}
        targets = set()
        while todo:
            a = todo.pop()
            if a in seen:
                continue
            if not fn.contains(a):
                # Fall-through out of the function body (shared tail / Ghidra split): tail-jump there.
                seen[a] = ([f'/* falls out of the Ghidra body */'] + self._tail_lines(a), [], True, [])
                continue
            w = self.word(a)
            stmts, succ, end, local = self.insn(a, w, fn)
            seen[a] = (stmts, succ, end, local)
            targets.update(local)
            for t in succ:
                if t not in seen:
                    todo.append(t)
        addrs = sorted(seen)
        # Block leaders for the native-instruction counter.
        leaders = {fn.entry} | targets
        for a in addrs:
            if seen[a][2] or any(t != a + 4 for t in seen[a][1]):
                leaders.add(a + 4)
        lines = [f'// {fn.name}', f'void fn_{fn.entry:08x}(Cpu& s) {{', '    LOAD_LOCALS();']
        prev = None
        for idx, a in enumerate(addrs):
            if prev is not None and a != prev + 4 and not seen[prev][2]:
                lines.append(f'    goto L_{a:08x};')  # unreachable in practice; keeps C++ flow explicit
                targets.add(a)
            if a in targets or (prev is not None and a != prev + 4):
                lines.append(f'L_{a:08x}:')
                targets.add(a)
            if a in leaders:
                k = 1
                while k + idx < len(addrs) and addrs[idx + k] == a + 4 * k and addrs[idx + k] not in leaders:
                    k += 1
                lines.append(f'    rc::g_native_insns += {k};')
            stmts = seen[a][0]
            lines.append(f'    // {a:08x}: {self.word(a) if fn.contains(a) else 0:08x}')
            lines += ['    ' + s for s in stmts]
            prev = a
        if prev is not None and not seen[prev][2]:
            lines.append(f'    // falls off the end after {prev:08x}')
            lines += ['    ' + s for s in self._tail_lines(prev + 4)]
        lines.append('}')
        # Labels that are referenced but would be unused cause warnings only; labels must exist.
        return lines

    def _tail_lines(self, target):
        out = []
        self.tail(target, out)
        return out


PRELUDE = '''// Generated by tools/recomp/arm2cpp.py - do not edit.
#include "recomp/recomp_gen.h"

namespace s3e {
'''


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--image', default=os.path.join(ROOT, 'build', 'sims3_image.bin'))
    ap.add_argument('--base', default='0x4a000000')
    ap.add_argument('--functions', default=os.path.join(ROOT, 'build', 'functions.txt'))
    ap.add_argument('--profile', default=os.path.join(ROOT, 'run', 'prof_newgame.txt'))
    ap.add_argument('--all', action='store_true')
    ap.add_argument('--out', default=os.path.join(ROOT, 'src', 'generated', 'recomp'))
    ap.add_argument('--per-file', type=int, default=150)
    args = ap.parse_args()
    base = int(args.base, 0)
    img = open(args.image, 'rb').read()

    funcs = []
    for line in open(args.functions):
        e, thumb, name, rs = line.split()
        if thumb != '0':
            continue
        ranges = [tuple(int(x, 16) for x in r.split('-')) for r in rs.split(',')]
        funcs.append(Func(int(e, 16), name, ranges))
    by_entry = {f.entry: f for f in funcs}

    if args.all:
        chosen = [f for f in funcs]
    else:
        starts = sorted((lo, hi, f.entry) for f in funcs for lo, hi in f.ranges)
        keys = [s[0] for s in starts]
        hot = set()
        for line in open(args.profile):
            a = int(line.split()[0], 16)
            if a & 1:
                continue
            i = bisect.bisect_right(keys, a) - 1
            if i >= 0 and starts[i][0] <= a < starts[i][1]:
                hot.add(starts[i][2])
        chosen = [by_entry[e] for e in sorted(hot)]
    chosen = [f for f in chosen if f.entry not in SOFTFLOAT]

    # Pass 1: find translatable functions (direct native calls need the final set).
    reasons = Counter()
    ok = []
    probe = Translator(img, base, set())
    for f in chosen:
        try:
            probe.function(f)
            ok.append(f)
        except Unsupported as e:
            reasons[str(e).split(' 0x')[0]] += 1
    native = {f.entry for f in ok}
    tr = Translator(img, base, native)

    os.makedirs(args.out, exist_ok=True)
    for old in os.listdir(args.out):
        if old.startswith('recomp_') and old.endswith('.cpp'):
            os.remove(os.path.join(args.out, old))
    decls = ['// Generated by tools/recomp/arm2cpp.py - do not edit.', '#pragma once', '#include "recomp/recomp.h"',
             '', 'namespace s3e {']
    decls += [f'void fn_{f.entry:08x}(Cpu& s);' for f in ok]
    decls += ['}  // namespace s3e', '']
    open(os.path.join(args.out, 'decls.inc'), 'w', newline='\n').write('\n'.join(decls))
    for k in range(0, len(ok), args.per_file):
        part = ok[k:k + args.per_file]
        body = [PRELUDE]
        for f in part:
            body += tr.function(f)
            body.append('')
        body.append('}  // namespace s3e\n')
        open(os.path.join(args.out, f'recomp_{k // args.per_file:03d}.cpp'), 'w', newline='\n').write('\n'.join(body))
    table = [PRELUDE, 'extern const RecompEntry kRecompTable[] = {']
    for f in ok:
        table.append(f'    {{0x{f.entry:08x}u, 0x{tr.word(f.entry):08x}u, fn_{f.entry:08x}, "{f.name}"}},')
    table += ['};', f'extern const size_t kRecompTableSize = {len(ok)};', '}  // namespace s3e', '']
    open(os.path.join(args.out, 'recomp_table.cpp'), 'w', newline='\n').write('\n'.join(table))

    rep = [f'chosen {len(chosen)}  translated {len(ok)}  skipped {len(chosen) - len(ok)}', 'skip reasons:']
    rep += [f'  {n:5d}  {r}' for r, n in reasons.most_common()]
    open(os.path.join(args.out, 'REPORT.txt'), 'w', newline='\n').write('\n'.join(rep) + '\n')
    print('\n'.join(rep))


if __name__ == '__main__':
    main()
