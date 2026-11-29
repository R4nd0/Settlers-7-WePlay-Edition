"""Coverage extension preserves original execution and refuses occupied slots."""
import struct
import unittest
from . import on12_reactive_pixel as coverage,on12_previous_source as compiler


class Tests(unittest.TestCase):
    def test_clip_and_original_color_program_are_retained(self):
        old=compiler.compile_shader('float4 Main(float2 uv:TEXCOORD0):COLOR0{clip(uv.x-.2);return float4(uv,.5,.7);}','Main','ps_3_0')
        result=coverage.prepare(old)
        original=[i.words for i in coverage.pixel.checked(old)if i.opcode not in coverage.vertex.SETUP]
        actual=[i.words for i in coverage.pixel.checked(result.code)if i.opcode not in coverage.vertex.SETUP]
        self.assertEqual(actual[:-1],original);self.assertEqual(result.target,1)
        self.assertTrue(any(i.opcode==65 for i in coverage.pixel.checked(result.code)))
        definition=next(i for i in coverage.pixel.checked(result.code)if i.opcode==coverage.vertex.DEF and i.words[1]&coverage.vertex.INDEX==result.constant)
        self.assertEqual(struct.unpack('<4f',struct.pack('<4I',*definition.words[2:])),(1,1,1,1))

    def test_existing_mrt_writes_are_preserved(self):
        old=compiler.compile_shader('struct O{float4 a:COLOR0;float4 b:COLOR1;};O Main(float2 uv:TEXCOORD0){O o;o.a=float4(uv,1,1);o.b=.4;return o;}','Main','ps_3_0')
        result=coverage.prepare(old);self.assertEqual(result.target,2)
        before=[i.words for i in coverage.pixel.checked(old)if i.opcode not in coverage.vertex.SETUP]
        after=[i.words for i in coverage.pixel.checked(result.code)if i.opcode not in coverage.vertex.SETUP]
        self.assertEqual(after[:-1],before)

    def test_no_unused_mrt_is_rejected(self):
        old=compiler.compile_shader('struct O{float4 a:COLOR0;float4 b:COLOR1;float4 c:COLOR2;float4 d:COLOR3;};O Main(){O o;o.a=1;o.b=2;o.c=3;o.d=4;return o;}','Main','ps_3_0')
        with self.assertRaisesRegex(ValueError,'MRT'):coverage.prepare(old)

    def test_relative_constants_are_not_guessed(self):
        v=coverage.vertex
        words=[0xffff0300,0x03000001,v.register(8,0)|v.MASK,v.register(2,0)|v.RELATIVE|0xe40000,v.register(15,0)|0xe40000,0xffff]
        with self.assertRaisesRegex(ValueError,'Relative'):coverage.prepare(struct.pack('<'+'I'*len(words),*words))

    def test_all_local_constants_occupied_is_rejected(self):
        v=coverage.vertex;words=[0xffff0300,0x02000001,v.register(0,0)|v.MASK,v.register(2,0)|0xe40000]
        for n in range(1,224):words.extend([0x03000002,v.register(0,0)|v.MASK,v.register(0,0)|0xe40000,v.register(2,n)|0xe40000])
        words.extend([0x02000001,v.register(8,0)|v.MASK,v.register(0,0)|0xe40000,0xffff])
        with self.assertRaisesRegex(ValueError,'constant'):coverage.prepare(struct.pack('<'+'I'*len(words),*words))

    def test_zero_alpha_extension_retains_every_original_execution_word(self):
        old=compiler.compile_shader('float4 Value:register(c20);float4 Main(float2 uv:TEXCOORD0):COLOR0{clip(uv.x-.2);return Value;}','Main','ps_3_0')
        result=coverage.ignore_zero_alpha(old);self.assertTrue(result.zero_alpha_noop)
        original=[i.words for i in coverage.pixel.checked(old)if i.opcode not in coverage.vertex.SETUP]
        changed=[i.words for i in coverage.pixel.checked(result.code)if i.opcode not in coverage.vertex.SETUP]
        cursor=0
        for words in original:
            while cursor<len(changed)and changed[cursor]!=words:cursor+=1
            self.assertLess(cursor,len(changed));cursor+=1
        before=[i for i in original if coverage.vertex.register_type(i[1])==coverage.pixel.OUTPUT]
        after=[i for i in changed if coverage.vertex.register_type(i[1])==coverage.pixel.OUTPUT and i[1]&coverage.vertex.INDEX==0]
        self.assertEqual(before,after)

    def test_separate_rgb_and_alpha_writes_are_tracked_and_missing_alpha_is_rejected(self):
        v=coverage.vertex
        words=[0xffff0300,0x02000001,v.register(8,0)|0x70000,v.register(2,0)|0xe40000,
               0x02000001,v.register(8,0)|0x80000,v.register(2,1)|0xe40000,0xffff]
        old=struct.pack('<'+'I'*len(words),*words)
        self.assertTrue(coverage.ignore_zero_alpha(old).zero_alpha_noop)
        missing=struct.pack('<5I',*words[:4],0xffff)
        self.assertEqual(coverage.ignore_zero_alpha(missing),coverage.prepare(missing))


if __name__=='__main__':unittest.main()
