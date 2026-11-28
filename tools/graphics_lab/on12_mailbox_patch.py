"""Pinned deferred metadata probe layered on the exact water/worker runtime."""
import hashlib
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
PINS={
    'include/9on12Device.h':'630b135ad80d4b489eef471a07c75f5d837642a72f4a7727054884d437fd4361',
    'src/9on12Device.cpp':'7809e2911db7d87ee0a031b81552fd02ee15208d82499942b4448af714a571b9',
    'src/9on12Resource.cpp':'d9d4ee771fde98d5c9380558dbc997007fb5e0d1af292adbf10a67ad429c1633',
    'src/d3d9on12.def':'dcc565accc8ee9c56b14d77e124ba39be23da6c72147b945c0eb98ddbdaa3b37',
}
EDITS={
 'include/9on12Device.h':[
    ('#include "SharedResourceHelpers.hpp"','#include "SharedResourceHelpers.hpp"\r\n#include "on12_native_mailbox.h"'),
    ('        ConstantsManager &GetConstantsManager() { return m_constantsManager; }','        ConstantsManager &GetConstantsManager() { return m_constantsManager; }\r\n        On12NativeMailbox::State& GetMotionMailbox() { return m_motionMailbox; }'),
    ('        ConstantsManager m_constantsManager;','        ConstantsManager m_constantsManager;\r\n        On12NativeMailbox::State m_motionMailbox;')],
 'src/9on12Device.cpp':[
    ('        On12WaterCompat::DeviceReady();','        On12WaterCompat::DeviceReady();\r\n        m_motionMailbox.Register(&GetDevice());'),
    ('        HRESULT hr = m_pipelineState.ResolveDeferredState(*this, BaseVertexStart, BaseIndexStart);','        m_motionMailbox.ObserveDrawOwner();\r\n        m_motionMailbox.ConsumeDraw();\r\n        HRESULT hr = m_pipelineState.ResolveDeferredState(*this, BaseVertexStart, BaseIndexStart);')],
 'src/9on12Resource.cpp':[
    ('        UINT subresourceIndices[MAX_PLANES];\r\n        UINT numPlanes;\r\n        pResource->ConvertAppSubresourceToDX12SubresourceIndices(pColorFill->SubResourceIndex, subresourceIndices, numPlanes);',
     '        auto* mailboxResource = pResource->GetUnderlyingResource();\r\n        if (mailboxResource && pColorFill->SubResourceIndex == 0 && pColorFill->DstRect.left == 0 && pColorFill->DstRect.top == 0 && pColorFill->DstRect.right == 1 && pColorFill->DstRect.bottom == 1)\r\n        {\r\n            auto* native = mailboxResource->GetUnderlyingResource();\r\n            const auto description = native->GetDesc();\r\n            if (description.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && description.Width == 1 && description.Height == 1 && description.Format == DXGI_FORMAT_B8G8R8A8_UNORM && description.SampleDesc.Count == 1 && pDevice->GetMotionMailbox().Receive(native, pColorFill->Color)) return S_OK;\r\n        }\r\n        UINT subresourceIndices[MAX_PLANES];\r\n        UINT numPlanes;\r\n        pResource->ConvertAppSubresourceToDX12SubresourceIndices(pColorFill->SubResourceIndex, subresourceIndices, numPlanes);')],
 'src/d3d9on12.def':[
    ('    WePlayOn12WaterQuery=_WePlayOn12WaterQuery@4','    WePlayOn12WaterQuery=_WePlayOn12WaterQuery@4\r\n    WePlayOn12MailboxRegister=_WePlayOn12MailboxRegister@4\r\n    WePlayOn12MailboxQueue=_WePlayOn12MailboxQueue@4\r\n    WePlayOn12MailboxQuery=_WePlayOn12MailboxQuery@4')],
}
ADDED={'include/on12_native_mailbox.h':'native/on12_native_mailbox.h','src/on12_native_mailbox.cpp':'native/on12_native_mailbox.cpp'}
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
