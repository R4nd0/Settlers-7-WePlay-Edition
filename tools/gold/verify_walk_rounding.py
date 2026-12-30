"""Compare the compiled corrections with the original x86 code of Gold and Ubisoft on a modeled CPU.

path     node lists of settlers and animals: whole routines 0x746f40 / 0x99e3d0 (tools/gold/verify_path_points.py)
time     distance / speed cut to milliseconds: 0x73ce46-0x73ce5b / 0x73f861-0x73f876
target   random animal target: 0x72b250-0x72b2ef / 0x72f2ea-0x72f37e, random draws included
heading  degrees and quarter turn from the same float angle: 0x73cfdb-0x73cffe / 0x73fa78-0x73fa9c;
         atan2 before it is a DLL import in Gold (0xebf7f8) and is NOT compared
guard    fingerprints in crossplay_gold_walk_rounding.h against the Gold image
Needs private analysis images, pefile and unicorn, and three x86 programs built from native/ into one folder:
crossplay_path_point_oracle, crossplay_movement_time_oracle, crossplay_gold_walk_rounding_tests. No game is started; only the temporary files of the programs are written there.
  python -B tools/gold/verify_walk_rounding.py --gold gold.exe --ubisoft ubi.exe --programs FOLDER"""
import argparse,sys,types,struct,random,subprocess,re,json
from pathlib import Path
REPO=Path(__file__).resolve().parents[2]
parser=argparse.ArgumentParser(description=__doc__,formatter_class=argparse.RawDescriptionHelpFormatter)
for name in ('gold','ubisoft','programs'):parser.add_argument('--'+name,required=True,type=Path)
options=parser.parse_args()
sys.path[:0]=[str(REPO/'tools/gold')]
import pefile
class Image:
    def __init__(s,kind,path,types=()):
        pe=pefile.PE(str(path),fast_load=True);s.base=pe.OPTIONAL_HEADER.ImageBase;s.mapped=bytes(pe.get_memory_mapped_image());s.size=len(s.mapped)
m=types.ModuleType('emulate_event_payloads');m.Image=Image;sys.modules['emulate_event_payloads']=m
import verify_path_points as pp
from unicorn import *;from unicorn.x86_const import *
GOLD,UBI=str(options.gold),str(options.ubisoft)
pf=lambda x:struct.pack('<f',x)
uf=lambda b:struct.unpack('<f',bytes(b))[0]
f32=lambda x:uf(pf(x))
bits=lambda x:struct.unpack('<I',pf(x))[0]
def oracle(name,data,n):
    a,b=options.programs/(name+'.in.bin'),options.programs/(name+'.out.bin');a.write_bytes(data)
    subprocess.run([str((options.programs/name).resolve()),str(a),str(b)],check=True,timeout=60);r=b.read_bytes();assert len(r)==n;return r
class Cpu:
    S,D=0x30000000,0x20000000
    def __init__(s,path):
        im=Image('',path);s.im=im;s.u=u=Uc(UC_ARCH_X86,UC_MODE_32);u.mem_map(im.base,(im.size+4095)&~4095);u.mem_write(im.base,im.mapped)
        u.mem_map(s.S,0x10000);u.mem_map(s.D,0x10000)
    def reset(s,**r):
        u=s.u
        for k,v in dict(FPCW=0x27f,FPSW=0,FPTAG=0xffff,MXCSR=0x1f80,**r).items():u.reg_write(globals()['UC_X86_REG_'+k],v)
    def w(s,at,b):s.u.mem_write(at,b)
    def r(s,at,n=4):return s.u.mem_read(at,n)
g,h=Cpu(GOLD),Cpu(UBI);res={}
rnd=random.Random(17486)
# ---- path
G,H=pp.Original('gold',GOLD),pp.Original('ubisoft',UBI)
cases=[[(1092,1308,4),(1096,1307,1),(1097,1306,1),(1098,1304,2)]]
for _ in range(4000):                       # neighbouring quadtree cells as a settler crosses them
    x,y=rnd.randrange(200,1800),rnd.randrange(200,1800);n=[]
    for _ in range(rnd.randrange(2,9)):
        side=rnd.choice((1,1,1,2,2,4,8,16));n.append((x&-side,y&-side,side));x=(x&-side)+rnd.choice((-1,0,side));y=(y&-side)+rnd.choice((-1,0,side))
    cases.append(n)
ops=b'';want=b'';dif=pts=dp=0
for c in cases:
    a,o=G.run(c);b,_=H.run(c);assert len(a)==len(b)==len(o)
    ops+=b''.join(struct.pack('<5fI',*x) for x in o);want+=b''.join(struct.pack('<2I',*p) for p in b);pts+=len(b);d=sum(p!=q for p,q in zip(a,b));dp+=d;dif+=d>0
assert oracle('crossplay_path_point_oracle.exe',ops,len(want))==want
a,b=(pp.Original.run(k,cases[0])[0] for k in(G,H));f=[[tuple(uf(struct.pack('<I',v)) for v in p) for p in k] for k in(a,b)]
assert (109597.5,130802.5) in f[0] and (109597.4921875,130802.4921875) in f[1] and (109602.5,130797.5) in f[0]
res['path']={'node_lists':len(cases),'points':pts,'gold_lists_differ':dif,'gold_points_differ':dp,'compiled_equals_ubisoft':True,'fisher_reproduced':True}
# ---- travel time
def tg(d,v):
    e=g.S+0xe000;g.reset(ESP=e,EBP=e+0x50);g.w(e+0x18,pf(d));g.w(e+0x14,pf(v));g.w(0x1110898,struct.pack('<I',1));g.u.emu_start(0x73ce46,0x73ce5b,count=100);return g.u.reg_read(UC_X86_REG_EAX)
def th(d,v):
    e=h.S+0xe000;h.reset(ESP=e,EBP=e+0x50);h.w(e+0x14,pf(d));h.u.reg_write(UC_X86_REG_XMM3,bits(v));h.u.emu_start(0x73f861,0x73f876,count=50);return h.u.reg_read(UC_X86_REG_ECX)
assert (tg(9.,f32(.2)),th(9.,f32(.2)))==(44,45)
T=[(f32(rnd.randrange(1,8000)*.5),f32(rnd.choice((.2,.3,.4,.4*1.15,.4*1.3)))) for _ in range(3000)]+[(f32(rnd.uniform(1,4000)),f32(rnd.choice((.2,.3,.4)))) for _ in range(6000)]
A=[tg(*c) for c in T];B=[th(*c) for c in T]
out=oracle('crossplay_movement_time_oracle.exe',b''.join(struct.pack('<2f',*c) for c in T),4*len(T));assert list(struct.unpack('<%di'%len(T),out))==B
res['time']={'cases':len(T),'gold_differs_half_unit_distances_of_3000':sum(x!=y for x,y in zip(A[:3000],B)),'gold_differs_random_distances_of_6000':sum(x!=y for x,y in zip(A[3000:],B[3000:])),'compiled_equals_ubisoft':True}
# ---- random target
def rg(seed,pos,r):
    e=g.S+0xe000;b=g.S+0xe100;d=g.D;g.reset(ESP=e,EBP=b,EDI=d,EAX=d+16,EBX=d+64)
    g.w(d,struct.pack('<2I',seed,0));g.w(d+16,struct.pack('<2f',*pos));g.w(b-4,pf(r));g.w(b+8,pf(-r));g.w(b-8,pf(-r));g.w(b-0x28,struct.pack('<d',r-(-r)))
    o=[]
    k=g.u.hook_add(UC_HOOK_CODE,lambda u,pc,n,_:o.append(uf(u.mem_read(b-(0x10 if pc==0x72b2b1 else 0x14),4))) if pc in(0x72b2b1,0x72b2da) else None,begin=0x72b2b1,end=0x72b2da)
    g.u.emu_start(0x72b259,0x72b2ef,count=200);g.u.hook_del(k)
    return bytes(g.r(b-0x1c,8)),o,bytes(g.r(d,8))
def rh(seed,pos,r):
    e=h.S+0xe000;b=h.S+0xe100;d=h.D;h.reset(ESP=e,EBP=b,EAX=d+16)
    for n,v in((2,2*r),(3,-r),(4,65535.),(5,100.)):h.u.reg_write(globals()['UC_X86_REG_XMM%d'%n],bits(v))
    h.w(d,struct.pack('<2I',seed,0));h.w(d+16,struct.pack('<2f',*pos));h.w(b+0xc,struct.pack('<I',d))
    h.u.emu_start(0x72f2ea,0x72f37e,count=200);return bytes(h.r(e+0x10,8)),bytes(h.r(d,8))
R=[(rnd.getrandbits(32),(f32(rnd.uniform(2000,200000)),f32(rnd.uniform(2000,200000))),f32(rnd.choice((200,300,500,750,1000,1500,2000)))) for _ in range(6000)]
rows=b'';HG=[];HH=[]
for c in R:
    p,o,s=rg(*c);q,t=rh(*c);assert s==t and len(o)==2,'random draws';HG.append(p);HH.append(q);rows+=b''.join(struct.pack('<i2f',k,o[k],c[2]) for k in(0,1))
v=struct.unpack('<%df'%(2*len(R)),oracle('crossplay_gold_walk_rounding_tests.exe',rows,8*len(R)))
fixed=[pf(v[2*i]+c[1][0])+pf(v[2*i+1]+c[1][1]) for i,c in enumerate(R)];assert fixed==HH
res['target']={'cases':len(R),'gold_targets_differ':sum(a!=b for a,b in zip(HG,HH)),'draws_equal':True,'compiled_equals_ubisoft':True}
# ---- heading
import math
def hg(a):
    e=g.S+0xe000;g.reset(ESP=e,EBP=g.S+0xe100,ESI=g.D);g.w(e+0x18,pf(a));g.u.emu_start(0x73cfdb,0x73cffe,count=50);return bytes(g.r(e+0x18))
def hh(a):
    e=h.S+0xe000;h.reset(ESP=e,EBP=h.S+0xe100,ESI=h.D);h.u.reg_write(UC_X86_REG_XMM1,bits(a));h.u.emu_start(0x73fa78,0x73fa9c,count=50);return struct.pack('<I',h.u.reg_read(UC_X86_REG_XMM1)&0xffffffff)
D=[f32(math.atan2(-rnd.uniform(-3000,3000),rnd.uniform(-3000,3000))) for _ in range(5000)]+[f32(math.atan2(-rnd.randrange(-40,40)*12.5,rnd.randrange(1,40)*12.5)) for _ in range(1000)]
P=[hg(a) for a in D];Q=[hh(a) for a in D]
v=struct.unpack('<%df'%len(D),oracle('crossplay_gold_walk_rounding_tests.exe',b''.join(struct.pack('<i2f',2,a,0) for a in D),4*len(D)));assert [pf(x) for x in v]==Q
res['heading']={'cases':len(D),'gold_headings_differ':sum(p!=q for p,q in zip(P,Q)),'compiled_equals_ubisoft':True,'atan2_libraries_compared':False}
# ---- fingerprints
def fnv(a,n):
    x=14695981039346656037
    for c in g.im.mapped[a-g.im.base:a-g.im.base+n]:x=((x^c)*1099511628211)&(2**64-1)
    return x
t=(REPO/'native'/'crossplay_gold_walk_rounding.h').read_text()
k=[(int(a,16),int(n),int(v,16)) for a,n,v in re.findall(r'\{(0x[0-9a-f]+),(\d+),(0x[0-9a-f]+)ull\}',t)];assert len(k)==7 and all(fnv(a,n)==v for a,n,v in k)
res['guard']={'regions':len(k),'match_gold_image':True}
print(json.dumps(res,indent=1))
