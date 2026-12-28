"""Pseudocode for single x86 functions from an index made by native_map.py.

    python tools/ai-modding/native_pseudo.py work/ai-re/gold.idx 0xae9ca0 [--names names.json]

A small symbolic pass, not a full decompiler: registers are folded into
expressions inside a block, stack pushes become call arguments, link-time
register arguments of the callee are shown as reg=value, x87 and SSE compares
become conditions. Control flow stays as labels and gotos. `p->1c` is the dword
at p+0x1c (`p->b5` byte, `p->w5` word, `p->f1c` float, `p->q1c` 8 bytes);
`vN` are locals, `aN` stack arguments (N = byte offset). Output is local
research material and must not be committed.
"""
import argparse
import re
import sys

from capstone import x86
from native_map import Index

GP = ('eax', 'ebx', 'ecx', 'edx', 'esi', 'edi')
SAVED = ('ebx', 'esi', 'edi')
FULL = {}
for r in 'abcd':
    FULL.update({'e%sx' % r: 'e%sx' % r, '%sx' % r: 'e%sx' % r, '%sl' % r: 'e%sx' % r, '%sh' % r: 'e%sx' % r})
FULL.update(esi='esi', si='esi', edi='edi', di='edi', ebp='ebp', bp='ebp', esp='esp', sp='esp')
JCC = {'je': '==', 'jne': '!=', 'jb': '<u', 'jae': '>=u', 'jbe': '<=u', 'ja': '>u',
       'jl': '<', 'jge': '>=', 'jle': '<=', 'jg': '>', 'js': '<0', 'jns': '>=0', 'jp': 'p', 'jnp': 'np'}
NEG = {'==': '!=', '!=': '=='}


def num(v):
    v &= 0xffffffff
    if v >= 0xffff0000:
        return '-%s' % num(0x100000000 - v)
    return str(v) if v < 10 else hex(v)


def par(e):
    return e if re.fullmatch(r'[\w.?&\'"-]+(->\w+|\[[^\[\]]*\])*|\([^()]*\)|[\w>-]+\([^()]*\)', e) else '(%s)' % e


class Callee:
    """Register live-in set and stack bytes popped by a function."""

    def __init__(self, ix):
        self.ix, self.cache = ix, {}

    def get(self, va, depth=0):
        if va in self.cache:
            return self.cache[va]
        self.cache[va] = (set(), None)
        seen, _ = self.ix.walk(va, 3000)
        popped = None
        uses, defs, succ = {}, {}, {}
        order = sorted(seen)
        for p in order:
            ins = seen[p]
            u, d = regs(ins)
            nxt = [p + ins.size]
            if ins.mnemonic.startswith('ret'):
                popped = ins.operands[0].imm if ins.operands else 0
                nxt, u = [], u - set(SAVED)
            elif ins.group(x86.X86_GRP_JUMP):
                op = ins.operands[0]
                t = [op.imm & 0xffffffff] if op.type == x86.X86_OP_IMM else []
                nxt = t if ins.mnemonic == 'jmp' else nxt + t
                if ins.mnemonic == 'jmp' and t and t[0] not in seen:
                    if depth < 4:
                        sub = self.get(t[0], depth + 1)
                        u = u | sub[0]
                        popped = sub[1] if popped is None else popped
                    nxt = []
            elif ins.mnemonic == 'call':
                op = ins.operands[0]
                if op.type == x86.X86_OP_IMM and depth < 4:
                    u = u | self.get(op.imm & 0xffffffff, depth + 1)[0]
                d = {'eax', 'ecx', 'edx'}
            elif ins.mnemonic == 'push' and u & set(SAVED):
                u = set()
            uses[p], defs[p], succ[p] = u, d, [n for n in nxt if n in seen]
        live = {p: set() for p in order}
        changed = True
        while changed:
            changed = False
            for p in reversed(order):
                out = set().union(*(live[n] for n in succ[p])) if succ[p] else set()
                new = uses[p] | (out - defs[p])
                if new != live[p]:
                    live[p], changed = new, True
        self.cache[va] = (live.get(va, set()) - {'ebp', 'esp'}, popped)
        return self.cache[va]


def regs(ins):
    if ins.mnemonic in ('xor', 'sub', 'pxor') and len(ins.operands) == 2 and ins.operands[0].type == ins.operands[1].type == x86.X86_OP_REG \
            and ins.operands[0].reg == ins.operands[1].reg:
        return set(), {FULL.get(ins.reg_name(ins.operands[0].reg))} - {None}
    r, w = ins.regs_access()
    u = {FULL[ins.reg_name(i)] for i in r if ins.reg_name(i) in FULL}
    d = {ins.reg_name(i) for i in w if ins.reg_name(i) in GP}
    part = {FULL[ins.reg_name(i)] for i in w if ins.reg_name(i) in FULL and ins.reg_name(i) not in GP}
    return (u | part) - {'esp', 'ebp'}, d


class State:
    def __init__(self, other=None):
        self.r = dict(other.r) if other else {}
        self.fp = list(other.fp) if other else []
        self.x = dict(other.x) if other else {}
        self.stack = list(other.stack) if other else []
        self.flags = other.flags if other else None


class Pseudo:
    def __init__(self, ix):
        self.ix, self.callee = ix, Callee(ix)

    def name(self, va):
        n = self.ix.names.get(va)
        if n:
            return n
        lab = self.ix.label(va)
        if lab and '::v' in lab and '(+' not in lab:
            return lab
        if lab and lab.startswith('import '):
            return lab[7:]
        return 'f_%x' % va if self.ix.img.is_code(va) else 'G_%x' % va

    def const(self, v):
        v &= 0xffffffff
        img = self.ix.img
        if img.inside(v) and v >= img.base + 0x1000:
            if v in self.ix.names:
                return self.ix.names[v]
            if v in self.ix.tables:
                return '&vt<%s%s>' % (self.ix.tables[v][0], '+%x' % self.ix.tables[v][1] if self.ix.tables[v][1] else '')
            if img.is_code(v):
                return '&' + self.name(v) if v in self.ix.slot or v in self.ix.calls else num(v)
            s = img.text(v)
            if s and len(s) > 2:
                return repr(s)
            return '&G_%x' % v
        return num(v)

    def addr(self, ins, op, st):
        """(base expression, displacement) of a memory operand."""
        m = op.mem
        parts, disp = [], m.disp
        if m.segment:
            return 'fs', disp
        if m.base:
            b = ins.reg_name(m.base)
            if b == 'ebp' and self.frame:
                if m.index:
                    parts.append(('&v%x' % -disp) if disp < 0 else '&a%x' % disp)
                    disp = 0
                else:
                    return 'ebp', disp
            elif b == 'esp':
                return 'esp', disp
            else:
                parts.append(self.reg(st, b))
        if m.index:
            i = self.reg(st, ins.reg_name(m.index))
            parts.append('%s*%d' % (par(i), m.scale) if m.scale > 1 else i)
        base = '+'.join(p if j == 0 and len(parts) == 1 else par(p) if '*' not in p else p for j, p in enumerate(parts))
        return base, disp

    def mem(self, ins, op, st, kind=None):
        base, disp = self.addr(ins, op, st)
        k = kind if kind is not None else {1: 'b', 2: 'w', 4: '', 8: 'q'}.get(op.size, 'x')
        if base == 'fs':
            return 'fs[%s]' % num(disp)
        if base == 'ebp':
            return ('v%x' % -disp if disp < 0 else 'a%x' % (disp - 8)) + (':' + k if k not in ('', 'f') else '')
        if base == 'esp':
            i = len(st.stack) - 1 - disp // 4
            if 0 <= i < len(st.stack) and disp >= 0:
                return '\0%d' % i
            return 'esp[%x]' % disp
        if not base:
            v = disp & 0xffffffff
            if v in self.ix.img.imports:
                return self.ix.img.imports[v]
            img = self.ix.img
            sec = next((s for s, a, b, _ in img.sections if a <= v < b), '')
            if sec == '.rdata' and kind in ('f',):
                return '%gf' % img.f32(v)
            if sec == '.rdata' and kind == 'd':
                return '%g' % img.f64(v)
            return self.ix.names.get(v, 'G_%x' % v) + (':' + k if k else '')
        m = re.fullmatch(r'(.*)\+(0x[0-9a-f]+|\d)', base)
        if m and m.group(1).count('(') == m.group(1).count(')'):
            base, disp = m.group(1), disp + int(m.group(2), 0)
        if disp < 0:
            return '%s->%s-%x' % (par(base), k, -disp)
        return '%s->%s%x' % (par(base), k if k != 'd' else 'q', disp)

    def reg(self, st, name):
        f = FULL.get(name)
        if f == 'esp':
            return '&stk%d' % len(st.stack)
        if f is None:
            return st.x.get(name, name)
        e = st.r.get(f, f)
        return e

    def read(self, ins, op, st, kind=None):
        if op.type == x86.X86_OP_IMM:
            return self.const(op.imm)
        if op.type == x86.X86_OP_REG:
            name = ins.reg_name(op.reg)
            e = self.reg(st, name)
            if name in ('ah', 'bh', 'ch', 'dh'):
                return 'hi(%s)' % e
            return e
        e = self.mem(ins, op, st, kind)
        if e.startswith('\0'):
            return st.stack[int(e[1:])]
        return e

    def emit(self, text):
        self.out.append('    ' + text)

    def settle(self, st, live, force=False):
        """Before memory changes: freeze live registers that still read memory."""
        for r in GP:
            e = st.r.get(r)
            if e and r in live and ('->' in e or 'G_' in e or re.search(r'\bv\w+\b|\ba\w+\b', e) and not e.startswith('&') or len(e) > 90) and not re.fullmatch(r't\d+', e):
                t = self.temp()
                self.emit('%s = %s' % (t, e))
                for q in GP:
                    if st.r.get(q) == e:
                        st.r[q] = t
        for x, e in list(st.x.items()):
            if '->' in e and len(e) > 60:
                t = self.temp()
                self.emit('%s = %s' % (t, e))
                st.x[x] = t

    def temp(self):
        self.tmp += 1
        return 't%d' % self.tmp

    def write(self, ins, op, st, e, live, kind=None):
        if op.type == x86.X86_OP_REG:
            n = ins.reg_name(op.reg)
            f = FULL.get(n)
            if f in GP:
                if n != f and not e.startswith(('t',)) and n[-1] in 'lhx' and len(n) == 2:
                    old = st.r.get(f, f)
                    e = e if n[-1] == 'l' or n[-1] == 'x' else 'hi:=%s' % e
                if len(e) > 110:
                    t = self.temp()
                    self.emit('%s = %s' % (t, e))
                    e = t
                st.r[f] = e
            elif f is None:
                st.x[n] = e
            return
        dst = self.mem(ins, op, st, kind)
        if dst.startswith('\0'):
            st.stack[int(dst[1:])] = e
            return
        if dst.startswith('fs['):
            return
        self.settle(st, live)
        dst = self.mem(ins, op, st, kind)
        self.emit('%s = %s' % (dst, e))

    def cond(self, st, code, neg=False):
        op = JCC[code]
        if not st.flags:
            return '?%s' % code
        kind, a, b = st.flags
        if kind == 'test':
            if a.startswith('hi(fsw(') and op in ('==', '!=', 'p', 'np'):
                x, y = a[7:-2].split(' ~ ')
                table = {('0x41', '!='): '<=', ('0x41', '=='): '>', (5, 'p'): None}
                m = b
                r = {('0x41', '!='): '<=', ('0x41', '=='): '>', ('5', 'p'): '>=', ('5', 'np'): '<',
                     ('0x44', 'np'): '==', ('0x44', 'p'): '!=', ('1', '!='): '<', ('1', '=='): '>=',
                     ('0x41', 'p'): '> or nan', ('0x41', 'np'): '<='}.get((m, op))
                if r:
                    return '%s %s %s' % (x, r, y)
            if a == b:
                return {'==': '!%s' % par(a), '!=': a}.get(op, '%s %s 0' % (a, {'<0': '<', '>=0': '>='}.get(op, op)))
            return '(%s & %s) %s 0' % (par(a), par(b), {'<0': '<', '>=0': '>='}.get(op, op))
        if kind == 'res':
            return {'==': '!%s' % par(a), '!=': a}.get(op, '%s %s 0' % (par(a), {'<0': '<', '>=0': '>='}.get(op, op)))
        if op in ('<0', '>=0'):
            return '%s - %s %s 0' % (par(a), par(b), op[:-1])
        if kind == 'f':
            op = op.rstrip('u')
        return '%s %s %s' % (a, op, b)

    def call(self, ins, st, live, nextins):
        op = ins.operands[0]
        popped, regsin, target = None, set(), None
        if op.type == x86.X86_OP_IMM:
            va = op.imm & 0xffffffff
            target = self.name(va)
            regsin, popped = self.callee.get(va)
        elif op.type == x86.X86_OP_MEM:
            e = self.mem(ins, op, st)
            m = re.fullmatch(r'(.*)->([0-9a-f]+)', e)
            base = m and m.group(1)
            if base and base.endswith('->0') or base and re.fullmatch(r'\(.*->0\)', base):
                obj = base.strip('()') if base.startswith('(') and base.count('(') == 1 else base
                target = '%s->V%d' % (obj[:-3], int(m.group(2), 16) // 4)
                this = st.r.get('ecx', 'ecx')
                if this != obj[:-3]:
                    target += '<this=%s>' % this
            else:
                target = e
                if not e.startswith('G_') and op.mem.base:
                    regsin = {'ecx'}
        else:
            e = self.reg(st, ins.reg_name(op.reg))
            m = re.fullmatch(r'\(?(.*?)->0\)?->([0-9a-f]+)', e)
            if m:
                target = '%s->V%d' % (m.group(1), int(m.group(2), 16) // 4)
                this = st.r.get('ecx', 'ecx')
                if this != m.group(1):
                    target += '<this=%s>' % this
            else:
                target = '(*%s)' % e
        n = None
        if nextins is not None and nextins.mnemonic == 'add' and nextins.op_str.startswith('esp, '):
            n = int(nextins.op_str[5:], 0) // 4
            cdecl = True
        else:
            cdecl = False
        if popped:
            n, cdecl = popped // 4, False
        elif popped == 0 and not cdecl:
            n = 0
        if n is None:
            n = len(st.stack) - self.block_stack if len(st.stack) > self.block_stack else 0
        args = []
        for _ in range(min(n, len(st.stack))):
            args.append(st.stack[-1 - len(args)])
        if not cdecl and n:
            del st.stack[len(st.stack) - min(n, len(st.stack)):]
        given = ['%s=%s' % (r, st.r.get(r, r)) for r in GP if r in regsin]
        given += ['%s?=%s' % (r, st.r[r]) for r in ('eax', 'ecx', 'edx') if r not in regsin and st.r.get(r, '')[:1] in ('\'', '"')]
        text = '%s(%s)' % (target, ', '.join(given + args))
        self.settle(st, live)
        t = self.temp()
        used = 'eax' in live
        self.emit(('%s = %s' % (t, text)) if used else text)
        self.last = t if used else target.split('->')[-1]
        for r in ('eax', 'ecx', 'edx'):
            st.r[r] = t if r == 'eax' else '%s@%s' % (r, t)
        st.r = {k: v for k, v in st.r.items()}
        st.x = {k: 'x@%s' % t for k in st.x}
        if used is False:
            self.fpname = 'st(%s)' % target
        else:
            self.fpname = 'st(%s)' % t

    def fpop(self, st):
        if st.fp:
            return st.fp.pop()
        e = getattr(self, 'fpname', 'st?')
        return e

    def step(self, ins, st, live, nextins):
        m, o = ins.mnemonic, ins.operands
        rd = lambda i, k=None: self.read(ins, o[i], st, k)
        if m in ('nop', 'cld', 'wait', 'leave', 'fwait'):
            return
        if m == 'push':
            e = rd(0)
            st.stack.append(e)
        elif m == 'pop':
            e = st.stack.pop() if st.stack else 'pop'
            n = ins.reg_name(o[0].reg) if o[0].type == x86.X86_OP_REG else None
            if n in GP:
                st.r[n] = e
        elif m in ('mov', 'movzx', 'movsx', 'movaps', 'movd'):
            if o[0].type == x86.X86_OP_REG and FULL.get(ins.reg_name(o[0].reg)) in ('ebp', 'esp'):
                if ins.reg_name(o[0].reg) == 'ebp':
                    self.frame = True
                return
            e = rd(1)
            if m == 'movsx':
                e = 's(%s)' % e
            self.write(ins, o[0], st, e, live)
        elif m in ('movss', 'movsd', 'movlps', 'movq', 'movups', 'movdqu', 'movdqa', 'movhps') and o:
            k = {'movss': 'f', 'movsd': 'd'}.get(m)
            self.write(ins, o[0], st, rd(1, k), live, k)
        elif m == 'lea':
            base, disp = self.addr(ins, o[1], st)
            if base == 'ebp':
                e = '&v%x' % -disp if disp < 0 else '&a%x' % (disp - 8)
            elif base == 'esp':
                e = '&stk%d' % (len(st.stack) - disp // 4)
            else:
                mm = re.fullmatch(r'(.*)\+(0x[0-9a-f]+|\d)', base)
                if mm and mm.group(1).count('(') == mm.group(1).count(')'):
                    base, disp = mm.group(1), disp + int(mm.group(2), 0)
                e = base if not disp else '%s+%s' % (base, num(disp)) if disp > 0 else '%s-%s' % (base, num(-disp))
            self.write(ins, o[0], st, e, live)
        elif m in ('add', 'sub', 'and', 'or', 'xor', 'imul', 'shl', 'shr', 'sar', 'adc', 'sbb', 'rol', 'ror') and len(o) >= 2:
            if o[0].type == x86.X86_OP_REG and ins.reg_name(o[0].reg) == 'esp':
                v = o[1].imm if o[1].type == x86.X86_OP_IMM else 0
                if m == 'add':
                    for _ in range(min(v // 4, len(st.stack))):
                        st.stack.pop()
                elif m == 'sub' and self.body:
                    st.stack.extend(['_'] * (v // 4))
                return
            same = o[0].type == o[1].type == x86.X86_OP_REG and o[0].reg == o[1].reg
            if len(o) == 3:
                a, b = rd(1), rd(2)
            else:
                a, b = rd(0), rd(1)
            sym = {'add': '+', 'sub': '-', 'and': '&', 'or': '|', 'xor': '^', 'imul': '*', 'shl': '<<', 'shr': '>>',
                   'sar': '>>', 'adc': '+c', 'sbb': '-c', 'rol': 'rol', 'ror': 'ror'}[m]
            if same and m in ('xor', 'sub'):
                e = '0'
            elif same and m == 'sbb':
                e = '-carry(%s)' % (' <u '.join(st.flags[1:]) if st.flags and st.flags[0] == 'cmp' else st.flags[1] if st.flags else '?')
            elif m == 'or' and b == '-1':
                e = '-1'
            elif m == 'and' and b == '0':
                e = '0'
            else:
                e = '%s%s%s' % (par(a), sym if len(sym) == 1 else ' %s ' % sym, par(b))
                mm = re.fullmatch(r'(.*)\+(0x[0-9a-f]+|\d+)\+(0x[0-9a-f]+|\d+)', e)
                if mm:
                    e = '%s+%s' % (mm.group(1), num(int(mm.group(2), 0) + int(mm.group(3), 0)))
            self.write(ins, o[0], st, e, live)
            st.flags = ('cmp', a, b) if m == 'sub' else ('res', e if o[0].type == x86.X86_OP_REG else e, '0')
        elif m in ('inc', 'dec', 'neg', 'not'):
            a = rd(0)
            e = {'inc': '%s+1', 'dec': '%s-1', 'neg': '-%s', 'not': '~%s'}[m] % par(a)
            self.write(ins, o[0], st, e, live)
            st.flags = ('res', e if m != 'neg' else a, '0')
        elif m in ('cmp', 'test'):
            st.flags = (m, rd(0), rd(1))
        elif m in ('comiss', 'ucomiss', 'comisd', 'ucomisd'):
            k = 'f' if m.endswith('ss') else 'd'
            st.flags = ('f', rd(0, k), rd(1, k))
        elif m.startswith('set'):
            j = 'j' + m[3:]
            self.write(ins, o[0], st, '(%s)' % self.cond(st, j) if j in JCC else m, live)
        elif m.startswith('cmov'):
            j = 'j' + m[4:]
            e = '(%s ? %s : %s)' % (self.cond(st, j), rd(1), rd(0))
            self.write(ins, o[0], st, e, live)
        elif m == 'cdq':
            st.r['edx'] = 'sign(%s)' % self.reg(st, 'eax')
        elif m in ('div', 'idiv', 'mul') or m == 'imul' and len(o) == 1:
            a, b = self.reg(st, 'eax'), rd(0)
            if 'div' in m:
                st.r['eax'], st.r['edx'] = '%s/%s' % (par(a), par(b)), '%s%%%s' % (par(a), par(b))
            else:
                st.r['eax'], st.r['edx'] = '%s*%s' % (par(a), par(b)), 'hi(%s*%s)' % (par(a), par(b))
        elif m in ('addss', 'subss', 'mulss', 'divss', 'addsd', 'subsd', 'mulsd', 'divsd', 'minss', 'maxss', 'xorps', 'andps', 'andnps',
                   'sqrtss', 'unpcklps', 'cvtps2pd', 'cvtss2sd', 'cvtsd2ss', 'cvtsi2ss', 'cvtsi2sd', 'cvttss2si', 'cvttsd2si',
                   'cvtdq2ps', 'cvtdq2pd', 'cvtpd2ps', 'pxor', 'xorpd', 'sqrtsd', 'subps', 'addps', 'mulps', 'shufps', 'andpd'):
            k = None if m.startswith('cvtsi') else 'd' if m.endswith(('sd',)) and not m.startswith('cvtss') or m.startswith('cvtsd') or m == 'cvttsd2si' else 'f'
            a, b = rd(0, k), rd(1, k)
            same = o[1].type == x86.X86_OP_REG and o[0].reg == o[1].reg
            if m in ('xorps', 'pxor', 'xorpd') and same:
                e = '0.0'
            elif m.startswith('cvtsi'):
                e = 'float(%s)' % b
            elif m.startswith('cvtt'):
                e = 'int(%s)' % b
            elif m.startswith('cvt'):
                e = b
            elif m[:3] in ('add', 'sub', 'mul', 'div'):
                e = '%s%s%s' % (par(a), {'add': '+', 'sub': '-', 'mul': '*', 'div': '/'}[m[:3]], par(b))
            else:
                e = '%s(%s, %s)' % (m, a, b)
            if len(e) > 100:
                t = self.temp()
                self.emit('%s = %s' % (t, e))
                e = t
            self.write(ins, o[0], st, e, live)
        elif m[0] == 'f':
            self.x87(ins, st, live)
        elif m.startswith('rep') or m in ('movsd', 'stosd', 'movsb', 'stosb', 'movsw', 'stosw'):
            self.settle(st, live)
            self.emit('%s edi=%s esi=%s ecx=%s eax=%s' % (ins.mnemonic + ' ' + ins.op_str.split(',')[0].split(' ')[0], self.reg(st, 'edi'), self.reg(st, 'esi'),
                                                    self.reg(st, 'ecx'), self.reg(st, 'eax')))
            for r in ('ecx', 'esi', 'edi'):
                if r in ins.op_str or r == 'ecx':
                    st.r[r] = r + "'"
        elif m == 'xchg':
            a, b = rd(0), rd(1)
            self.write(ins, o[0], st, b, live)
            self.write(ins, o[1], st, a, live)
        else:
            self.emit('asm %s %s' % (m, ins.op_str))

    def x87(self, ins, st, live):
        m, o = ins.mnemonic, ins.operands
        def val(i=0):
            if o and o[i].type == x86.X86_OP_MEM:
                return self.read(ins, o[i], st, 'f' if o[i].size == 4 else 'd')
            return None
        def sti():
            n = 1
            mm = re.search(r'st\((\d)\)', ins.op_str)
            if mm:
                n = int(mm.group(1))
                mm = re.findall(r'st\((\d)\)', ins.op_str)
                n = max(int(q) for q in mm)
            while len(st.fp) <= n:
                st.fp.insert(0, getattr(self, 'fpname', 'st?'))
            return n
        if m == 'fld':
            if o[0].type == x86.X86_OP_MEM:
                st.fp.append(val())
            else:
                n = int(re.search(r'(\d)', ins.op_str).group(1)) if re.search(r'\((\d)\)', ins.op_str) else 0
                while len(st.fp) <= n:
                    st.fp.insert(0, getattr(self, 'fpname', 'st?'))
                st.fp.append(st.fp[-1 - n])
        elif m in ('fldz', 'fld1'):
            st.fp.append('0.0' if m == 'fldz' else '1.0')
        elif m in ('fild',):
            st.fp.append('float(%s)' % self.read(ins, o[0], st))
        elif m in ('fst', 'fstp', 'fist', 'fistp', 'fisttp'):
            pop = m.endswith('p')
            e = self.fpop(st)
            if not pop:
                st.fp.append(e)
            if o and o[0].type == x86.X86_OP_MEM:
                self.write(ins, o[0], st, ('int(%s)' % e) if 'i' in m else e, live, 'f' if o[0].size == 4 and 'i' not in m else None)
            elif o:
                mm = re.search(r'\((\d)\)', ins.op_str)
                n = int(mm.group(1)) if mm else 0
                if pop:
                    n -= 1
                if 0 <= n < len(st.fp):
                    st.fp[-1 - n] = e
        elif m in ('fadd', 'fsub', 'fmul', 'fdiv', 'fsubr', 'fdivr', 'fiadd', 'fisub', 'fimul', 'fidiv',
                   'faddp', 'fsubp', 'fmulp', 'fdivp', 'fsubrp', 'fdivrp', 'fidivr', 'fisubr'):
            sym = {'add': '+', 'sub': '-', 'mul': '*', 'div': '/'}[re.search('add|sub|mul|div', m).group()]
            rev = 'r' in m[4:]
            if o and o[0].type == x86.X86_OP_MEM:
                a, b = self.fpop(st), 'float(%s)' % self.read(ins, o[0], st) if m[1] == 'i' else val()
                if rev:
                    a, b = b, a
                st.fp.append('%s%s%s' % (par(a), sym, par(b)))
            else:
                n = sti()
                top, other = st.fp[-1], st.fp[-1 - n]
                dest_other = m.endswith('p') or (ins.op_str.startswith('st(') and not ins.op_str.startswith('st(0)'))
                a, b = (other, top) if dest_other else (top, other)
                if rev:
                    a, b = b, a
                e = '%s%s%s' % (par(a), sym, par(b))
                if dest_other:
                    st.fp[-1 - n] = e
                    if m.endswith('p'):
                        st.fp.pop()
                else:
                    st.fp[-1] = e
        elif m in ('fcom', 'fcomp', 'fcompp', 'fucom', 'fucomp', 'fucompp', 'ftst', 'fcomi', 'fcomip', 'fucomi', 'fucomip', 'fcompi', 'fucompi'):
            if m == 'ftst':
                a, b = (st.fp[-1] if st.fp else getattr(self, 'fpname', 'st?')), '0.0'
            elif o and o[0].type == x86.X86_OP_MEM:
                a, b = (st.fp[-1] if st.fp else getattr(self, 'fpname', 'st?')), val()
                if not st.fp:
                    st.fp.append(a)
            else:
                n = sti()
                a, b = st.fp[-1], st.fp[-1 - n]
            for _ in range(2 if m.endswith('pp') else 1 if m.endswith(('p', 'pi')) else 0):
                if st.fp:
                    st.fp.pop()
            if 'i' in m[4:]:
                st.flags = ('f', a, b)
            else:
                self.fsw = 'fsw(%s ~ %s)' % (a, b)
        elif m == 'fnstsw':
            st.r['eax'] = getattr(self, 'fsw', 'fsw(?)')
        elif m == 'fxch':
            n = sti()
            st.fp[-1], st.fp[-1 - n] = st.fp[-1 - n], st.fp[-1]
        elif m in ('fchs', 'fabs', 'fsqrt', 'frndint', 'fsin', 'fcos'):
            st.fp.append({'fchs': '-%s', 'fabs': 'abs(%s)'}.get(m, m + '(%s)') % (par(self.fpop(st)) if m == 'fchs' else self.fpop(st)))
        elif m in ('fnstcw', 'fldcw'):
            pass
        else:
            self.emit('asm %s %s' % (m, ins.op_str))

    def run(self, va, out=sys.stdout):
        seen, _ = self.ix.walk(va)
        order = sorted(seen)
        succ, pred, uses, defs = {}, {}, {}, {}
        for p in order:
            ins = seen[p]
            nxt = [p + ins.size]
            u, d = regs(ins)
            if ins.mnemonic.startswith('ret') or ins.mnemonic == 'int3':
                nxt, u = [], {'eax'}
            elif ins.group(x86.X86_GRP_JUMP):
                op = ins.operands[0]
                t = []
                if op.type == x86.X86_OP_IMM:
                    t = [op.imm & 0xffffffff]
                elif op.type == x86.X86_OP_MEM and op.mem.scale == 4:
                    q = op.mem.disp & 0xffffffff
                    while self.ix.img.inside(q) and (self.ix.img.u32(q) or 0) in seen:
                        t.append(self.ix.img.u32(q))
                        q += 4
                nxt = t if ins.mnemonic == 'jmp' else nxt + t
            elif ins.mnemonic == 'call':
                op = ins.operands[0]
                if op.type == x86.X86_OP_IMM:
                    u = u | self.callee.get(op.imm & 0xffffffff)[0]
                else:
                    u = u | {'ecx'}
                d = {'eax', 'ecx', 'edx'}
            succ[p] = [n for n in nxt if n in seen]
            uses[p], defs[p] = u, d
            for n in succ[p]:
                pred.setdefault(n, set()).add(p)
        live = {p: set() for p in order}
        changed = True
        while changed:
            changed = False
            for p in reversed(order):
                o = set().union(*(live[n] for n in succ[p])) if succ[p] else set()
                new = uses[p] | (o - defs[p])
                if new != live[p]:
                    live[p], changed = new, True
        after = {p: (set().union(*(live[n] for n in succ[p])) if succ[p] else ({'eax'} if seen[p].mnemonic.startswith('ret') else set())) for p in order}
        leaders = {va}
        for p in order:
            if len(succ[p]) != 1 or seen[p].group(x86.X86_GRP_JUMP):
                leaders.update(succ[p])
        for p, q in pred.items():
            if len(q) > 1:
                leaders.add(p)
        self.out, self.tmp, self.frame, self.body = [], 0, False, False
        self.fpname, self.fsw = 'st?', 'fsw(?)'
        ins0, popped = self.callee.get(va)
        states, labels = {va: State()}, set()
        name = self.ix.names.get(va) or self.ix.label(va) or 'f_%x' % va
        callers = sorted({self.ix.start(c) for c in self.ix.calls.get(va, ())})
        head = '%08x %s(%s; %d stack bytes)  <- %s' % (va, name, ', '.join(sorted(ins0)), popped or 0,
                                                       ' '.join(self.name(c) for c in callers[:8]) + (' ..%d' % len(callers) if len(callers) > 8 else ''))
        st = None
        count = 0
        for p in order:
            if p in leaders:
                base = states.get(p)
                if base is None:
                    base = State()
                    if st is not None:
                        base.stack = list(st.stack)
                st = State(base)
                self.block_stack = len(st.stack)
                self.out.append('L%x:' % p)
            ins = seen[p]
            count += 1
            if count > 12:
                self.body = True
            if ins.mnemonic == 'call':
                self.body = True
                self.call(ins, st, after[p], seen.get(p + ins.size))
                self.block_stack = min(self.block_stack, len(st.stack))
            elif ins.mnemonic.startswith('ret'):
                r = st.r.get('eax', 'eax')
                f = st.fp[-1] if st.fp else None
                self.emit('return %s' % (f if f else r))
            elif ins.group(x86.X86_GRP_JUMP):
                self.leave(p, st, succ[p], pred, live, states, order)
                t = '%x' % (ins.operands[0].imm & 0xffffffff) if ins.operands[0].type == x86.X86_OP_IMM else None
                if ins.mnemonic == 'jmp':
                    if t and int(t, 16) in seen:
                        self.emit('goto L' + t)
                        labels.add(int(t, 16))
                    elif t:
                        regsin = self.callee.get(int(t, 16))[0]
                        self.emit('return %s(%s)  // tail' % (self.name(int(t, 16)), ', '.join('%s=%s' % (r, st.r.get(r, r)) for r in GP if r in regsin)))
                    else:
                        e = self.read(ins, ins.operands[0], st)
                        self.emit('switch %s -> %s' % (e, ' '.join('L%x' % s for s in succ[p])))
                        labels.update(succ[p])
                else:
                    c = self.cond(st, ins.mnemonic) if ins.mnemonic in JCC else ins.mnemonic
                    self.emit('if (%s) goto L%s' % (c, t))
                    labels.add(int(t, 16))
            else:
                self.step(ins, st, after[p], seen.get(p + ins.size))
                n = p + ins.size
                if n in leaders:
                    self.leave(p, st, succ[p], pred, live, states, order)
        print(head, file=out)
        self.out = squeeze(self.out)
        labels = {int(x, 16) for line in self.out for x in re.findall(r'\bL([0-9a-f]{5,8})\b(?!:)', line)}
        for line in self.out:
            if re.fullmatch(r'L[0-9a-f]+:', line) and int(line[1:-1], 16) not in labels:
                continue
            print(line, file=out)

    def leave(self, p, st, targets, pred, live, states, order):
        merged = [t for t in targets if len(pred.get(t, ())) > 1 or t <= p]
        if merged:
            need = set().union(*(live[t] for t in merged))
            pend = [(r, st.r[r]) for r in GP if r in need and r in st.r and st.r[r] != r]
            if st.flags and pend:
                pass
            names = {r for r, _ in pend}
            # parallel copy: use temps where a later source reads an earlier target
            text = []
            for i, (r, e) in enumerate(pend):
                clash = any(re.search(r'\b%s\b' % r, e2) for _, e2 in pend[i + 1:])
                if clash:
                    t = self.temp()
                    self.emit('%s = %s' % (t, r))
                    pend[i + 1:] = [(q, re.sub(r'\b%s\b' % r, t, e2)) for q, e2 in pend[i + 1:]]
                text.append('%s = %s' % (r, e))
            if text:
                self.emit('; '.join(text))
            if st.flags and names:
                old = st.r
            for t in merged:
                if t not in states:
                    s = State()
                    s.stack, s.fp, s.x = list(st.stack), list(st.fp), dict(st.x)
                    states[t] = s
        for t in targets:
            if t not in merged:
                states[t] = State(st)


LOOK1 = re.compile(r'\s+if \(\(*(.+?)\)*&0xffff\)* >=u \(*(.+?)->([0-9a-f]+)-(.+?)->([0-9a-f]+)\)* >> 3\) goto L([0-9a-f]+)$')


def squeeze(lines):
    """Fold the game's handle table lookup (index, generation check, value) into T{handle}."""
    out, i = [], 0
    while i < len(lines):
        m = LOOK1.match(lines[i])
        if m and m.group(2) == m.group(4):
            miss, j, keep, hit = 'L%s:' % m.group(6), i + 1, [], None
            while j < len(lines) and j < i + 5:
                g = re.match(r'\s+if \(.*\*8\)*->0 (==|!=) .*\) goto L([0-9a-f]+)$', lines[j])
                if g:
                    hit = g
                    break
                keep.append(lines[j])
                j += 1
            if hit:
                body = lines[j + 1:j + 14]
                same = hit.group(1) == '=='
                target = 'L%s:' % hit.group(2)
                text = '\n'.join(body)
                # miss path: label, assignment, goto join; hit path: label, assignment
                g = re.match(r'%s\n\s+(.*)\n\s+goto (L[0-9a-f]+)\n%s\n((?:    [^\n]*\n){1,3}?)\2:' % (miss, target), text) if same else None
                if g:
                    var = re.search(r'(\w+) = [^;]*\*8\)*->4', g.group(3))
                    if var:
                        out += keep
                        rest = [a for a in re.split(r'; |\n', g.group(3).strip()) if not re.search(r'\*8\)*->4', a)]
                        out.append('    %s = %s{%s}%s' % (var.group(1), m.group(2) + ('' if m.group(5) == 'c' else '.' + m.group(5)), m.group(1),
                                                         '; ' + '; '.join(rest) if rest else ''))
                        i = j + 1 + g.group(0).count('\n')
                        continue
        out.append(lines[i])
        i += 1
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('index')
    p.add_argument('address', nargs='+')
    p.add_argument('--names', action='append', default=['work/ai-re/names.json'])
    a = p.parse_args()
    d = Pseudo(Index(a.index, a.names))
    for x in a.address:
        d.run(int(x, 16))
        print()


if __name__ == '__main__':
    main()
