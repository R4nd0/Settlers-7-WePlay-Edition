"""Pinned deferred metadata probe layered on the exact water/worker runtime."""
import hashlib
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
PINS={
    'include/9on12Resource.h':'a2e64bb3a672d4baac2129674873d40c60ba7aaeb1a58bb89f8b0c33fc01a3e1',
    'include/9on12InputAssembly.h':'c2286734bafb56d783fba79800144d9e7407c1e9632af91e0726cb8e16815883',
    'src/9on12InputAssembly.cpp':'e486cb9c7ea0ad57a6a1a6ab73b448e6f567b2e8aa589f83f7935b6e6b27dde7',
    'src/9on12Blit.cpp':'0e553c2b91439fbdaf4f00f53cc954383a5bdd477199b507f68477d8c90f2e99',
    'include/9on12draw.inl':'f367730885aa02170bf6d5d89fb412bbe50affa73d0228be9cc1a0d70b726a36',
    'include/9on12InputLayout.h':'c773b1904529a5dbce5077a7b6718b6ac1b7abbc1e42b2103f01641347d6db00',
    'src/9on12InputLayout.cpp':'8bd9e58360bfbf015f5490a56061f0def7048845ff5ed124574b9e760be92e48',
    'include/9on12Device.h':'630b135ad80d4b489eef471a07c75f5d837642a72f4a7727054884d437fd4361',
    'src/9on12Device.cpp':'7809e2911db7d87ee0a031b81552fd02ee15208d82499942b4448af714a571b9',
    'src/9on12Resource.cpp':'d9d4ee771fde98d5c9380558dbc997007fb5e0d1af292adbf10a67ad429c1633',
    'src/d3d9on12.def':'dcc565accc8ee9c56b14d77e124ba39be23da6c72147b945c0eb98ddbdaa3b37',
}
EDITS={
 'include/9on12InputLayout.h':[
    ('#pragma once','#pragma once\r\n#include "on12_native_mailbox.h"'),
    ('        WeakHash GetHash();','        WeakHash GetHash();\r\n        std::uint64_t MotionLayoutId() const { return m_motionLayoutId; }'),
    ('        WeakHash m_hash;','        WeakHash m_hash;\r\n        std::uint64_t m_motionLayoutId = 0;')],
 'src/9on12InputLayout.cpp':[
    ('    HRESULT InputLayout::Init(_In_ CONST D3DDDIVERTEXELEMENT* pVertexElements, UINT numElements)\r\n    {','    HRESULT InputLayout::Init(_In_ CONST D3DDDIVERTEXELEMENT* pVertexElements, UINT numElements)\r\n    {\r\n        m_motionLayoutId = On12NativeMailbox::NextLayoutIdentity();')],
 'include/9on12Resource.h':[
    ('#pragma once','#pragma once\r\n#include "on12_native_mailbox.h"\r\n#include "on12_buffer_version.h"'),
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
        }'''.replace('\n','\r\n')),
    ('        UINT64 m_ID;','        UINT64 m_ID;\r\n        On12NativeMailbox::BufferVersion m_motionVersion;')],
 'include/9on12InputAssembly.h':[
    ('#pragma once','#pragma once\r\n#include "on12_native_mailbox.h"'),
    ('    class Device;','    class Device;\r\n    struct D3D12VertexShader;'),
    ('        UINT GetNumBoundStreams() { return m_numBoundVBs; }','        UINT GetNumBoundStreams() { return m_numBoundVBs; }\r\n        On12NativeMailbox::Geometry MotionGeometry(const D3D12VertexShader* shader);')],
 'src/9on12InputAssembly.cpp':[
    ('    bool InputAssembly::InputBufferNeedsUpload(UINT streamIndex)', '''    On12NativeMailbox::Geometry InputAssembly::MotionGeometry(const D3D12VertexShader* shader)
        {
            On12NativeMailbox::Geometry geometry;
            geometry.streams = 0; geometry.unsupported = 0;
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
                geometry.used_mask |= 1u << element.InputSlot;
                if (element.InputSlotClass != D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA) geometry.instance_mask |= 1u << element.InputSlot;
            }
            On12NativeMailbox::QualifyBuffers(geometry);
            return geometry;
        }

    bool InputAssembly::InputBufferNeedsUpload(UINT streamIndex)'''.replace('\n','\r\n'))],
 'include/9on12Device.h':[
    ('#include "SharedResourceHelpers.hpp"','#include "SharedResourceHelpers.hpp"\r\n#include "on12_native_mailbox.h"'),
    ('        ConstantsManager &GetConstantsManager() { return m_constantsManager; }','        ConstantsManager &GetConstantsManager() { return m_constantsManager; }\r\n        On12NativeMailbox::State& GetMotionMailbox() { return m_motionMailbox; }'),
    ('        ConstantsManager m_constantsManager;','        ConstantsManager m_constantsManager;\r\n        On12NativeMailbox::State m_motionMailbox;')],
 'src/9on12Device.cpp':[
    ('        On12WaterCompat::DeviceReady();','        On12WaterCompat::DeviceReady();\r\n        m_motionMailbox.Register(&GetDevice());'),
    ('                hr = pTranslationLayerResource->GetUnderlyingResource()->QueryInterface(riid, ppv);','                pResource->MotionExternal();\r\n                hr = pTranslationLayerResource->GetUnderlyingResource()->QueryInterface(riid, ppv);')],
 'include/9on12draw.inl':[
    ('\r\n        if ((device.GetPipelineState().GetPixelStage().GetNumBoundRenderTargets()', '''
        struct MailboxGuard {
            On12NativeMailbox::State& state; bool pending;
            explicit MailboxGuard(On12NativeMailbox::State& value) : state(value), pending(false) { state.ObserveDrawOwner(); pending = state.Pending(); }
            ~MailboxGuard() { if (pending) state.DiscardDraw(); }
        } mailbox(device.GetMotionMailbox());
        if ((device.GetPipelineState().GetPixelStage().GetNumBoundRenderTargets()'''.replace('\n','\r\n')),
    ('        instancesToDraw = (streamFrequence & D3DSTREAMSOURCE_INDEXEDDATA) ? streamFrequence &~D3DSTREAMSOURCE_INDEXEDDATA : 1;', '''        instancesToDraw = (streamFrequence & D3DSTREAMSOURCE_INDEXEDDATA) ? streamFrequence &~D3DSTREAMSOURCE_INDEXEDDATA : 1;
        if (mailbox.pending && SUCCEEDED(hr)) {
            auto geometry = ia.MotionGeometry(device.GetPipelineState().GetVertexStage().GetCurrentD3D12VertexShader());
            auto offset = [](OffsetArg value, DWORD& units) -> INT {
                if (value.m_type == OFFSET_IN_BYTES) { units = 3; return value.GetOffsetInBytes(); }
                if (value.m_type == OFFSET_IN_INDICES) { units = 2; return static_cast<INT>(value.GetOffsetInIndices()); }
                units = 1; return value.GetOffsetInVertices();
            };
            geometry.draw.vertex_offset = offset(BaseVertexStart, geometry.draw.vertex_units); geometry.draw.vertices = vertexCount;
            geometry.draw.index_offset = offset(baseIndexLocation, geometry.draw.index_units); geometry.draw.indices = indexCount;
            geometry.draw.primitive = primitiveType; geometry.draw.instances = instancesToDraw;
            On12NativeMailbox::QualifyBuffers(geometry);
            if (mailbox.state.ConsumeDraw(&geometry) == On12NativeMailbox::Accepted) mailbox.pending = false;
        }'''.replace('\n','\r\n'))],
 'src/9on12Resource.cpp':[
    ('        UINT subresourceIndices[MAX_PLANES];\r\n        UINT numPlanes;\r\n        pResource->ConvertAppSubresourceToDX12SubresourceIndices(pColorFill->SubResourceIndex, subresourceIndices, numPlanes);',
     '        auto* mailboxResource = pResource->GetUnderlyingResource();\r\n        if (mailboxResource && pColorFill->SubResourceIndex == 0 && pColorFill->DstRect.left == 0 && pColorFill->DstRect.top == 0 && pColorFill->DstRect.right == 1 && pColorFill->DstRect.bottom == 1)\r\n        {\r\n            auto* native = mailboxResource->GetUnderlyingResource();\r\n            const auto description = native->GetDesc();\r\n            if (description.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && description.Width == 1 && description.Height == 1 && description.Format == DXGI_FORMAT_B8G8R8A8_UNORM && description.SampleDesc.Count == 1 && pDevice->GetMotionMailbox().Receive(native, pColorFill->Color)) return S_OK;\r\n        }\r\n        UINT subresourceIndices[MAX_PLANES];\r\n        UINT numPlanes;\r\n        pResource->ConvertAppSubresourceToDX12SubresourceIndices(pColorFill->SubResourceIndex, subresourceIndices, numPlanes);'),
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
    ('    WePlayOn12WaterQuery=_WePlayOn12WaterQuery@4','    WePlayOn12WaterQuery=_WePlayOn12WaterQuery@4\r\n    WePlayOn12MailboxRegister=_WePlayOn12MailboxRegister@4\r\n    WePlayOn12MailboxQueue=_WePlayOn12MailboxQueue@4\r\n    WePlayOn12MailboxQuery=_WePlayOn12MailboxQuery@4\r\n    WePlayOn12MailboxGeometry=_WePlayOn12MailboxGeometry@4')],
}
ADDED={'include/on12_native_mailbox.h':'native/on12_native_mailbox.h','include/on12_buffer_version.h':'native/on12_buffer_version.h','src/on12_native_mailbox.cpp':'native/on12_native_mailbox.cpp'}
INPUTS=('tools/graphics_lab/on12_mailbox_patch.py','native/on12_native_mailbox_gpu.cpp','native/on12_native_mailbox_link.h',*ADDED.values())


def patched(name,raw):
    if hashlib.sha256(raw).hexdigest()!=PINS[name]:raise ValueError('Mailbox probe requires the exact water/worker source.')
    value=raw.decode('utf-8')
    for before,after in EDITS[name]:
        if value.count(before)!=1:raise ValueError('Mailbox source context is missing or ambiguous.')
        value=value.replace(before,after,1)
    return value.encode('utf-8')


def apply(directory):
    source=directory/'sources/D3D9On12'
    for name in EDITS:
        path=source/name;path.write_bytes(patched(name,path.read_bytes()))
    for name,original in ADDED.items():
        path=source/name
        if path.exists():raise ValueError('Mailbox source already exists.')
        path.write_bytes((ROOT/original).read_bytes())
