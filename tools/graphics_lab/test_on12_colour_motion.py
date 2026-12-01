"""Original colour instructions and transparent/opaque MRT coverage contracts."""
import struct
import unittest
from . import on12_colour_motion as colour,on12_motion_program as vertex,on12_motion_pixel as pixel,on12_previous_source as compiler,on12_alpha_history_program as alpha

def shader(extra=()):
    # Original colour and a separate, final synthetic motion result. No game IO.
    words=[0xffff0300,0x02000001,0x800f0800,0xa0e40000,*extra,0x02000001,0x800f0801,0xa0e40001,0xffff]
    return struct.pack('<'+'I'*len(words),*words)

def blend(source,destination):
    a=source[3]
    return tuple(source[n]*a+destination[n]*(1-a) for n in range(4))

class Tests(unittest.TestCase):
    def test_alpha_dependent_secondary_sampling_is_rejected(self):
        source='''sampler2D Surface:register(s0);sampler2D Noise:register(s2);
float4 Color(float2 uv:TEXCOORD0):COLOR0 {float4 b=tex2D(Surface,uv);float n=tex2D(Noise,uv+b.aa).r;return float4(b.rgb,step(.3,b.a*n));}'''
        raw=compiler.compile_shader(source,'Color','ps_3_0');dependencies=colour.alpha_dependencies(raw)
        self.assertIn(2,dependencies.source_zero_coordinate_samplers)
        motion=pixel.merge_pixel(raw,4,5)
        with self.assertRaises(ValueError):alpha.guard_alpha_history(motion.code,motion.target,material_qualifier=(motion.confidence_register,1),colour_coverage=True)

    def test_colour_alpha_history_requires_binary_alpha_and_excludes_rgb_from_coverage(self):
        source='''sampler2D Diffuse:register(s0);sampler2D Noise:register(s2);sampler2D Light:register(s3);float4 Sky:register(c6);
float4 Color(float2 uv:TEXCOORD0):COLOR0 {float4 base=tex2D(Diffuse,uv);float noise=tex2D(Noise,uv*8).r;
float3 lighting=tex2Dproj(Light,float4(uv,1,1)).rgb*Sky.rgb;return float4(base.rgb*lighting,step(.3,base.a*noise));}'''
        for expression,eligible in (('base.a*noise',True),('base.r*noise',False)):
            raw=compiler.compile_shader(source.replace('base.a*noise',expression),'Color','ps_3_0')
            motion=pixel.merge_pixel(raw,4,5)
            with self.assertRaises(ValueError):alpha.guard_alpha_history(motion.code,motion.target,material_qualifier=(motion.confidence_register,1))
            if eligible:
                guarded=alpha.guard_alpha_history(motion.code,motion.target,material_qualifier=(motion.confidence_register,1),colour_coverage=True)
                composed=colour.compose(guarded.code,motion.target)
                self.assertEqual(composed.reactive_target,2)
                dependencies=colour.alpha_dependencies(raw)
                self.assertTrue(dependencies.binary_alpha)
                self.assertEqual(dependencies.samplers,(0,2))
                self.assertEqual(dependencies.floats,())
                with self.assertRaises(ValueError):alpha.guard_alpha_history(motion.code,motion.target,colour_coverage=True)
            else:
                with self.assertRaises(ValueError):alpha.guard_alpha_history(motion.code,motion.target,material_qualifier=(motion.confidence_register,1),colour_coverage=True)

    def test_alpha_dependencies_exclude_colour_only_lighting(self):
        # Sample s0; change RGB with lighting c6; preserve sampled alpha.
        words=[0xffff0300,0x03000042,0x800f0000,0x90e40000,0xa0e40800,
               0x03000005,0x80070000,0x80e40000,0xa0e40006,
               0x02000001,0x800f0800,0x80e40000,0xffff]
        raw=struct.pack('<'+'I'*len(words),*words)
        observed=colour.alpha_dependencies(raw)
        self.assertEqual(observed.samplers,(0,))
        self.assertEqual(observed.texture_components,((0,3),))
        self.assertEqual(observed.floats,())
        # If RGB controls opacity, it must appear in coverage dependencies.
        words[-2]=0x80000000
        rgb_alpha=colour.alpha_dependencies(struct.pack('<'+'I'*len(words),*words))
        self.assertIn((0,0),rgb_alpha.texture_components)
        self.assertIn(6,rgb_alpha.floats)

    def test_original_colour_execution_words_remain_exact(self):
        raw=shader();result=colour.compose(raw,1);before=pixel.checked(raw)
        self.assertEqual((result.motion_target,result.reactive_target),(1,2))
        self.assertEqual(len(result.original_execution_offsets),len(before))
        for i,ins in enumerate(before):
            if vertex.register_type(ins.words[1])==pixel.OUTPUT and ins.words[1]&vertex.INDEX==0:
                self.assertEqual(struct.unpack_from('<'+'I'*len(ins.words),result.code,result.original_execution_offsets[i]),ins.words)
        parsed=pixel.checked(result.code)
        targets={i.words[1]&vertex.INDEX for i in parsed if i.opcode not in vertex.SETUP and vertex.register_type(i.words[1])==pixel.OUTPUT}
        self.assertEqual(targets,{0,1,2})

    def test_no_private_mrt_or_unsupported_colour_write_is_rejected(self):
        extra=(0x02000001,0x800f0802,0xa0e40000,0x02000001,0x800f0803,0xa0e40000)
        with self.assertRaises(ValueError):colour.compose(shader(extra),1)
        with self.assertRaises(ValueError):colour.compose(shader(),0)
        bad=list(struct.unpack('<8I',shader()));bad[1]=0x03000042;bad.insert(4,0xa0e40800)
        with self.assertRaises(ValueError):colour.compose(struct.pack('<'+'I'*len(bad),*bad),1)

    def test_alpha_holes_preserve_background_and_new_opaque_objects_invalidate_it(self):
        background=(7.,-4.,12.,1.)
        for valid in (False,True):
            xyz=(2.,3.,5.) if valid else (0.,0.,0.)
            self.assertEqual(blend((*xyz,0.),background),background)
            self.assertEqual(blend((*xyz,1.),background),(*xyz,1.))
            reactive_before=(.7,0.,0.,1.)
            self.assertEqual(blend((0. if valid else 1.,0.,0.,0.),reactive_before),reactive_before)
            self.assertEqual(blend((0. if valid else 1.,0.,0.,1.),reactive_before)[0],0. if valid else 1.)
        # A partial overlay must not acquire fully trusted motion confidence.
        self.assertLess(blend((2.,3.,5.,.5),background)[3],1.)

if __name__=='__main__':unittest.main()
