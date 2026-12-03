"""Pinned deferred metadata probe layered on the exact water/worker runtime."""
import hashlib
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
PINS={
    'include/9on12PipelineStateStructures.h':'c5506755aea80248daebdb2db9f730598da06bb820c6c4edd17b2a3ff0ac0407',
    'include/9on12Shader.h':'fe6548aed53e7e581ef5241a4a3fd180068cf4e485619bad4c2c66ceb97922cb',
    'include/9on12Resource.h':'a2e64bb3a672d4baac2129674873d40c60ba7aaeb1a58bb89f8b0c33fc01a3e1',
    'include/9on12InputAssembly.h':'c2286734bafb56d783fba79800144d9e7407c1e9632af91e0726cb8e16815883',
    'src/9on12InputAssembly.cpp':'e486cb9c7ea0ad57a6a1a6ab73b448e6f567b2e8aa589f83f7935b6e6b27dde7',
    'src/9on12Blit.cpp':'0e553c2b91439fbdaf4f00f53cc954383a5bdd477199b507f68477d8c90f2e99',
    'include/9on12draw.inl':'f367730885aa02170bf6d5d89fb412bbe50affa73d0228be9cc1a0d70b726a36',
    'include/9on12InputLayout.h':'c773b1904529a5dbce5077a7b6718b6ac1b7abbc1e42b2103f01641347d6db00',
    'src/9on12InputLayout.cpp':'8bd9e58360bfbf015f5490a56061f0def7048845ff5ed124574b9e760be92e48',
    'include/9on12Device.h':'630b135ad80d4b489eef471a07c75f5d837642a72f4a7727054884d437fd4361',
    'src/9on12Device.cpp':'7809e2911db7d87ee0a031b81552fd02ee15208d82499942b4448af714a571b9',
    'src/9on12PipelineStateCache.cpp':'03ce6e7793983bae5ab9d79a6301db7c81c7b2c86fb7b7769d97ca37d6acc92d',
    'src/9on12Resource.cpp':'d9d4ee771fde98d5c9380558dbc997007fb5e0d1af292adbf10a67ad429c1633',
    'src/d3d9on12.def':'dcc565accc8ee9c56b14d77e124ba39be23da6c72147b945c0eb98ddbdaa3b37',
    'include/9on12PixelStage.h':'8d662405e3666a6725e262182dc92a4ea0982b7217598dbbf70e9b146542706d',
    'include/9on12VertexStage.h':'f65f6a8196caebd29470b2e278a09a527f5390331dfec5a052eb30f54b65849b',
    'src/9on12SwapChain.cpp':'c9b712c2ae7520efdd7ebc1949a2a5f63bb1d8d9df94c154d191b2c364ddbbf6',
}
EDITS={
 'include/9on12Shader.h':[
    ('        const SizedBuffer& GetLegacyByteCode() { return m_d3d9ByteCode; }','        const SizedBuffer& GetLegacyByteCode() { return m_d3d9ByteCode; }\r\n        bool MotionKey(bool executable, std::string& output);'),
    ('        SizedBuffer m_d3d9ByteCode;','        SizedBuffer m_d3d9ByteCode;\r\n        std::string m_motionKeys[2];'),
    ('        bool IsWaterCompat() const { return m_waterCompat; }','        bool IsWaterCompat() const { return m_waterCompat; }\r\n        void MotionWaterCompat(bool value) { m_waterCompat = value; }',2),
    # D3D9 conveys the instance count through stream 0's INDEXEDDATA
    # frequency. Only INSTANCEDATA step rates change the converted shader's
    # input layout, so the count must not create a new shader and PSO per draw.
    ('                memcpy(m_streamFrequencies, streamFrequencies, sizeof(m_streamFrequencies));','                for (UINT stream = 0; stream < MAX_VERTEX_STREAMS; stream++) m_streamFrequencies[stream] = (streamFrequencies[stream] & D3DSTREAMSOURCE_INSTANCEDATA) ? streamFrequencies[stream] : 0;'),
    ('                hash = HashData(streamFrequencies, sizeof(streamFrequencies), hash);','                hash = HashData(m_streamFrequencies, sizeof(m_streamFrequencies), hash);')],
 'include/9on12PipelineStateStructures.h':[
    ('                UINT BlendOpAlpha : 3;','                UINT BlendOpAlpha : 3;\r\n                UINT ReactiveTarget : 3;'),
    ('        return blendDesc;','''        // A private coverage attachment has independent MAX blending. Its
        // selection participates in BlendStateID/PSO equality and hashing.
        if (blendID.ReactiveTarget > 1 && blendID.ReactiveTarget <= MAX_RENDER_TARGETS)
        {
            auto& coverage = blendDesc.RenderTarget[blendID.ReactiveTarget - 1];
            coverage.BlendEnable = TRUE;
            coverage.SrcBlend = coverage.DestBlend = D3D12_BLEND_ONE;
            coverage.BlendOp = D3D12_BLEND_OP_MAX;
            coverage.SrcBlendAlpha = coverage.DestBlendAlpha = D3D12_BLEND_ONE;
            coverage.BlendOpAlpha = D3D12_BLEND_OP_MAX;
            coverage.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED;
        }
        // Reserved private mode5 has fixed motion1/coverage2 attachments. Keep
        // the original colour0 descriptor and the existing 32-bit PSO key.
        if (blendID.ReactiveTarget == 5)
        {
            for (UINT index : {1u, 2u})
            {
                auto& attachment = blendDesc.RenderTarget[index];
                attachment.BlendEnable = TRUE;
                attachment.SrcBlend = attachment.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
                attachment.DestBlend = attachment.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
                attachment.BlendOp = attachment.BlendOpAlpha = D3D12_BLEND_OP_ADD;
                attachment.RenderTargetWriteMask = index == 1 ? D3D12_COLOR_WRITE_ENABLE_ALL : D3D12_COLOR_WRITE_ENABLE_RED;
            }
        }
        return blendDesc;'''.replace('\n','\r\n'))],
 'include/9on12PixelStage.h':[
    ('        SamplerStateID& GetSamplerID(DWORD dwStage){ return m_samplerStateIDs[dwStage]; }','        SamplerStateID& GetSamplerID(DWORD dwStage){ return m_samplerStateIDs[dwStage]; }\r\n        const BlendStateID& MotionBlend() const { return m_blendStateID; }\r\n        void MotionBlend(const BlendStateID& value) { m_blendStateID = value; m_dirtyFlags.BlendState = true; }\r\n        void MotionSampler(UINT stage, const SamplerStateID& value) { m_samplerStateIDs[stage] = value; m_dirtyFlags.Samplers |= BIT(stage); }\r\n        bool MotionSRGB(UINT stage) const { return m_SRGBTexture[stage]; }\r\n        std::array<DWORD,3> MotionAlpha() const { std::array<DWORD,3> value{{m_computedRasterStates.m_alphaTestEnable,m_computedRasterStates.m_alphaFunc,0}}; memcpy(&value[2],&m_PSExtension.fAlphaRef,4); return value; }')],
 'include/9on12VertexStage.h':[
    ('        void ResolveViewPort(Device& device);','        void ResolveViewPort(Device& device);\r\n        const D3D12_VIEWPORT& MotionViewport() const { return m_currentViewPort; }')],
 'include/9on12InputLayout.h':[
    ('#pragma once','#pragma once\r\n#include "on12_native_mailbox.h"'),
    ('        WeakHash GetHash();','        WeakHash GetHash();\r\n        std::uint64_t MotionLayoutId() const { return m_motionLayoutId; }'),
    ('        WeakHash m_hash;','        WeakHash m_hash;\r\n        std::uint64_t m_motionLayoutId = 0;')],
 'src/9on12InputLayout.cpp':[
    ('    HRESULT InputLayout::Init(_In_ CONST D3DDDIVERTEXELEMENT* pVertexElements, UINT numElements)\r\n    {','    HRESULT InputLayout::Init(_In_ CONST D3DDDIVERTEXELEMENT* pVertexElements, UINT numElements)\r\n    {\r\n        m_motionLayoutId = On12NativeMailbox::NextLayoutIdentity();')],
 'include/9on12Resource.h':[
    ('#pragma once','#pragma once\r\n#include "on12_native_mailbox.h"\r\n#include "on12_buffer_version.h"\r\n#include <cstdio>'),
    ('        UINT64 ID(){ return m_ID; }', '''        UINT64 ID(){ return m_ID; }
        void MotionExternal() { m_motionVersion.External(); }
        On12NativeMailbox::BufferStamp MotionBufferStamp()
        {
            On12NativeMailbox::BufferStamp stamp;
            stamp.lifetime = m_ID; stamp.bytes = m_logicalDesc.Width;
            const bool local = m_logicalDesc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER && !IsSystemMemory()
                && !(m_TranslationLayerCreateArgs.m_flags11.MiscFlags & (D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX));
            stamp.version = local && stamp.lifetime && stamp.bytes ? m_motionVersion.Read() : 0;
            stamp.unsupported = stamp.version ? 0 : 1;
            return stamp;
        }
        bool MotionCopyInstanceRange(UINT64 version, UINT offset, UINT bytes, const D3D12_HEAP_PROPERTIES& upload, std::vector<unsigned char>& output, bool& changed, UINT64& copied)
        {
            changed = false; copied = 0;
            const auto before = MotionBufferStamp();
            if (!version || before.unsupported || before.version != version) { changed = true; return false; }
            static std::atomic<UINT> trace_count{0};
            if (trace_count.fetch_add(1) < 4 && m_pResource) {
                D3D12_HEAP_PROPERTIES properties{}; D3D12_HEAP_FLAGS heap_flags{};
                auto* physical = m_pResource->GetUnderlyingResource();
                const HRESULT status = physical ? physical->GetHeapProperties(&properties, &heap_flags) : E_POINTER;
                std::fprintf(stderr, "instance storage: suballocated=%u usage=%u allocator=%u heap_hr=%08lx heap=%u cpu=%u pool=%u offset=%u bytes=%u width=%llu\\n",
                    m_pResource->UnderlyingResourceIsSuballocated() ? 1u : 0u, static_cast<UINT>(m_pResource->AppDesc()->Usage()), static_cast<UINT>(m_pResource->GetAllocatorHeapType()),
                    status, static_cast<UINT>(properties.Type), static_cast<UINT>(properties.CPUPageProperty), static_cast<UINT>(properties.MemoryPoolPreference), offset, bytes, before.bytes);
            }
            if (!bytes || bytes > 16 * 1024 * 1024 || offset > before.bytes || bytes > before.bytes - offset
                || !m_pResource || !m_pResource->UnderlyingResourceIsSuballocated()) return false;
            auto* native = m_pResource->GetUnderlyingResource(); D3D12_HEAP_PROPERTIES heap{}; D3D12_HEAP_FLAGS flags{};
            if (!native || m_pResource->GetAllocatorHeapType() != D3D12TranslationLayer::AllocatorHeapType::Upload
                || FAILED(native->GetHeapProperties(&heap, &flags))) return false;
            // The translation layer creates upload pools with device-specific
            // CUSTOM properties. Match its upload allocator and those exact
            // properties, rather than admitting arbitrary CPU-visible heaps.
            if (heap.Type != upload.Type || heap.CPUPageProperty != upload.CPUPageProperty || heap.MemoryPoolPreference != upload.MemoryPoolPreference
                || heap.CreationNodeMask != upload.CreationNodeMask || heap.VisibleNodeMask != upload.VisibleNodeMask) return false;
            auto& allocation = m_pResource->GetIdentity()->m_suballocation;
            const UINT64 base = allocation.GetOffset(), end = static_cast<UINT64>(offset) + bytes;
            if (base > SIZE_MAX || end > SIZE_MAX - base || base + end > native->GetDesc().Width) return false;
            output.resize(bytes); void* data = nullptr; D3D12_RANGE range{offset, static_cast<SIZE_T>(end)}, empty{0,0};
            if (FAILED(allocation.Map(0, &range, &data))) return false;
            if (data) { memcpy(output.data(), static_cast<const unsigned char*>(data) + offset, bytes); copied = bytes; }
            allocation.Unmap(0, &empty);
            const auto after = MotionBufferStamp();
            if (after.unsupported || after.version != version) { changed = true; return false; }
            return data != nullptr;
        }
        On12NativeMailbox::BufferStamp MotionTextureStamp()
        {
            On12NativeMailbox::BufferStamp stamp; stamp.lifetime = m_ID; stamp.bytes = m_logicalDesc.Width;
            const bool local = m_logicalDesc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER && !IsSystemMemory()
                && !(m_logicalDesc.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
                && (!(m_logicalDesc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) || m_motionAutogenOnly || m_motionTrackedRenderTarget)
                && !(m_TranslationLayerCreateArgs.m_flags11.MiscFlags & (D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX))
                && m_dx9Format != D3DFMT_P8 && m_dx9Format != D3DFMT_A8P8;
            stamp.version = local ? m_motionVersion.Read() : 0; stamp.unsupported = stamp.version ? 0 : 1; return stamp;
        }
        void MotionRenderWritten() { if (m_motionTrackedRenderTarget) m_motionVersion.Changed(); }'''.replace('\n','\r\n')),
    ('        UINT64 m_ID;','        UINT64 m_ID;\r\n        On12NativeMailbox::BufferVersion m_motionVersion;\r\n        bool m_motionAutogenOnly = false, m_motionTrackedRenderTarget = false;')],
 'include/9on12InputAssembly.h':[
    ('#pragma once','#pragma once\r\n#include "on12_native_mailbox.h"\r\n#include "on12_instance_contents.h"'),
    ('    class Device;','    class Device;\r\n    struct D3D12VertexShader;'),
    ('        UINT GetNumBoundStreams() { return m_numBoundVBs; }','        UINT GetNumBoundStreams() { return m_numBoundVBs; }\r\n        On12NativeMailbox::Geometry MotionGeometry(Device& device, const D3D12VertexShader* shader, UINT instances);'),
    ('        UINT m_numBoundVBs;','        UINT m_numBoundVBs;\r\n        On12NativeMailbox::InstanceContents m_motionInstanceContents;\r\n        std::vector<unsigned char> m_motionInstanceScratch;')],
 'src/9on12InputAssembly.cpp':[
    ('    bool InputAssembly::InputBufferNeedsUpload(UINT streamIndex)', '''    On12NativeMailbox::Geometry InputAssembly::MotionGeometry(Device& device, const D3D12VertexShader* shader, UINT instances)
        {
            On12NativeMailbox::Geometry geometry;
            geometry.streams = 0; geometry.unsupported = 0; geometry.draw.instances = instances;
            if (m_pInputLayout) geometry.layout = m_pInputLayout->MotionLayoutId();
            auto capture = [](InputBuffer& input) {
                On12NativeMailbox::BufferStamp stamp;
                if (auto* resource = input.GetAppResource()) stamp = resource->MotionBufferStamp();
                else if (!input.GetStrideInBytes() && !input.IsSystemMemory() && !input.IsTriangleFan()) stamp.unsupported = 0;
                stamp.offset = input.GetOffsetInBytesAPI(); stamp.stride = input.GetStrideInBytes();
                if (input.IsSystemMemory() || input.IsTriangleFan()) { stamp.unsupported = 1; stamp.version = 0; }
                return stamp;
            };
            for (UINT i = 0; i < 16; ++i) {
                geometry.vertices[i] = capture(m_inputStreams[i]);
                if (geometry.vertices[i].lifetime || geometry.vertices[i].stride || geometry.vertices[i].unsupported) geometry.streams = i + 1;
            }
            geometry.index = capture(CurrentIndexBuffer());
            if (shader) for (const auto& element : shader->m_inputElementDescs) {
                if (element.InputSlot >= 16) { geometry.used_mask |= 0x10000; continue; }
                const DWORD bit = 1u << element.InputSlot;
                const bool instanced = element.InputSlotClass == D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
                if (!instanced && element.InputSlotClass != D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA) geometry.used_mask |= 0x10000;
                if ((geometry.used_mask & bit) && (((geometry.instance_mask & bit) != 0) != instanced
                    || geometry.instance_step_rates[element.InputSlot] != element.InstanceDataStepRate)) geometry.used_mask |= 0x10000;
                geometry.used_mask |= bit;
                if (instanced) geometry.instance_mask |= bit;
                geometry.instance_step_rates[element.InputSlot] = element.InstanceDataStepRate;
                const UINT bytes = GetBytesPerUnit(element.Format);
                if (!bytes || element.AlignedByteOffset > UINT_MAX - bytes) geometry.used_mask |= 0x10000;
                else geometry.stream_element_bytes[element.InputSlot] = (std::max)(geometry.stream_element_bytes[element.InputSlot], static_cast<DWORD>(element.AlignedByteOffset + bytes));
            }
            On12NativeMailbox::QualifyBuffers(geometry);
            if (!geometry.unsupported) for (UINT n = 0; n < 16; ++n) if (geometry.instance_mask & (1u << n)) {
                auto* resource = m_inputStreams[n].GetAppResource(); if (!resource) continue;
                auto& stamp = geometry.vertices[n]; const UINT64 last = (instances - 1) / geometry.instance_step_rates[n];
                const UINT64 bytes = last * stamp.stride + geometry.stream_element_bytes[n];
                if (bytes > UINT_MAX) continue;
                LARGE_INTEGER start{}, end{}; const BOOL timed = QueryPerformanceCounter(&start); ++geometry.instance_capture_attempts;
                bool changed = false, reused = false; UINT64 copied = 0;
                try {
                    const auto upload = device.GetContext().GetHeapProperties(D3D12_HEAP_TYPE_UPLOAD);
                    if (resource->MotionCopyInstanceRange(stamp.version, stamp.offset, static_cast<UINT>(bytes), upload, m_motionInstanceScratch, changed, copied))
                        geometry.instance_contents[n] = m_motionInstanceContents.Intern(m_motionInstanceScratch, &reused);
                } catch (...) { /* Missing optional content proof keeps strict buffer identity. */ }
                geometry.instance_capture_bytes += copied; if (reused) ++geometry.instance_cache_hits;
                if (timed && QueryPerformanceCounter(&end) && end.QuadPart >= start.QuadPart) geometry.instance_capture_ticks += end.QuadPart - start.QuadPart;
                if (changed) { stamp.unsupported = 1; stamp.version = 0; }
            }
            On12NativeMailbox::QualifyBuffers(geometry);
            return geometry;
        }

    bool InputAssembly::InputBufferNeedsUpload(UINT streamIndex)'''.replace('\n','\r\n'))],
 'include/9on12Device.h':[
    ('#include "SharedResourceHelpers.hpp"','#include "SharedResourceHelpers.hpp"\r\n#include "on12_native_mailbox.h"\r\n#include "on12_native_motion.h"'),
    ('        ConstantsManager &GetConstantsManager() { return m_constantsManager; }','        ConstantsManager &GetConstantsManager() { return m_constantsManager; }\r\n        On12NativeMailbox::State& GetMotionMailbox() { return m_motionMailbox; }\r\n        On12NativeMotion::Renderer& GetMotionRenderer() { if (!m_motionRenderer) m_motionRenderer = std::make_unique<On12NativeMotion::Renderer>(); return *m_motionRenderer; }\r\n        On12NativeMotion::Renderer* PeekMotionRenderer() { return m_motionRenderer.get(); }'),
    ('        ConstantsManager m_constantsManager;','        ConstantsManager m_constantsManager;\r\n        On12NativeMailbox::State m_motionMailbox;\r\n        std::unique_ptr<On12NativeMotion::Renderer> m_motionRenderer;')],
 'src/9on12Device.cpp':[
    ('        On12WaterCompat::DeviceReady();','        On12WaterCompat::DeviceReady();\r\n        m_motionMailbox.Register(&GetDevice());'),
    ('        m_constantsManager.Destroy();','        m_motionRenderer.reset();\r\n        m_constantsManager.Destroy();'),
    ('                hr = pTranslationLayerResource->GetUnderlyingResource()->QueryInterface(riid, ppv);','                pResource->MotionExternal();\r\n                hr = pTranslationLayerResource->GetUnderlyingResource()->QueryInterface(riid, ppv);'),
    # Upstream appends one pin wait per ReturnUnderlyingResource and prunes the
    # list only during residency trimming (practically never without memory
    # pressure); AddPinWaits also reserves to the exact size, so every return
    # copied the whole history (>1 ms per frame after 30,000 frames). Prune
    # completed waits once the explicit unwrap pin is released.
    ('            pResidencyHandle->AddPinWaits(NumSync, pSignalValues, ppFences);\r\n            pResidencyHandle->UnPin();',
     '            pResidencyHandle->AddPinWaits(NumSync, pSignalValues, ppFences);\r\n            pResidencyHandle->UnPin();\r\n            (void)pResidencyHandle->IsPinned();')],
    # D3D9On12 never trims its PSO cache without an app-compat entry (both limits
    # MAXDWORD): bounded fallback limits keep the 32-bit address space from filling.
 'src/9on12PipelineStateCache.cpp':[("#include \"pch.h\"","#include \"pch.h\"\r\n#include \"on12_water_compat.h\""),
    ("        cacheEntry->m_pPipelineState.reset(new D3D12TranslationLayer::PipelineState(&m_device.GetContext(), desc)); // throw( bad_alloc, _com_error )",
     "        cacheEntry->m_pPipelineState.reset(new D3D12TranslationLayer::PipelineState(&m_device.GetContext(), desc)); // throw( bad_alloc, _com_error )\r\n        On12WaterCompat::PipelineStates(m_cache.m_map.size(), true, 0);\r\n        On12WaterCompat::PipelineKey(pVS, pPS, key.m_desc.DepthBias, key.m_desc.SlopeScaledDepthBias, &key.m_desc.m_compressedData, sizeof(key.m_desc.m_compressedData));"),
    ("        while (m_cache.m_map.size() > (size_t)psoCacheTrimLimitSize)","        On12WaterCompat::PipelineLimits(psoCacheTrimLimitSize, psoCacheTrimLimitAge, timestamp);\r\n        while (m_cache.m_map.size() > (size_t)psoCacheTrimLimitSize)"),
    ("                m_cache.m_map.erase(cacheEntry->m_key);","                m_cache.m_map.erase(cacheEntry->m_key);\r\n                On12WaterCompat::PipelineStates(m_cache.m_map.size(), false, 1);"),
    ("        DWORD psoCacheTrimLimitSize = min(RegistryConstants::g_cPSOCacheTrimLimitSize, g_AppCompatInfo.PSOCacheTrimLimitSize);\r\n\r\n        if (psoCacheTrimLimitSize == MAXDWORD)\r\n            return;\r\n\r\n        DWORD psoCacheTrimLimitAge = min(RegistryConstants::g_cPSOCacheTrimLimitAge, g_AppCompatInfo.PSOCacheTrimLimitAge);\r\n\r\n        if (psoCacheTrimLimitAge == MAXDWORD)\r\n            return;",
     "        DWORD psoCacheTrimLimitSize = min(RegistryConstants::g_cPSOCacheTrimLimitSize, g_AppCompatInfo.PSOCacheTrimLimitSize);\r\n        DWORD psoCacheTrimLimitAge = min(RegistryConstants::g_cPSOCacheTrimLimitAge, g_AppCompatInfo.PSOCacheTrimLimitAge);\r\n        // Without an app-compat entry both limits are MAXDWORD and no PSO was ever\r\n        // released: a 32-bit game that keeps meeting new state combinations\r\n        // (Settlers 7 exploring its map) runs out of address space (~30 KB per PSO,\r\n        // ~48k PSOs after a 5 min map tour). Above 8192 entries, evict PSOs unused\r\n        // for 60000 graphics command lists (~1 min at ~900 lists/s); a shorter age\r\n        // recreated ~1500 PSOs/s and cost frame rate.\r\n        // S7_LAB_PSO_TRIM=0 restores the unbounded upstream behaviour (lab A/B only).\r\n        static const bool trimDisabled = []() { char value[4] = {}; return GetEnvironmentVariableA(\"S7_LAB_PSO_TRIM\", value, 4) == 1 && value[0] == '0'; }();\r\n        if (psoCacheTrimLimitSize == MAXDWORD && !trimDisabled)\r\n            psoCacheTrimLimitSize = 8192;\r\n        if (psoCacheTrimLimitAge == MAXDWORD && !trimDisabled)\r\n            psoCacheTrimLimitAge = 60000;")],
 'include/9on12draw.inl':[
    ('\r\n        if ((device.GetPipelineState().GetPixelStage().GetNumBoundRenderTargets()', '''
        struct MailboxGuard {
            On12NativeMailbox::State& state; bool pending;
            explicit MailboxGuard(On12NativeMailbox::State& value) : state(value), pending(false) { state.ObserveDrawOwner(); pending = state.Pending(); }
            ~MailboxGuard() { if (pending) state.DiscardDraw(); }
        } mailbox(device.GetMotionMailbox());
        if (auto* renderer = device.PeekMotionRenderer()) if (!renderer->Safe()) { skipDraw = true; return E_FAIL; }
        if ((device.GetPipelineState().GetPixelStage().GetNumBoundRenderTargets()'''.replace('\n','\r\n')),
    ('        instancesToDraw = (streamFrequence & D3DSTREAMSOURCE_INDEXEDDATA) ? streamFrequence &~D3DSTREAMSOURCE_INDEXEDDATA : 1;', '''        instancesToDraw = (streamFrequence & D3DSTREAMSOURCE_INDEXEDDATA) ? streamFrequence &~D3DSTREAMSOURCE_INDEXEDDATA : 1;
        bool automatic = false;
        if (mailbox.pending && SUCCEEDED(hr)) {
            auto geometry = ia.MotionGeometry(device, device.GetPipelineState().GetVertexStage().GetCurrentD3D12VertexShader(), instancesToDraw);
            auto offset = [](OffsetArg value, DWORD& units) -> INT {
                if (value.m_type == OFFSET_IN_BYTES) { units = 3; return value.GetOffsetInBytes(); }
                if (value.m_type == OFFSET_IN_INDICES) { units = 2; return static_cast<INT>(value.GetOffsetInIndices()); }
                units = 1; return value.GetOffsetInVertices();
            };
            geometry.draw.vertex_offset = offset(BaseVertexStart, geometry.draw.vertex_units); geometry.draw.vertices = vertexCount;
            geometry.draw.index_offset = offset(baseIndexLocation, geometry.draw.index_units); geometry.draw.indices = indexCount;
            geometry.draw.primitive = primitiveType; geometry.draw.instances = instancesToDraw;
            On12NativeMailbox::QualifyBuffers(geometry);
            On12NativeMailbox::Message message; std::shared_ptr<On12NativeMotion::Work> motion;
            if (mailbox.state.ConsumeDraw(&geometry, &message, &motion) == On12NativeMailbox::Accepted) {
                mailbox.pending = false;
                if (motion) { automatic = motion->automatic != nullptr; const auto extended = motion->reactive ? device.GetMotionRenderer().BeginReactive(device, std::move(motion), BaseVertexStart, baseIndexLocation) : automatic ? device.GetMotionRenderer().AutomaticDraw(device, geometry, std::move(motion), BaseVertexStart, baseIndexLocation) : device.GetMotionRenderer().Begin(device, geometry, std::move(motion), BaseVertexStart, baseIndexLocation); if (FAILED(extended)) { skipDraw = true; return extended; } }
            }
        }
        if (!automatic) if (auto* renderer = device.PeekMotionRenderer()) renderer->Untracked(device);'''.replace('\n','\r\n')),
    ('    static HRESULT DrawEpilogue(Device& device)\r\n    {', '''    static HRESULT DrawEpilogue(Device& device)
    {
        if (auto* renderer = device.PeekMotionRenderer()) {
            auto& pixels = device.GetPipelineState().GetPixelStage();
            for (UINT n = 0; n < pixels.GetNumBoundRenderTargets(); ++n)
                if (auto* resource = pixels.GetRenderTarget(n).m_pResource) resource->MotionRenderWritten();
            const auto restored = renderer->End(device); if (FAILED(restored)) return restored;
        }'''.replace('\n','\r\n')),
    ('            pDevice->GetContext().DrawInstanced','            On12NativeMotion::RestoreGuard motionRestore(*pDevice);\r\n            pDevice->GetContext().DrawInstanced',2),
    ('                pDevice->GetContext().DrawIndexedInstanced','                On12NativeMotion::RestoreGuard motionRestore(*pDevice);\r\n                pDevice->GetContext().DrawIndexedInstanced',2),
    ('            GetContext().DrawIndexedInstanced','            On12NativeMotion::RestoreGuard motionRestore(*this);\r\n            GetContext().DrawIndexedInstanced',3)],
 'src/9on12Resource.cpp':[
    ('        m_mipMapsHiddenFromApp = createArgs.Flags.AutogenMipmap;', '''        m_mipMapsHiddenFromApp = createArgs.Flags.AutogenMipmap;
        // Mipmap generation needs an internal RTV even for sampled-only D3D9
        // textures. Application render targets additionally require write
        // tracking; decoder/video outputs cannot establish sampled history.
        m_motionAutogenOnly = createArgs.Flags.AutogenMipmap && createArgs.Flags.Texture
            && !createArgs.Flags.RenderTarget && !createArgs.Flags.ZBuffer
            && !createArgs.Flags.DecodeRenderTarget && !createArgs.Flags.VideoProcessRenderTarget;
        m_motionTrackedRenderTarget = createArgs.Flags.Texture && createArgs.Flags.RenderTarget
            && !createArgs.Flags.CubeMap && !createArgs.Flags.Volume && !createArgs.Flags.ZBuffer
            && !createArgs.Flags.DecodeRenderTarget && !createArgs.Flags.DecodeCompressedBuffer && !createArgs.Flags.VideoProcessRenderTarget
            && createArgs.MultisampleType == D3DDDIMULTISAMPLE_NONE;'''.replace('\n','\r\n')),
    ('    HRESULT Resource::Clear(_In_ UINT SubResourceIndex, _In_ const RECT *dstRects, _In_ UINT numRects, _In_ D3DCOLOR  Color)\r\n    {',
     '    HRESULT Resource::Clear(_In_ UINT SubResourceIndex, _In_ const RECT *dstRects, _In_ UINT numRects, _In_ D3DCOLOR  Color)\r\n    {\r\n        MotionRenderWritten();'),
    ('        UINT subresourceIndices[MAX_PLANES];\r\n        UINT numPlanes;\r\n        pResource->ConvertAppSubresourceToDX12SubresourceIndices(pColorFill->SubResourceIndex, subresourceIndices, numPlanes);',
     '        auto* mailboxResource = pResource->GetUnderlyingResource();\r\n        if (mailboxResource && pColorFill->SubResourceIndex == 0) pDevice->GetMotionMailbox().OfferOutput(mailboxResource->GetUnderlyingResource(), pResource);\r\n        if (mailboxResource && pColorFill->SubResourceIndex == 0 && pColorFill->DstRect.left == 0 && pColorFill->DstRect.top == 0 && pColorFill->DstRect.right == 1 && pColorFill->DstRect.bottom == 1)\r\n        {\r\n            auto* native = mailboxResource->GetUnderlyingResource();\r\n            const auto description = native->GetDesc();\r\n            bool control = false;\r\n            if (description.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && description.Width == 1 && description.Height == 1 && description.Format == DXGI_FORMAT_B8G8R8A8_UNORM && description.SampleDesc.Count == 1 && pDevice->GetMotionMailbox().Receive(native, pColorFill->Color, &control)) {\r\n                if (control) { std::shared_ptr<On12NativeMotion::Work> work; if (pDevice->GetMotionMailbox().ConsumeControl(&work) != On12NativeMailbox::Accepted) return RPC_E_WRONG_THREAD; return pDevice->GetMotionRenderer().Finish(*pDevice, std::move(work)); }\r\n                return S_OK;\r\n            }\r\n        }\r\n        UINT subresourceIndices[MAX_PLANES];\r\n        UINT numPlanes;\r\n        pResource->ConvertAppSubresourceToDX12SubresourceIndices(pColorFill->SubResourceIndex, subresourceIndices, numPlanes);'),
    ('    HRESULT Resource::GenerateMips(D3DDDITEXTUREFILTERTYPE filterType)\r\n    {','    HRESULT Resource::GenerateMips(D3DDDITEXTUREFILTERTYPE filterType)\r\n    {\r\n        m_motionVersion.Changed();'),
    ('    Resource::~Resource()\r\n    {','    Resource::~Resource()\r\n    {\r\n        On12NativeMailbox::ForgetOutput(this);'),
    ('        m_lockData[subresourceIndex].m_LockCount++;','        m_lockData[subresourceIndex].m_LockCount++;\r\n        m_motionVersion.BeginMap();'),
    ('            device.GetContext().Unmap(pResourceToUnmap, subresourceIndex, mapType, pReadWriteBox);\r\n        }\r\n    }','            device.GetContext().Unmap(pResourceToUnmap, subresourceIndex, mapType, pReadWriteBox);\r\n        }\r\n        m_motionVersion.EndMap();\r\n    }'),
    ('    void Resource::NotifyResourceChanged()\r\n    {','    void Resource::NotifyResourceChanged()\r\n    {\r\n        m_motionVersion.Changed();'),
    ('    HANDLE Resource::CreateSharedNTHandle(SECURITY_DESCRIPTOR *pSD)\r\n    {','    HANDLE Resource::CreateSharedNTHandle(SECURITY_DESCRIPTOR *pSD)\r\n    {\r\n        m_motionVersion.External();'),
    ('    HRESULT Resource::OpenResource(D3DKMT_HANDLE kmtHandle, void *pPrivateResourceDriverData, UINT privateResourceDriverDataSize, D3D9ON12_OPEN_RESOURCE_ARGS *pD3d9on12Args)\r\n    {','    HRESULT Resource::OpenResource(D3DKMT_HANDLE kmtHandle, void *pPrivateResourceDriverData, UINT privateResourceDriverDataSize, D3D9ON12_OPEN_RESOURCE_ARGS *pD3d9on12Args)\r\n    {\r\n        m_motionVersion.External();'),
    ('    HRESULT Resource::InitInternal(_In_ D3DDDIARG_CREATERESOURCE2 &createArgs, bool onlyFirstSurfInitialized, unique_comptr<D3D12TranslationLayer::Resource> pAlreadyCreatedResource, bool DoNotCreateAsTypelessResource)\r\n    {','    HRESULT Resource::InitInternal(_In_ D3DDDIARG_CREATERESOURCE2 &createArgs, bool onlyFirstSurfInitialized, unique_comptr<D3D12TranslationLayer::Resource> pAlreadyCreatedResource, bool DoNotCreateAsTypelessResource)\r\n    {\r\n        m_motionVersion.Changed();\r\n        if (pAlreadyCreatedResource) m_motionVersion.External();')],
 'src/9on12Blit.cpp':[
    ('    void Resource::CopyResource(Device& device, ResourceCopyArgs& args)\r\n    {','    void Resource::CopyResource(Device& device, ResourceCopyArgs& args)\r\n    {\r\n        args.m_destination.m_motionVersion.Changed();'),
    ('    void Resource::CopySubResource(Device& device, ResourceCopyArgs& args)\r\n    {','    void Resource::CopySubResource(Device& device, ResourceCopyArgs& args)\r\n    {\r\n        args.m_destination.m_motionVersion.Changed();')],
 'src/d3d9on12.def':[
    ('    WePlayOn12WaterQuery=_WePlayOn12WaterQuery@4','    WePlayOn12WaterQuery=_WePlayOn12WaterQuery@4\r\n    WePlayOn12MailboxRegister=_WePlayOn12MailboxRegister@4\r\n    WePlayOn12MailboxQueue=_WePlayOn12MailboxQueue@4\r\n    WePlayOn12MailboxQuery=_WePlayOn12MailboxQuery@4\r\n    WePlayOn12MailboxGeometry=_WePlayOn12MailboxGeometry@4\r\n    WePlayOn12MotionConfigure=_WePlayOn12MotionConfigure@4\r\n    WePlayOn12MotionQueue=_WePlayOn12MotionQueue@4\r\n    WePlayOn12MotionQuery=_WePlayOn12MotionQuery@4\r\n    WePlayOn12MotionAutomatic=_WePlayOn12MotionAutomatic@4\r\n    WePlayOn12MotionColour=_WePlayOn12MotionColour@4\r\n    WePlayOn12MotionHistory=_WePlayOn12MotionHistory@4\r\n    WePlayOn12MotionReactive=_WePlayOn12MotionReactive@4\r\n    WePlayOn12PresentationControl=_WePlayOn12PresentationControl@4')],
}
# A validated 1x1 metadata marker cannot be a motion/reactive output texture.
# Consume it before scanning queued work for an output registration. Actual
# colour fills and invalid markers retain the original output lookup path.
_OFFER_OUTPUT='        if (mailboxResource && pColorFill->SubResourceIndex == 0) pDevice->GetMotionMailbox().OfferOutput(mailboxResource->GetUnderlyingResource(), pResource);\r\n'
_COLOR_FILL_COPY='        UINT subresourceIndices[MAX_PLANES];\r\n        UINT numPlanes;\r\n        pResource->ConvertAppSubresourceToDX12SubresourceIndices(pColorFill->SubResourceIndex, subresourceIndices, numPlanes);'
EDITS['src/9on12Resource.cpp'] += [(_OFFER_OUTPUT,''),(_COLOR_FILL_COPY,_OFFER_OUTPUT+_COLOR_FILL_COPY)]
# External presentation: while the SDK worker owns a window's presentation
# (frame generation), release this device's DXGI swap chain once and submit
# each frame's work without presenting. See native/on12_presentation_control.h.
EDITS['src/9on12SwapChain.cpp']=[
    ('#include "SwapChainHelper.hpp"','#include "SwapChainHelper.hpp"\r\n#include "on12_presentation_control.h"'),
    ('            HRESULT hr = E_FAIL;\r\n            if (GetAdapter().m_bSupportsNewPresent)',
     '            HRESULT hr = E_FAIL;\r\n'
     '            if (pKMTArgs && On12PresentationControl::External(pKMTArgs->hWindow))\r\n'
     '            {\r\n'
     '                std::shared_ptr<D3D12TranslationLayer::SwapChainManager> released;\r\n'
     '                {\r\n'
     '                    std::lock_guard lock( m_SwapChainManagerMutex );\r\n'
     '                    released.swap( m_SwapChainManager );\r\n'
     '                }\r\n'
     '                if (released) On12PresentationControl::Released();\r\n'
     '                released.reset();\r\n'
     '                GetContext().Flush( D3D12TranslationLayer::COMMAND_LIST_TYPE_ALL_MASK );\r\n'
     '                On12PresentationControl::Suppressed();\r\n'
     '                m_lockedResourceRanges.GetLocked()->clear();\r\n'
     '                return S_OK;\r\n'
     '            }\r\n'
     '            if (GetAdapter().m_bSupportsNewPresent)')]
ADDED={'include/on12_native_mailbox.h':'native/on12_native_mailbox.h','include/on12_buffer_version.h':'native/on12_buffer_version.h','src/on12_native_mailbox.cpp':'native/on12_native_mailbox.cpp',
    'include/on12_native_motion_packet.h':'native/on12_native_motion_packet.h','include/on12_native_motion.h':'native/on12_native_motion.h','src/on12_native_motion.cpp':'native/on12_native_motion.cpp',
    'include/on12_motion_assets.h':'native/on12_motion_assets.h','include/on12_pose_history.h':'native/on12_pose_history.h','include/on12_pose_bindings.h':'native/on12_pose_bindings.h'}
ADDED['include/on12_reactive_program.h']='native/on12_reactive_program.h'
ADDED['include/on12_placement_bindings.h']='native/on12_placement_bindings.h'
ADDED['include/on12_instance_contents.h']='native/on12_instance_contents.h'
ADDED['include/on12_alpha_history_state.h']='native/on12_alpha_history_state.h'
ADDED['include/on12_alpha_history_policy.h']='native/on12_alpha_history_policy.h'
ADDED['include/on12_alpha_dependencies.h']='native/on12_alpha_dependencies.h'
ADDED['include/on12_colour_motion_policy.h']='native/on12_colour_motion_policy.h'
ADDED['include/on12_native_colour_packet.h']='native/on12_native_colour_packet.h'
ADDED['include/on12_presentation_control.h']='native/on12_presentation_control.h'
ADDED['src/on12_presentation_control.cpp']='native/on12_presentation_control.cpp'
INPUTS=('tools/graphics_lab/on12_mailbox_patch.py','native/on12_native_mailbox_gpu.cpp','native/on12_native_mailbox_link.h',*ADDED.values())


def patched(name,raw):
    if hashlib.sha256(raw).hexdigest()!=PINS[name]:raise ValueError('Mailbox probe requires the exact water/worker source.')
    value=raw.decode('utf-8')
    for edit in EDITS[name]:
        before,after=edit[:2];count=edit[2]if len(edit)==3 else 1
        if value.count(before)!=count:raise ValueError('Mailbox source context is missing or ambiguous.')
        value=value.replace(before,after,count)
    return value.encode('utf-8')


def apply(directory):
    source=directory/'sources/D3D9On12'
    for name in EDITS:
        path=source/name;path.write_bytes(patched(name,path.read_bytes()))
    for name,original in ADDED.items():
        path=source/name
        if path.exists():raise ValueError('Mailbox source already exists.')
        path.write_bytes((ROOT/original).read_bytes())
