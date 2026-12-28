"""Read-only map of the native AI code in an owned Settlers 7 executable.

Builds an index of RTTI classes, vtables, functions, strings and references, and
prints annotated disassembly of single functions. The index and every dump stay
local (use a folder under work/); nothing here contains game code.

    python tools/ai-modding/native_map.py index  <exe> work/ai-re/gold.idx
    python tools/ai-modding/native_map.py class  work/ai-re/gold.idx EAI::CPlan
    python tools/ai-modding/native_map.py dis    work/ai-re/gold.idx 0xb0a0e0
    python tools/ai-modding/native_map.py string work/ai-re/gold.idx MaxThreatDist
    python tools/ai-modding/native_map.py refs   work/ai-re/gold.idx 0x10f8354

Names for addresses can be kept in a JSON file (--names, {"0x...": "name"}).
"""
import argparse
import bisect
import json
import pickle
import re
import struct
import sys
from collections import defaultdict
from pathlib import Path

import capstone
import pefile
from capstone import x86


class Image:
    def __init__(self, path):
        pe = pefile.PE(str(path), fast_load=True)
        pe.parse_data_directories([pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_IMPORT']])
        self.base = pe.OPTIONAL_HEADER.ImageBase
        self.data = bytes(pe.get_memory_mapped_image())
        self.sections = [(s.Name.rstrip(b'\0').decode('latin1'), self.base + s.VirtualAddress,
                          self.base + s.VirtualAddress + max(s.Misc_VirtualSize, s.SizeOfRawData),
                          bool(s.Characteristics & 0x20000000)) for s in pe.sections]
        self.imports = {}
        for lib in getattr(pe, 'DIRECTORY_ENTRY_IMPORT', []):
            for item in lib.imports:
                self.imports[item.address] = (item.name or b'#%d' % (item.ordinal or 0)).decode('latin1')
        self.code = [(a, b) for _, a, b, x in self.sections if x]

    def is_code(self, va):
        return any(a <= va < b for a, b in self.code)

    def inside(self, va):
        return self.base <= va < self.base + len(self.data)

    def u32(self, va):
        o = va - self.base
        return struct.unpack_from('<I', self.data, o)[0] if 0 <= o <= len(self.data) - 4 else None

    def f32(self, va):
        return struct.unpack_from('<f', self.data, va - self.base)[0]

    def f64(self, va):
        return struct.unpack_from('<d', self.data, va - self.base)[0]

    def text(self, va, limit=160):
        o = va - self.base
        if not 0 <= o < len(self.data):
            return None
        end = self.data.find(b'\0', o, o + limit)
        raw = self.data[o:end if end >= 0 else o + limit]
        if len(raw) >= 2 and all(32 <= c < 127 or c in (9, 10, 13) for c in raw):
            return raw.decode('latin1')
        return None


def readable(name):
    """'.?AVCPlan@EAI@@' -> 'EAI::CPlan'; templates stay decorated."""
    body = name[4:]
    if '?' in body or '$' in body:
        return body
    return '::'.join(reversed([p for p in body.split('@') if p]))


def rtti(img):
    """Return {vtable va: (class, offset in object, [(base, offset)...])}."""
    types = {}
    for m in re.finditer(rb'\.\?A[VU][^\0]{2,400}\0', img.data):
        types[img.base + m.start() - 8] = m.group()[:-1].decode('latin1')
    locators = {}
    data = img.data
    # complete object locator: signature 0, offset, cdOffset, type, hierarchy
    for o in range(0, len(data) - 20, 4):
        if data[o:o + 4] != b'\0\0\0\0':
            continue
        off, cd, typ, chd = struct.unpack_from('<IIII', data, o + 4)
        if typ in types and off < 0x10000 and img.inside(chd):
            bases = []
            count, array = img.u32(chd + 8), img.u32(chd + 12)
            if count is not None and count < 64 and array and img.inside(array):
                for i in range(count):
                    d = img.u32(array + 4 * i)
                    if d and img.inside(d) and img.u32(d) in types:
                        bases.append((readable(types[img.u32(d)]), img.u32(d + 8)))
            locators[img.base + o] = (readable(types[typ]), off, bases)
    tables = {}
    for o in range(0, len(data) - 8, 4):
        p = struct.unpack_from('<I', data, o)[0]
        if p in locators and img.is_code(struct.unpack_from('<I', data, o + 4)[0]):
            tables[img.base + o + 4] = locators[p]
    return tables


def build(path):
    img = Image(path)
    tables = rtti(img)
    starts = sorted(tables)
    entries = {}
    for i, va in enumerate(starts):
        rows, p = [], va
        stop = starts[i + 1] - 4 if i + 1 < len(starts) else va + 4 * 400
        while p < stop and img.is_code(img.u32(p) or 0) and len(rows) < 400:
            rows.append(img.u32(p))
            p += 4
        entries[va] = rows
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    calls, data_refs, targets = defaultdict(list), defaultdict(list), set()
    for a, b in img.code:
        blob = img.data[a - img.base:b - img.base]
        for m in re.finditer(rb'\xe8', blob):
            o = m.start()
            if o + 5 <= len(blob):
                t = (a + o + 5 + struct.unpack_from('<i', blob, o + 1)[0]) & 0xffffffff
                if img.is_code(t) and (img.data[t - img.base - 1] in (0xcc, 0xc3, 0x90, 0x00)
                                       or img.data[t - img.base] in (0x55, 0x56, 0x53, 0x57, 0x83, 0x81, 0x8b, 0x6a, 0x51)):
                    calls[t].append(a + o)
                    targets.add(t)
    for rows in entries.values():
        targets.update(rows)
    # int3-padded starts
    for a, b in img.code:
        blob = img.data[a - img.base:b - img.base]
        for m in re.finditer(rb'\xcc+(?=[^\xcc])', blob):
            if (a + m.end()) % 16 == 0:
                targets.add(a + m.end())
    functions = sorted(targets)
    # references: every aligned or unaligned dword in code that points into data or code starts
    lo, hi = img.base + 0x1000, img.base + len(img.data)
    fset = set(functions)
    for a, b in img.code:
        blob = img.data[a - img.base:b - img.base]
        for shift in range(4):
            n = (len(blob) - shift) // 4
            for i, v in enumerate(struct.unpack_from('<%dI' % n, blob, shift)):
                if lo <= v < hi and (not img.is_code(v) or v in fset):
                    data_refs[v].append(a + shift + 4 * i)
    del md
    return dict(path=str(path), tables=tables, entries=entries, functions=functions,
                calls=dict(calls), refs=dict(data_refs))


class Index:
    def __init__(self, path, names=None):
        with open(path, 'rb') as f:
            self.__dict__.update(pickle.load(f))
        self.img = Image(self.path)
        self.names = {}
        for file in names or ():
            if Path(file).exists():
                self.names.update({int(k, 16): v for k, v in json.loads(Path(file).read_text('utf-8')).items()})
        self.slot = defaultdict(list)
        for va, rows in self.entries.items():
            for i, fn in enumerate(rows):
                self.slot[fn].append((self.tables[va][0], i, va))
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self.md.detail = True

    def start(self, va):
        i = bisect.bisect_right(self.functions, va) - 1
        return self.functions[i] if i >= 0 else va

    def label(self, va):
        if va in self.names:
            return self.names[va]
        if va in self.tables:
            c, off, _ = self.tables[va]
            return 'vtable %s%s' % (c, '+%x' % off if off else '')
        if va in self.slot:
            rows = self.slot[va]
            best = min(rows, key=lambda r: (r[0].count('$'), len(self.tables[r[2]][2]), len(r[0])))
            return '%s::v%d%s' % (best[0], best[1], ' (+%d classes)' % (len(rows) - 1) if len(rows) > 1 else '')
        if va in self.img.imports:
            return 'import ' + self.img.imports[va]
        return None

    def comment(self, ins):
        out = []
        for op in ins.operands:
            v = None
            if op.type == x86.X86_OP_IMM:
                v = op.imm & 0xffffffff
            elif op.type == x86.X86_OP_MEM and op.mem.disp:
                v = op.mem.disp & 0xffffffff
            if v is None or not self.img.inside(v) or v < self.img.base + 0x1000:
                continue
            name = self.label(v)
            if name:
                out.append(name)
                continue
            if self.img.is_code(v):
                continue
            if op.type == x86.X86_OP_MEM and ins.mnemonic.startswith(('f', 'movss', 'mulss', 'addss', 'subss', 'divss', 'comiss', 'ucomiss', 'cvt', 'maxss', 'minss')):
                out.append('=%g' % (self.img.f64(v) if op.size == 8 else self.img.f32(v)))
                continue
            s = self.img.text(v)
            if s:
                out.append(repr(s))
        return '; '.join(out)

    def walk(self, va, limit=6000):
        """Recursive descent inside one function: {address: instruction}, jump tables."""
        seen, work, jumps = {}, [va], set()
        while work and len(seen) < limit:
            p = work.pop()
            while p not in seen and self.img.is_code(p):
                chunk = self.img.data[p - self.img.base:p - self.img.base + 16]
                ins = next(self.md.disasm(chunk, p, 1), None)
                if ins is None:
                    break
                seen[p] = ins
                p += ins.size
                if ins.mnemonic in ('ret', 'retn', 'int3', 'hlt'):
                    break
                if ins.group(x86.X86_GRP_JUMP):
                    op = ins.operands[0]
                    if op.type == x86.X86_OP_IMM:
                        t = op.imm & 0xffffffff
                        if t != va and t in self.slot or (ins.mnemonic == 'jmp' and t in self.calls and t != va):
                            pass
                        else:
                            jumps.add(t)
                            work.append(t)
                    elif op.type == x86.X86_OP_MEM and op.mem.scale == 4 and op.mem.disp:
                        q = op.mem.disp & 0xffffffff
                        while self.img.inside(q) and self.img.is_code(self.img.u32(q) or 0) and abs(self.img.u32(q) - va) < 0x8000:
                            jumps.add(self.img.u32(q))
                            work.append(self.img.u32(q))
                            q += 4
                    if ins.mnemonic == 'jmp':
                        break
        return seen, jumps

    def dis(self, va, out=sys.stdout):
        seen, jumps = self.walk(va)
        callers = sorted({self.start(c) for c in self.calls.get(va, ())})
        print('; %08x %s  callers: %s' % (va, self.label(va) or '', ' '.join(
            '%x%s' % (c, '[%s]' % self.label(c) if self.label(c) else '') for c in callers[:12])), file=out)
        last = None
        for p in sorted(seen):
            ins = seen[p]
            if last is not None and p != last:
                print('   ...', file=out)
            last = p + ins.size
            text = '%s %s' % (ins.mnemonic, ins.op_str)
            note = self.comment(ins)
            print('%s%08x  %-46s%s' % ('L' if p in jumps else ' ', p, text, '; ' + note if note else ''), file=out)

    def classes(self, pattern):
        rx = re.compile(pattern)
        for va in sorted(self.tables, key=lambda v: (self.tables[v][0], self.tables[v][1])):
            name, off, bases = self.tables[va]
            if rx.search(name):
                yield va, name, off, bases


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('command', choices=('index', 'class', 'dis', 'string', 'refs', 'vtable'))
    p.add_argument('source')
    p.add_argument('what', nargs='*')
    p.add_argument('--names', action='append', default=[])
    a = p.parse_args()
    if a.command == 'index':
        index = build(a.source)
        Path(a.what[0]).parent.mkdir(parents=True, exist_ok=True)
        with open(a.what[0], 'wb') as f:
            pickle.dump(index, f, protocol=4)
        print(len(index['tables']), 'vtables', len(index['functions']), 'functions')
        return
    ix = Index(a.source, a.names)
    for what in a.what:
        if a.command == 'class':
            for va, name, off, bases in ix.classes(what):
                print('%08x %s+%x (%d) : %s' % (va, name, off, len(ix.entries[va]),
                      ', '.join('%s+%x' % b for b in bases[1:])))
        elif a.command == 'vtable':
            for va, name, off, bases in ix.classes('^' + what + '$'):
                print('%08x %s+%x' % (va, name, off))
                for i, fn in enumerate(ix.entries[va]):
                    print('  %2d +%02x %08x %s' % (i, 4 * i, fn, ix.label(fn) or ''))
        elif a.command == 'dis':
            ix.dis(int(what, 16))
        elif a.command == 'refs':
            for r in ix.refs.get(int(what, 16), []) + ix.calls.get(int(what, 16), []):
                s = ix.start(r)
                print('%08x in %08x %s' % (r, s, ix.label(s) or ''))
        elif a.command == 'string':
            for m in re.finditer(re.escape(what.encode()), ix.img.data):
                o = m.start()
                while o and 32 <= ix.img.data[o - 1] < 127:
                    o -= 1
                va = ix.img.base + o
                refs = ix.refs.get(va, [])
                print('%08x %r' % (va, ix.img.text(va)), ' '.join(
                    '%x(in %x %s)' % (r, ix.start(r), ix.label(ix.start(r)) or '') for r in refs[:12]))


if __name__ == '__main__':
    main()
