#!/usr/bin/env python3
"""Bookings whose order is gone: do the original sorts of Gold and Ubisoft History give the same list?

No game process is touched. The original routines run on a CPU model, each with its own comparator and helpers:
  Gold     0x930e80 with merge 0x93b5b0 and comparator 0x91ad00 (bins, bottom up)
  Ubisoft  0x7a28e0 with comparator 0x78f380 (halves, recursive)
Both comparators call a booking without an order equal to every other one. Mode "original" counts the lists that end
in another order, mode "rule" asks the comparator of native/crossplay_logistics_binding.h (OrphanOrder: such bookings
last, equal among themselves) first. The rule is a stand-in written here; the compiled bridges have their own tests.
Replaced: allocation, list header helpers and the exception frame of Gold's sort.
Needs private analysis images, pefile and unicorn.
  python -B tools/gold/verify_orphan_order.py --gold gold.exe --ubisoft ubi.exe
Exit 0: without orphans both originals agree, and with the rule they agree in every list.
"""
import argparse, json, random, struct, sys
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_HOOK_CODE, UC_MODE_32
from unicorn import x86_const as X

A = argparse.ArgumentParser(); A.add_argument('--gold', required=True); A.add_argument('--ubisoft', required=True)
A.add_argument('--cases', type=int, default=400); o = A.parse_args()
D, S = 0x20000000, 0x30000000; RET = D + 0xff000
pi = lambda *x: struct.pack('<%dI' % len(x), *[v & 0xffffffff for v in x])
LOGIC, MAIN, PRIO, MOVE, TASKS, RECS, REG_T, REG_R, LIST, WRAP, OUT, HEAP = (D + 0x2000 * i for i in range(1, 13))

class Cpu:
    def __init__(s, path, gold):
        pe = pefile.PE(path, fast_load=True); base = pe.OPTIONAL_HEADER.ImageBase; image = bytes(pe.get_memory_mapped_image())
        s.gold = gold; s.u = Uc(UC_ARCH_X86, UC_MODE_32); s.u.mem_map(base, (len(image) + 4095) & ~4095); s.w(base, image)
        for at, size in ((D, 0x100000), (S, 0x40000), (0, 0x1000)): s.u.mem_map(at, size)
        s.rule = False; s.asked = 0; s.gone = set(); s.heap = HEAP
        s.w(0x10f8354 if gold else 0x13a5220, pi(LOGIC)); s.w(LOGIC + 0x14c, pi(MAIN)); s.w(MAIN + 4, pi(PRIO, MOVE))
        if gold:
            s.stub(0x92aed0, lambda: s.node(), 0); s.stub(0xbae8c6, s.bins, 20); s.stub(0xbae99b, lambda: 0, 16); s.stub(0xbae7ec, lambda: 0, 0); s.stub(0x92cea0, s.grow, 0)
            s.at = 0x91ad00; s.task, s.rec = 0x164c, 0x19c
        else: s.at = 0x78f380; s.task, s.rec = 0x1134, 0x148
        s.u.hook_add(UC_HOOK_CODE, s.compare, begin=s.at, end=s.at)
    def w(s, a, b): s.u.mem_write(a, bytes(b))
    def p(s, a): return struct.unpack('<I', s.u.mem_read(a, 4))[0]
    def reg(s, n): return s.u.reg_read(getattr(X, 'UC_X86_REG_' + n))
    def put(s, n, v): s.u.reg_write(getattr(X, 'UC_X86_REG_' + n), v)
    def stub(s, at, function, pop):
        s.w(at, b'\xc2' + struct.pack('<H', pop)); s.u.hook_add(UC_HOOK_CODE, lambda *_: s.put('EAX', function() or 0), begin=at, end=at)
    def node(s): n = s.heap; s.heap += 16; s.w(n, pi(n, n)); return n
    def bins(s):  # vector constructor: 26 empty lists of 12 bytes (field, header, count)
        at = s.p(s.reg('ESP') + 4)
        for i in range(26): s.w(at + 12 * i, pi(0, s.node(), 0))
    def grow(s): at = s.reg('EDX') + 8; s.w(at, pi(s.p(at) + s.reg('ECX')))
    def compare(s, *_):
        """The rule in front of the original comparator: gone left 0, gone right 1, both 0, else the original decides."""
        s.asked += 1
        if not s.rule: return
        sp = s.reg('ESP')
        if s.gold: a, b = s.p(s.reg('EDX')), s.p(s.p(sp + 4))
        else: a, b = s.p(s.reg('ECX')), s.p(s.reg('EDX'))
        a, b = (a & 0xffff) in s.gone, (b & 0xffff) in s.gone
        if not (a or b): return
        s.put('EAX', int(not a and b)); s.put('EIP', s.p(sp)); s.put('ESP', sp + (8 if s.gold else 4))
    def sort(s, keys, gone, rule):
        n = len(keys); s.rule, s.gone, s.asked, s.heap = rule, gone, 0, HEAP
        for i, k in enumerate(keys):
            t, r = TASKS + 0x40 * i, RECS + 0x20 * i; order = 0x50000 | i
            s.w(t + 8, pi(order)); s.w(t + 0x14, pi(k)); s.w(r, pi(0x30000 | i, 0, order))
            s.w(REG_T + 8 * i, pi(0x60000 | i if i in gone else order, t)); s.w(REG_R + 8 * i, pi(0x30000 | i, r))
        s.w(PRIO + s.task, pi(REG_T, REG_T + 8 * n)); s.w(MOVE + s.rec, pi(REG_R, REG_R + 8 * n)); s.w(MOVE + 0x194, pi(0)); s.w(WRAP, pi(REG_R - 4))
        nodes = [LIST + 0x100 + 16 * i for i in range(n)]; head = LIST + 0x80; ring = [head, *nodes]
        for i, at in enumerate(ring): s.w(at, pi(ring[(i + 1) % len(ring)], ring[i - 1]))
        for i, at in enumerate(nodes): s.w(at + 8, pi(0x30000 | i))
        s.w(D + 0x100, pi(REG_R - 0, REG_R)); wrapper = D + 0x100
        if s.gold: s.w(wrapper + 8, pi(REG_R)); s.w(LIST, pi(0, head, n)); args = pi(LIST, wrapper); f = 0x930e80; ecx = 0
        else: s.w(wrapper + 4, pi(REG_R)); s.w(LIST, pi(head, n)); args = pi(OUT, s.p(head), head, D + 0x200, n); s.w(D + 0x200, pi(wrapper)); f = 0x7a28e0; ecx = LIST
        sp = S + 0x38000; s.w(sp, pi(RET) + args)
        for r in 'EAX EBX EDX ESI EDI'.split(): s.put(r, 0)
        s.put('ECX', ecx); s.put('ESP', sp); s.put('EBP', S + 0x3c000); s.u.emu_start(f, RET, count=3000000); assert s.reg('EIP') == RET, hex(s.reg('EIP'))
        out = []; at = s.p(head)
        while at != head: out.append(s.p(at + 8) & 0xffff); at = s.p(at); assert len(out) <= n
        assert sorted(out) == list(range(n)); return out

g, h = Cpu(o.gold, True), Cpu(o.ubisoft, False); rnd = random.Random(20261230); result = {}; good = True
for gone_count in (0, 1, 3):
    row = result[f'{gone_count} orders gone'] = dict(lists=0, original_differs=0, rule_differs=0, comparisons_gold=0, comparisons_ubisoft=0)
    for i in range(o.cases):
        n = rnd.randint(max(2, gone_count), 24); keys = [rnd.randrange(rnd.choice((3, 1000))) for _ in range(n)]; gone = set(rnd.sample(range(n), gone_count))
        row['lists'] += 1; row['original_differs'] += g.sort(keys, gone, False) != h.sort(keys, gone, False)
        row['comparisons_gold'] += g.asked; row['comparisons_ubisoft'] += h.asked
        a, b = g.sort(keys, gone, True), h.sort(keys, gone, True); row['rule_differs'] += a != b
        want = sorted((x for x in range(n) if x not in gone), key=lambda x: keys[x]) + sorted(gone); good &= a == want  # stable, orphans last
    good &= not row['rule_differs'] and (gone_count > 0 or not row['original_differs'])
print(json.dumps(dict(result, rule_is_the_stable_order=bool(good)), indent=1)); sys.exit(0 if good else 1)
