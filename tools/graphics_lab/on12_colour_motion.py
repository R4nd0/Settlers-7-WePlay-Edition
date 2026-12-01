"""CPU preparation of original-colour motion and coverage MRTs.

This does not enable game history. The native caller must separately qualify
previous geometry/materials and provide independent source-alpha blending for
both private MRTs. Original COLOR0 instructions and alpha remain unchanged.
"""
from dataclasses import dataclass
import struct
import re
from tools.material_shaders.semantics import reflect
from . import on12_motion_program as vertex,on12_motion_pixel as pixel,on12_previous_source as previous

POLICY_MAGIC=0x4d433753

@dataclass(frozen=True)
class ColourMotionPixel:
    code:bytes
    motion_target:int
    reactive_target:int
    original_execution_offsets:tuple

@dataclass(frozen=True)
class AlphaDependencies:
    floats:tuple
    integers:tuple
    booleans:tuple
    samplers:tuple
    inputs:tuple
    texture_components:tuple
    binary_alpha:bool
    source_zero_coordinate_samplers:tuple

def alpha_dependencies(code):
    """Follow actual component writes to COLOR0.a and discard predicates.

    Colour-only lighting inputs are excluded by data flow, never by their names.
    Unknown operations fail if they reach coverage. This is preparation evidence;
    runtime geometry, UV, sampler and image-lifetime guards remain required.
    """
    instructions=pixel.checked(code);values={};binary={};definitions={};defined=set();visibility=set();source_zero_coordinates=set()
    def is_binary(token,component):
        kind=vertex.register_type(token);index=token&vertex.INDEX;swizzle=(token>>(16+2*component))&3
        if token&vertex.RELATIVE or (token>>24)&15 not in (0,6,11,13):return False
        if (kind,index) in definitions:return definitions[kind,index][swizzle] in (0,1)
        if kind==vertex.TEMP:return binary.get((kind,index,swizzle),False)
        return kind==vertex.BOOLEAN
    def read(token,component):
        kind=vertex.register_type(token);index=token&vertex.INDEX;swizzle=(token>>(16+2*component))&3
        if token&vertex.RELATIVE:raise ValueError('Relative alpha dependencies are unsupported.')
        if (token>>24)&15 in (9,10):return frozenset({('unsupported',kind,index)})
        if (kind,index) in defined:return frozenset()
        if kind==vertex.TEMP:return values.get((kind,index,swizzle),frozenset({('undefined',index,swizzle)}))
        names={vertex.FLOAT:'float',vertex.INTEGER:'integer',vertex.BOOLEAN:'boolean',vertex.INPUT:'input',17:'misc'}
        if kind in names:return frozenset({(names[kind],index,swizzle)})
        return frozenset({('unsupported',kind,index)})
    componentwise={1,2,3,4,5,10,11,12,13,18,19,35,88,90}
    scalar={6,7,14,15,32}
    for ins in instructions:
        if ins.opcode==vertex.COMMENT or ins.opcode==vertex.DCL or ins.opcode==0:continue
        if ins.opcode in (vertex.DEF,vertex.DEFI,vertex.DEFB):
            key=vertex.register_type(ins.words[1]),ins.words[1]&vertex.INDEX;defined.add(key)
            literal=struct.unpack('<4f',struct.pack('<4I',*ins.words[2:])) if ins.opcode==vertex.DEF else tuple(ins.words[2:])*4 if ins.opcode==vertex.DEFB else ins.words[2:]
            definitions[key]=literal;continue
        if ins.opcode in set(range(20,31))|set(range(38,46))|{94,96}:raise ValueError('Alpha dependencies require straight-line execution.')
        if ins.opcode==65:
            for c in range(4):visibility.update(read(ins.words[1],c))
            continue
        arity={1:2,2:3,3:3,4:4,5:3,6:2,7:2,8:3,9:3,10:3,11:3,12:3,13:3,14:2,15:2,16:2,17:3,18:4,19:2,32:3,35:2,66:3,88:4,90:4}
        if ins.opcode in arity and len(ins.words)!=arity[ins.opcode]+1:raise ValueError('Malformed alpha instruction operands.')
        destination=ins.words[1];kind=vertex.register_type(destination);index=destination&vertex.INDEX
        if kind==pixel.DEPTH:raise ValueError('Pixel depth writes require a separate coverage proof.')
        sources=ins.words[2:];components=[]
        for c in range(4):
            if ins.opcode==66 and len(sources)==2 and vertex.register_type(sources[1])==10:
                if ins.words[0]!=0x03000042 or sources[1]&vertex.RELATIVE:deps={('unsupported',ins.opcode,c)}
                else:
                    deps=set(read(sources[0],0))|set(read(sources[0],1))
                    if any(d[0]=='texture' and d[1]==0 for d in deps):source_zero_coordinates.add(sources[1]&vertex.INDEX)
                    deps.add(('texture',sources[1]&vertex.INDEX,c))
            elif ins.opcode in (8,9,16,17,90):
                deps=set()
                for n,token in enumerate(sources):
                    for lane in range(3 if ins.opcode==8 else 4 if ins.opcode in (9,16,17) else 2 if n<2 else 1):deps.update(read(token,lane))
            elif ins.opcode in componentwise|scalar:
                deps=set()
                for token in sources:deps.update(read(token,0 if ins.opcode in scalar else c))
            else:
                deps={('unsupported',ins.opcode,c)}
            components.append(frozenset(deps))
        binary_result=[(ins.opcode in (12,13)
            or ins.opcode in (1,5,10,11,35) and all(is_binary(token,c) for token in sources)
            or ins.opcode==88 and all(is_binary(token,c) for token in sources[1:])) and not destination&0x0f000000 for c in range(4)]
        for c in range(4):
            if destination&(1<<(16+c)):
                values[kind,index,c]=components[c]
                binary[kind,index,c]=binary_result[c]
    dependencies=set(values.get((pixel.OUTPUT,0,3),{('undefined',0,3)}))|visibility
    if any(d[0] in ('undefined','unsupported','misc') for d in dependencies):raise ValueError('Alpha reaches an unproved operation or value.')
    textures=tuple(sorted((d[1],d[2]) for d in dependencies if d[0]=='texture'))
    return AlphaDependencies(*(tuple(sorted({d[1] for d in dependencies if d[0]==name})) for name in ('float','integer','boolean')),
        tuple(sorted({d[0] for d in textures})),tuple(sorted((d[1],d[2]) for d in dependencies if d[0]=='input')),textures,binary.get((pixel.OUTPUT,0,3),False),tuple(sorted(source_zero_coordinates)))

def compose(code,motion_target):
    if type(motion_target)is not int or not 1<=motion_target<=3:raise ValueError('Invalid colour-motion MRT.')
    original=pixel.checked(code);occupied_temp=set();occupied_float=set();colours=set();colour_writes=[];motion_writes=[]
    for binding in reflect(code):
        if binding['register_set']=='float4':occupied_float.update(range(binding['register_index'],binding['register_index']+binding['register_count']))
    # Mirror only ordinary arithmetic. Flow, reads from output registers and
    # implicit destinations require a separate proof before extending coverage.
    arithmetic={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,32,35,36,88,90}
    for index,ins in enumerate(original):
        if ins.opcode in set(range(20,31))|set(range(38,46))|{94,96}:raise ValueError('Colour coverage requires straight-line execution.')
        for at in vertex.parameters(ins):
            token=ins.words[at];kind=vertex.register_type(token);number=token&vertex.INDEX
            if token&vertex.RELATIVE:raise ValueError('Relative colour coverage is unsupported.')
            if kind==vertex.TEMP:occupied_temp.add(number)
            if kind==vertex.FLOAT:occupied_float.add(number)
            if kind==pixel.OUTPUT:
                colours.add(number)
                if at!=1:raise ValueError('Output register reads cannot be mirrored.')
        if ins.opcode not in vertex.SETUP and ins.opcode!=65 and len(ins.words)>1 and vertex.register_type(ins.words[1])==pixel.OUTPUT:
            target=ins.words[1]&vertex.INDEX
            if target==0:
                if ins.opcode not in arithmetic:raise ValueError('Original colour write cannot be mirrored.')
                colour_writes.append(index)
            if target==motion_target:motion_writes.append(index)
    if not colour_writes or len(motion_writes)!=1 or motion_writes[0]!=len(original)-1 or original[motion_writes[0]].words[1]&vertex.MASK!=vertex.MASK:
        raise ValueError('Expected original colour and one final full motion output.')
    if not any(original[index].words[1]&0x80000 for index in colour_writes):raise ValueError('Original colour does not define alpha.')
    reactive=next((n for n in range(1,4) if n not in colours),None)
    free=[n for n in reversed(range(32)) if n not in occupied_temp]
    constant=next((n for n in reversed(range(224)) if n not in occupied_float),None)
    if reactive is None or len(free)<2 or constant is None:raise ValueError('No free colour coverage resources.')
    colour_shadow,motion_shadow=free[:2]
    def dst(kind,index,mask=15):return vertex.register(kind,index)|(mask<<16)
    def src(kind,index,component=None):return vertex.register(kind,index)|((0xe4 if component is None else component*0x55)<<16)
    def emit(op,*words):return [(len(words)<<24)|op,*words]
    setup=emit(vertex.DEF,dst(vertex.FLOAT,constant),0x3f800000,0,0,0)
    result=[0xffff0300];offsets=[];inserted=False
    for index,ins in enumerate(original):
        if not inserted and ins.opcode not in vertex.SETUP:result.extend(setup);inserted=True
        words=list(ins.words)
        if index==motion_writes[0]:words[1]=vertex.replaced(words[1],vertex.TEMP,motion_shadow)
        offsets.append(len(result)*4);result.extend(words)
        if index in colour_writes:
            mirror=list(ins.words);mirror[1]=vertex.replaced(mirror[1],vertex.TEMP,colour_shadow);result.extend(mirror)
    # Only complete confidence can replace background motion. An opaque draw
    # with rejected history overwrites it with z=0 instead of retaining a stale
    # background vector. Zero-alpha draws preserve both destination MRTs.
    result+=emit(2,dst(vertex.TEMP,motion_shadow,8),src(vertex.TEMP,motion_shadow,3),src(vertex.FLOAT,constant,0)|0x01000000)
    result+=emit(35,dst(vertex.TEMP,motion_shadow,8),src(vertex.TEMP,motion_shadow,3))
    result+=emit(88,dst(vertex.TEMP,motion_shadow,8),src(vertex.TEMP,motion_shadow,3)|0x01000000,src(vertex.FLOAT,constant,0),src(vertex.FLOAT,constant,1))
    result+=emit(5,dst(pixel.OUTPUT,motion_target,7),src(vertex.TEMP,motion_shadow),src(vertex.TEMP,motion_shadow,3))
    result+=emit(1,dst(pixel.OUTPUT,motion_target,8),src(vertex.TEMP,colour_shadow,3))
    result+=emit(2,dst(pixel.OUTPUT,reactive,1),src(vertex.FLOAT,constant,0),src(vertex.TEMP,motion_shadow,3)|0x01000000)
    result+=emit(1,dst(pixel.OUTPUT,reactive,6),src(vertex.FLOAT,constant,1))
    result+=emit(1,dst(pixel.OUTPUT,reactive,8),src(vertex.TEMP,colour_shadow,3))
    result.append(65535);converted=struct.pack('<'+'I'*len(result),*result)
    parsed=pixel.checked(converted)
    if len(converted)>65536 or sum(i.opcode not in vertex.SETUP for i in parsed)>512:raise ValueError('Colour motion exceeds the shader bound.')
    for index in colour_writes:
        words=original[index].words
        if struct.unpack_from('<'+'I'*len(words),converted,offsets[index])!=words:raise RuntimeError('Original colour execution changed.')
    return ColourMotionPixel(converted,motion_target,reactive,tuple(offsets))

def coverage_vertex(source,entry,field):
    """Compile original position and coverage UV only, retaining explicit registers.

    This removes colour-only vertex outputs before reflection. The native caller
    checks these observed registers are a subset of the original shader inputs.
    """
    if not isinstance(source,str) or len(source.encode())>previous.MAX_SOURCE or any(not re.fullmatch(previous.IDENT,n) for n in (entry,field)):
        raise ValueError('Invalid source-bound coverage vertex request.')
    clean=previous.masked(source);prefix='S7TemporalCoverage'
    if prefix in clean:raise ValueError('Coverage helper name collision.')
    signature=re.search(r'\b('+previous.IDENT+r')\s+'+re.escape(entry)+r'\s*\(\s*(?:in\s+)?('+previous.IDENT+r')\s+('+previous.IDENT+r')\s*\)',clean)
    if signature is None:raise ValueError('Expected the original structured vertex entry.')
    output,input_type,_=signature.groups();definition=re.search(r'\bstruct\s+'+re.escape(output)+r'\s*\{',clean)
    if definition is None:raise ValueError('Missing original vertex output structure.')
    end=previous.closing(clean,definition.end()-1,'{','}');body=clean[definition.end():end]
    positions=re.findall(r'\bfloat4\s+('+previous.IDENT+r')\s*:\s*POSITION0?\s*;',body)
    member=re.search(r'\b(?:float|half)([234]?)\s+'+re.escape(field)+r'\s*:\s*TEXCOORD\d+\s*;',body)
    if len(positions)!=1 or member is None:raise ValueError('Coverage needs explicit original position and texture coordinates.')
    width=int(member[1]) if member[1] else 1;coverage='v.'+field+''.join(',0' for _ in range(4-width))
    wrapper=source+f'\nstruct {prefix}Output{{float4 position:POSITION0;float4 coverage:TEXCOORD0;}};\n'
    wrapper+=f'{prefix}Output {prefix}({input_type} input){{{output} v={entry}(input);{prefix}Output o;o.position=v.{positions[0]};o.coverage=float4({coverage});return o;}}\n'
    return previous.compile_vertex(wrapper,prefix)

def annotate(guarded,raster,confidence,motion_target,coverage=None):
    """Carry the guarded input so native code can rederive the complete shader."""
    if any(type(n)is not int or not 0<=n<224 for n in (raster,confidence)) or raster==confidence:raise ValueError('Invalid colour-motion parameters.')
    result=compose(guarded,motion_target)
    if coverage is None:payload=struct.pack('<7I',POLICY_MAGIC,1,motion_target,result.reactive_target,raster,confidence,len(guarded)//4)+guarded
    else:
        vertex.checked(coverage)
        payload=struct.pack('<8I',POLICY_MAGIC,2,motion_target,result.reactive_target,raster,confidence,len(guarded)//4,len(coverage)//4)+guarded+coverage
    count=len(payload)//4
    if count>32767:raise ValueError('Colour policy metadata exceeds its bound.')
    comment=struct.pack('<I',(count<<16)|vertex.COMMENT)+payload
    converted=result.code[:4]+comment+result.code[4:]
    if len(converted)>65536:raise ValueError('Annotated colour-motion shader exceeds its bound.')
    pixel.checked(converted)
    return ColourMotionPixel(converted,motion_target,result.reactive_target,tuple(n+len(comment) for n in result.original_execution_offsets))

def inspect_policy(code,motion,raster,confidence):
    annotations=[ins for ins in pixel.checked(code) if ins.opcode==vertex.COMMENT and len(ins.words)>1 and ins.words[1]==POLICY_MAGIC]
    if len(annotations)!=1:raise ValueError('One explicit colour-motion policy is required.')
    ins=annotations[0];words=ins.words
    if (len(words)<12 or words[2] not in(1,2) or words[3]!=motion or words[5]!=raster or words[6]!=confidence):raise ValueError('Colour policy metadata disagrees with its bindings.')
    start=8 if words[2]==1 else 9;count=words[7];uv_count=0 if words[2]==1 else words[8]
    if count<4 or words[2]==2 and uv_count<4 or len(words)!=start+count+uv_count:raise ValueError('Colour policy source extents disagree.')
    if uv_count:vertex.checked(struct.pack('<'+'I'*uv_count,*words[start+count:]))
    guarded=struct.pack('<'+'I'*count,*words[start:start+count]);expected=compose(guarded,motion)
    stripped=code[:ins.offset]+code[ins.offset+len(words)*4:]
    if expected.code!=stripped or expected.reactive_target!=words[4]:raise ValueError('Colour policy cannot rederive its shader.')
    dependencies=alpha_dependencies(guarded)
    if not dependencies.binary_alpha or (0,3) not in dependencies.texture_components or any(s==0 and c<3 for s,c in dependencies.texture_components):
        raise ValueError('Colour history has unproved opacity dependencies.')
    if set(dependencies.source_zero_coordinate_samplers)&set(dependencies.samplers):raise ValueError('Coverage sampling depends on the mutable source alpha.')
    return expected.reactive_target
