#!/usr/bin/env python3
"""Action points of trees and animals: Gold, corrected Gold and Ubisoft History bit for bit on a CPU model.

No game process is touched. The original routines of both editions run, for Gold also with the compiled bridges of
native/crossplay_gold_action_point_rounding.h at their four places:
  forester  0x721620 with 0x721340 (place of a new tree) and 0x73b770 (work point), Ubisoft 0x73c4d0/0x73c150, 0x734ad0
  animals   0x724f00 (action and middle point), Ubisoft 0x747170
Replaced on both sides alike: the map's blocking test ("free") and the path search ("goal k"). Gold's sin, cos and sqrt
come from a DLL and are modelled with fsin, fcos and fsqrt; the libraries themselves are not compared. The world's
predicate is a stand-in that answers yes or no.
Needs private analysis images, pefile and unicorn, and the x86 program crossplay_gold_action_point_rounding_tests.exe.
  python -B tools/gold/verify_action_points.py --gold gold.exe --ubisoft ubi.exe --program <the test program>
Exit 0: corrected Gold equals Ubisoft in every place, work point and action point, and the inactive bridges equal the
uncorrected game. Middle points of deer and boar are counted only: they are not corrected.
"""
import argparse, collections, json, random, struct, sys
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_HOOK_CODE, UC_MODE_32
from unicorn import x86_const as X

A = argparse.ArgumentParser(); A.add_argument('--gold', required=True); A.add_argument('--ubisoft', required=True)
A.add_argument('--program', required=True); A.add_argument('--cases', type=int, default=2500); o = A.parse_args()
pf = lambda *x: struct.pack('<%df' % len(x), *x)
pi = lambda *x: struct.pack('<%dI' % len(x), *[v & 0xffffffff for v in x])
uf = lambda b: struct.unpack('<%df' % (len(b) // 4), bytes(b))
f32 = lambda x: uf(pf(x))[0]
D, S, B = 0x20000000, 0x30000000, 0x50000000; RET = D + 0xf0000

class Cpu:
    def __init__(s, path):
        pe = pefile.PE(path, fast_load=True); base = pe.OPTIONAL_HEADER.ImageBase; image = bytes(pe.get_memory_mapped_image())
        s.u = Uc(UC_ARCH_X86, UC_MODE_32); s.u.mem_map(base, (len(image) + 4095) & ~4095); s.w(base, image)
        for at, size in ((D, 0x100000), (S, 0x20000), (0, 0x1000)): s.u.mem_map(at, size)
    def w(s, a, b): s.u.mem_write(a, bytes(b))
    def r(s, a, n): return bytes(s.u.mem_read(a, n))
    def p(s, a): return struct.unpack('<I', s.r(a, 4))[0]
    def reg(s, n): return s.u.reg_read(getattr(X, 'UC_X86_REG_' + n))
    def call(s, f, args=b'', **regs):
        sp = S + 0x18000; s.w(sp, pi(RET) + args)
        start = dict(ESP=sp, EBP=S + 0x1c000, FPCW=0x27f, FPSW=0, FPTAG=0xffff, MXCSR=0x1f80, EAX=0, EBX=0, ECX=0, EDX=0, ESI=0, EDI=0)
        for k, v in {**start, **regs}.items(): s.u.reg_write(getattr(X, 'UC_X86_REG_' + k), v)
        s.u.emu_start(f, RET, count=2000000); assert s.reg('EIP') == RET, hex(s.reg('EIP'))
        return s.reg('EAX')
    def stub(s, at, function, pop):
        """The routine becomes "ret pop"; function(cpu, esp) gives eax or None."""
        s.w(at, b'\xc2' + struct.pack('<H', pop))
        def hook(u, pc, n, _):
            v = function(s, s.reg('ESP'))
            if v is not None: u.reg_write(X.UC_X86_REG_EAX, v)
        s.u.hook_add(UC_HOOK_CODE, hook, begin=at, end=at)

def pair():
    g, h = Cpu(o.gold), Cpu(o.ubisoft)
    g.w(0xdc5430, b'\xd9\xff\xc3'); g.w(0xdc542a, b'\xd9\xfe\xc3'); g.w(0xdc5424, b'\xd9\xfa\xc3')  # DLL cos, sin, sqrt
    load(g); return g, h

pe = pefile.PE(o.program); pe.relocate_image(B); code = bytes(pe.get_memory_mapped_image())
rva = next(e.address for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.name and b'ActionPointBridges' in e.name)
rotation, animal, probe = struct.unpack('<3I', code[rva:rva + 12])
SITES = ((0x72148b, 5, rotation), (0x72170e, 5, rotation), (0x73b7e7, 5, rotation), (0x724fb0, 10, animal))
def load(c):
    c.u.mem_map(B, (len(code) + 4095) & ~4095); c.w(B, code); c.old = {a: c.r(a, n) for a, n, _ in SITES}
def mode(c, m):
    for a, n, b in SITES: c.w(a, c.old[a] if m == 'gold' else (b'\xe8' + struct.pack('<i', b - a - 5)).ljust(n, b'\x90'))
    c.w(probe, b'\x50\x31\xc0\x83\xf8' + (b'\x01' if m == 'active' else b'\x00') + b'\x58\xc3')  # sets ZF only
    c.u.ctl_remove_cache(0x721000, 0x73c000); c.u.ctl_remove_cache(probe, probe + 16)

# --- animals
ag, ah = pair(); V, s0, s1 = D + 0x100, D + 0x200, D + 0x210
T, PR, MG, TB, PP, AC, OU = (D + 0x1000 * i for i in range(1, 8))
for c in (ag, ah): c.w(s0, b'\x8d\x41\x10\xc3'); c.w(s1, b'\xd9\x41\x18\xc3'); c.w(V, pi(s0, s1)); c.w(TB, pi(PP))
ag.w(0x10f835c, pi(PR)); ag.w(PR + 0x1b4, pi(MG)); ag.w(MG + 4, pi(TB)); ah.w(0x13a5214, pi(PR)); ah.w(PR + 0x174, pi(MG)); ah.w(MG, pi(TB))
KIND = [(150, 0, 15, 18, 140), (160, 0, -45, 11, 137), (160, 0, 10, 10, 160), (130, 0, 10, 10, 130), (200, 0, 0, 0, 150)]  # deer, boar, sheep
def animals(pos, angle, kind):
    out = []
    for c in (ag, ah):
        c.w(AC, pf(*kind) + pi(0)); c.w(OU, bytes(24)); c.w(T + 4, pi(0)); c.w(T + 0x2c, pi(V)); c.w(T + 0x3c, pf(*pos) + pf(angle))
        if c is ag: c.w(PP + 0xf8, pi(AC, AC + 24)); c.w(T + 0x188, pi(OU, OU + 24, OU + 24)); c.call(0x724f00, pi(T))
        else: c.w(PP + 0xdc, pi(AC, AC + 24)); c.w(T + 0x17c, pi(OU, OU + 24, OU + 24)); c.call(0x747170, ECX=T)
        out.append(uf(c.r(OU, 16)))
    return out

# --- forester
fg, fh = pair(); HEAP, GO = D + 0x40000, D + 0x80000; state = {}
LG, RN, FP, FM, FB, FQ, FA, BX, CE, FO, AN, GV = (D + 0x1000 * i for i in range(1, 13)); W, OT = D + 0x20000, D + 0x21000
def push(c, vec, val, first):
    b, e, cap = struct.unpack('<3I', c.r(vec + first, 12))
    if b == 0: b = e = HEAP; cap = HEAP + 0x30000
    assert e < cap; c.w(e, c.r(val, 8)); c.w(vec + first, pi(b, e + 8, cap))
def search(c, vec, answer):
    b, e = struct.unpack('<2I', c.r(vec, 8)); n = (e - b) // 8; state['goals'] = c.r(b, e - b); c.w(answer, pi(state['pick'] % n if n else 0)); return int(n > 0)
fg.w(0x721231, b'\xb0\x01\xe9' + struct.pack('<i', 0x721264 - 0x721238))  # accept after the distance test
fg.stub(0x4f0220, lambda c, sp: push(c, c.p(sp + 4), c.p(sp + 12), 4), 12); fg.stub(0x746650, lambda c, sp: 0, 0)
fg.stub(0x746db0, lambda c, sp: search(c, c.p(c.p(0x10f8354) + 0x24) + 4, c.p(c.reg('ECX') + 4)), 8); fg.stub(0xbae7ec, lambda c, sp: 0, 0)
fh.w(0x6ea980, b'\xc7\x01\0\0\0\0\x8b\xc1\xc3'); fh.stub(0x59e030, lambda c, sp: push(c, c.reg('ECX'), c.p(sp + 4), 0), 4)
fh.stub(0x99db10, lambda c, sp: 0, 0); fh.stub(0x99e220, lambda c, sp: search(c, c.reg('ECX'), c.p(c.p(sp + 8) + 4)), 8); fh.stub(0x4c42a0, lambda c, sp: 0, 0)
fg.w(0x10f8354, pi(LG)); fh.w(0x13a5220, pi(LG)); fg.w(0x10f835c, pi(FP)); fh.w(0x13a5214, pi(FP))
for c in (fg, fh):
    c.w(LG + 0x10, pi(RN)); c.w(LG + 0x24, pi(GV)); c.w(FB, pi(FQ)); c.w(FA, pf(-192, 0, 0, 0, 115) + pi(0)); c.w(BX, pf(-50, -50, 50, 50))
fg.w(FP + 0x19c, pi(FM)); fg.w(FM + 4, pi(FB)); fh.w(FP + 0x15c, pi(FM)); fh.w(FM, pi(FB))
fg.w(FQ + 0xc, pi(BX, BX + 16)); fh.w(FQ + 0x48, pi(FA, FA + 24)); fh.w(FQ + 8, pi(BX, BX + 16))
def tree(centre, radius, seed, pick):
    state['pick'] = pick; out = []
    for c in (fg, fh):
        c.w(CE, pf(*centre)); c.w(RN, pi(seed, 0)); c.w(FO, bytes(8)); c.w(AN, pf(0.)); c.w(GV, bytes(16)); c.w(GV + (4 if c is fg else 0), pi(GO, GO, GO + 0x10000))
        if c is fg: c.w(FQ + 0x60, pi(FA, FA + 24)); r = c.call(0x721620, pi(FO, AN) + pf(radius) + pi(1000, 4), ECX=CE)
        else: c.u.reg_write(X.UC_X86_REG_XMM3, struct.unpack('<I', pf(radius))[0]); r = c.call(0x73c4d0, pi(CE, 1000, 0, 4), ECX=FO, EDX=AN)
        assert r & 255 == 1; out.append(dict(place=c.r(FO, 8), angle=c.r(AN, 4), goals=state['goals'], draws=c.r(RN, 8)))
    return out
def work(c, t):
    a = (0x334, 0x33c, 0x340, 0x344, 0x73b770) if c is fg else (0x31c, 0x324, 0x328, 0x32c, 0x734ad0)
    c.w(W + a[0], t['place']); c.w(W + a[1], t['angle']); c.w(W + a[2], b'\x01'); c.w(W + a[3], pi(0)); c.w(OT, bytes(0x20))
    assert c.call(a[4], pi(OT, OT + 8, OT + 16), ECX=W) & 255 == 1; return c.r(OT, 20)

result, kept = {}, {}
for m in ('gold', 'active', 'inactive'):
    n = collections.Counter({k: 0 for k in ('animal_action_points', 'animal_middle_points', 'tree_places', 'tree_goal_lists', 'work_points', 'draws_or_angles')})
    raw = []; mode(ag, m); mode(fg, m); rnd = random.Random(77)
    for i in range(o.cases):
        p, q = animals((f32(rnd.uniform(20000, 180000)), f32(rnd.uniform(20000, 180000))), f32(rnd.uniform(-90, 270)), KIND[i % 5])
        n['animal_action_points'] += p[:2] != q[:2]; n['animal_middle_points'] += p[2:] != q[2:]
        a, b = tree((f32(rnd.uniform(20000, 180000)), f32(rnd.uniform(20000, 180000))), f32(rnd.choice((1500, 2000, 2500, 3000, 3500))), rnd.getrandbits(32), rnd.randrange(1000))
        v, w = work(fg, a), work(fh, b); raw.append((p, tuple(a.values()), v))
        n['draws_or_angles'] += (a['draws'], a['angle']) != (b['draws'], b['angle']); n['tree_places'] += a['place'] != b['place']
        n['tree_goal_lists'] += a['goals'] != b['goals']; n['work_points'] += v != w
    result[m] = dict(n); kept[m] = raw
corrected = all(v == 0 for k, v in result['active'].items() if k != 'animal_middle_points'); inactive = kept['gold'] == kept['inactive']
print(json.dumps(dict(cases=o.cases, differ_from_ubisoft=result, compiled_equals_ubisoft=corrected, inactive_equals_gold=inactive), indent=1))
sys.exit(0 if corrected and inactive else 1)
