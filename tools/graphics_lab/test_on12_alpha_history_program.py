"""CPU preparation only; these tests do not establish runtime texture history."""
import math
import os
import struct
import unittest
from . import on12_alpha_history_program as history,on12_previous_source as compiler,on12_motion_pixel as pixel,on12_motion_program as vertex


class ReferenceTests(unittest.TestCase):
    def test_exact_alpha_and_invalid_values(self):
        for value in (0,1,17/255,.5):self.assertTrue(history.stable_alpha(value,value))
        for current,previous in ((0,1),(.5,.5+1e-7),(math.nan,0),(1,math.inf),(-1,-1),(2,2)):
            self.assertFalse(history.stable_alpha(current,previous))


@unittest.skipUnless(os.name=='nt','Windows CPU shader compiler')
class ProgramTests(unittest.TestCase):
    def prepare(self,body,extra=''):
        source='sampler2D source:register(s0);'+extra+'float4 PS(float2 uv:TEXCOORD0):COLOR0{'+body+'}'
        return pixel.merge_pixel(compiler.compile_shader(source,'PS','ps_3_0'),1,2)

    def test_preserves_color_and_redirects_only_auxiliary_motion_before_masking(self):
        merged=self.prepare('float a=tex2D(source,uv*2+.1).a;clip(a-.4);return float4(uv,0,a);')
        guarded=history.guard_alpha_history(merged.code,merged.target)
        original=pixel.checked(merged.code);actual={i.offset:i.words for i in pixel.checked(guarded.code)}
        changes=[]
        for index,(offset,instruction)in enumerate(zip(guarded.original_execution_offsets,original)):
            words=actual[offset]
            if words!=instruction.words:
                changes.append(index);self.assertEqual(instruction.words[1]&vertex.INDEX,merged.target)
                self.assertEqual(history.register_type(instruction.words[1]),history.OUTPUT)
                self.assertEqual(history.register_type(words[1]),history.TEMP)
                self.assertEqual(words[1]&vertex.INDEX,guarded.motion_shadow_register)
                self.assertEqual(words[0],instruction.words[0]);self.assertEqual(words[2:],instruction.words[2:])
            else:self.assertEqual(words,instruction.words)
        self.assertEqual(changes,[len(original)-1])
        self.assertLess(guarded.history_sample_offset,guarded.original_sample_offset)
        current=actual[guarded.original_sample_offset];previous=actual[guarded.history_sample_offset]
        self.assertEqual(current[2],previous[2]);self.assertEqual(previous[3]&vertex.INDEX,15)
        self.assertEqual(previous[1]&vertex.MASK,vertex.MASK)
        self.assertEqual(guarded.target,merged.target)
        self.assertTrue(any(i.opcode==vertex.DEF and i.words[1]&vertex.INDEX==guarded.zero_register for i in pixel.checked(guarded.code)))

    def test_rgb_dependencies_are_rejected(self):
        merged=self.prepare('float4 color=tex2D(source,uv);clip(color.a-.4);return color;')
        with self.assertRaises(ValueError):history.guard_alpha_history(merged.code,merged.target)

    def test_multiple_source_samples_are_rejected(self):
        merged=self.prepare('float a=tex2D(source,uv).a*tex2D(source,uv+.1).a;clip(a-.4);return float4(uv,0,a);')
        with self.assertRaises(ValueError):history.guard_alpha_history(merged.code,merged.target)

    def test_previous_sampler_collisions_are_rejected(self):
        merged=self.prepare('float b=tex2D(other,uv).a;float a=tex2D(source,float2(b,b)).a;clip(a-.4);return float4(uv,0,a);','sampler2D other:register(s15);')
        with self.assertRaisesRegex(ValueError,'occupied'):history.guard_alpha_history(merged.code,merged.target)

    def test_alpha_derivatives_are_not_mistaken_for_local_content(self):
        merged=self.prepare('float a=tex2D(source,uv).a;clip(ddx(a)+.1);return float4(uv,0,a);')
        with self.assertRaises(ValueError):history.guard_alpha_history(merged.code,merged.target)

    def test_alpha_dependent_other_texture_coordinates_require_separate_proof(self):
        merged=self.prepare('float a=tex2D(source,uv).a;a*=tex2D(other,float2(a,a)).r;clip(a-.4);return float4(uv,0,a);','sampler2D other:register(s2);')
        with self.assertRaises(ValueError):history.guard_alpha_history(merged.code,merged.target)

    def test_color_zero_is_never_used_as_guard_output(self):
        merged=self.prepare('float a=tex2D(source,uv).a;clip(a-.4);return float4(uv,0,a);')
        for target in (0,4,True):
            with self.assertRaises(ValueError):history.guard_alpha_history(merged.code,target)

    def test_material_qualifier_has_a_separate_validated_component(self):
        merged=self.prepare('float a=tex2D(source,uv).a;clip(a-.4);return float4(uv,0,a);')
        guard=history.guard_alpha_history(merged.code,merged.target,material_qualifier=(merged.confidence_register,1))
        self.assertEqual(guard.material_qualifier,(merged.confidence_register,1));self.assertNotEqual(guard.zero_register,merged.confidence_register)
        for instruction in pixel.checked(guard.code):
            if instruction.opcode not in vertex.SETUP:
                constants={token&vertex.INDEX for token in instruction.words[2:]if history.register_type(token)==history.FLOAT}
                self.assertLessEqual(len(constants),1)
        for qualifier in ((224,0),(0,4),(True,1),[0,1]):
            with self.assertRaises(ValueError):history.guard_alpha_history(merged.code,merged.target,material_qualifier=qualifier)

    def test_control_flow_and_relative_inputs_are_rejected(self):
        merged=self.prepare('float a=tex2D(source,uv).a;clip(a-.4);return float4(uv,0,a);')
        instructions=pixel.checked(merged.code);at=next(i.offset for i in instructions if i.opcode not in vertex.SETUP)
        branch=struct.pack('<2I',(1<<24)|40,vertex.register(vertex.BOOLEAN,0))
        with self.assertRaises(ValueError):history.guard_alpha_history(merged.code[:at]+branch+merged.code[at:],merged.target)
        words=list(struct.unpack('<'+'I'*(len(merged.code)//4),merged.code))
        sample=next(i for i in instructions if i.opcode==history.TEX);words[sample.offset//4+2]|=vertex.RELATIVE
        with self.assertRaises(ValueError):history.guard_alpha_history(struct.pack('<'+'I'*len(words),*words),merged.target)


if __name__=='__main__':unittest.main()
