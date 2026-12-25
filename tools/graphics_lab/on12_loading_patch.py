"""Loading aids of the product runtime: no long frame when a view needs new data.

Applied after on12_product_patch; edits D3D9On12 and D3D12TranslationLayer
(both bound by the pinned upstream archives, contexts must occur exactly).

- Small static buffers are placed into ready memory (native/on12_buffer_stock.h).
- Idle upload blocks are kept for the next burst instead of trimmed to nothing.
- The first write lock of a buffer nothing has written yet does not read it
  back from the GPU first (that is a copy, a submission and a wait per buffer).
- Known pipelines are created ahead on worker threads (on12_pipeline_store.h).
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LAYER, RUNTIME = 'D3D12TranslationLayer', 'D3D9On12'
PCH = '#include "pch.h"\n'

EDITS = {
    LAYER + '/src/PipelineState.cpp': [
        (PCH, PCH + '#include "on12_pipeline_store.h"\n'),
        ('        HRESULT hr = (m_pParent->m_pDevice12.get()->*PSOTraits::GetCreate())(&PSOTraits::GetDesc(*this), IID_PPV_ARGS(GetForCreate()));\n',
         '        HRESULT hr = S_FALSE;\n'
         '        if constexpr (Type == e_Draw)\n'
         '        {\n'
         '            auto& store = On12PipelineStore::Known();\n'
         '            store.Device(m_pParent->m_pDevice12.get());\n'
         '            hr = store.Create(m_pParent->m_pDevice12.get(), PSOTraits::GetDesc(*this), GetForCreate());\n'
         '        }\n'
         '        if (hr != S_OK)\n'
         '            hr = (m_pParent->m_pDevice12.get()->*PSOTraits::GetCreate())(&PSOTraits::GetDesc(*this), IID_PPV_ARGS(GetForCreate()));\n')],
    LAYER + '/src/RootSignature.cpp': [
        (PCH, PCH + '#include "on12_pipeline_store.h"\n'),
        ('        ThrowFailure(m_pParent->m_pDevice12->CreateRootSignature(m_pParent->GetNodeMask(), pBlob, BlobSize, IID_PPV_ARGS(GetForCreate())));\n',
         '        ThrowFailure(m_pParent->m_pDevice12->CreateRootSignature(m_pParent->GetNodeMask(), pBlob, BlobSize, IID_PPV_ARGS(GetForCreate())));\n'
         '        (void)GetForImmediateUse()->SetPrivateData(On12PipelineStore::RootId, static_cast<UINT>(BlobSize), pBlob);\n')],
    LAYER + '/src/Resource.cpp': [
        (PCH, PCH + '#include "on12_buffer_stock.h"\n'),
        ('            m_pParent->TryAllocateResourceWithFallback([&]()\n            {\n                if (m_creationArgs.m_PrivateCreateFn)',
         '            bool stocked = false;\n'
         '            m_pParent->TryAllocateResourceWithFallback([&]()\n            {\n                if (m_creationArgs.m_PrivateCreateFn)'),
        ('                else\n                {\n                    hr = m_pParent->m_pDevice12->CreateCommittedResource(',
         '                else if (m_creationArgs.m_bManageResidency && !Flags11.MiscFlags\n'
         '                    && On12BufferStock::Create(m_pParent->m_pDevice12.get(), HeapDesc.Properties, HeapDesc.Flags, Desc12, IID_PPV_ARGS(&m_Identity->m_spUnderlyingResource)))\n'
         '                {\n'
         '                    stocked = true; // its heap stays resident, there is nothing to manage per buffer\n'
         '                }\n'
         '                else\n                {\n                    hr = m_pParent->m_pDevice12->CreateCommittedResource('),
        ('                !bTiledResource &&\n                m_creationArgs.m_bManageResidency)',
         '                !bTiledResource &&\n                !stocked &&\n                m_creationArgs.m_bManageResidency)')],
    LAYER + '/src/ImmediateContext.cpp': [
        (PCH, PCH + '#include "on12_buffer_stock.h"\n#include "on12_loading_switches.h"\n#include "on12_pipeline_store.h"\n'),
        ('    Shutdown();\n\n    //Ensure all remaining allocations are cleaned up\n    TrimDeletedObjects(true);\n',
         '    Shutdown();\n\n    //Ensure all remaining allocations are cleaned up\n    TrimDeletedObjects(true);\n'
         '    On12PipelineStore::Known().Close(m_pDevice12.get());\n    On12BufferStock::Close(m_pDevice12.get());\n'),
        ('    m_UploadBufferPool.Trim(GetCompletedFenceValue(CommandListType(AllocatorHeapType::Upload)));',
         '    m_UploadBufferPool.Trim(GetCompletedFenceValue(CommandListType(AllocatorHeapType::Upload)), On12Loading::KeepUploads ? &On12Loading::KeptUploads : nullptr);'),
        ('    const bool bNeedsReadbackCopy = MapType == MAP_TYPE_READ || MapType == MAP_TYPE_READWRITE\n',
         '    // Nothing has written this buffer yet (see SynchronizeForMap): its contents\n'
         '    // are zero, there is no point in asking the GPU for them.\n'
         '    const bool bFresh = MapType == MAP_TYPE_WRITE && On12Loading::SkipFreshReads\n'
         '        && pResource->Parent()->ResourceDimension12() == D3D12_RESOURCE_DIMENSION_BUFFER\n'
         '        && !pResource->m_creationArgs.IsShared() && !pResource->m_creationArgs.m_PrivateCreateFn\n'
         '        && pResource->GetCurrentCpuHeap(Subresource) == nullptr && !pResource->GetDynamicTextureData(Subresource).AnyPlaneMapped()\n'
         '        && pResource->m_Identity->m_currentState.GetExclusiveSubresourceState(Subresource).CommandListType == COMMAND_LIST_TYPE::UNKNOWN;\n'
         '    const bool bNeedsReadbackCopy = MapType == MAP_TYPE_READ || MapType == MAP_TYPE_READWRITE\n'),
        ('        || MapType == MAP_TYPE_WRITE;\n', '        || (MapType == MAP_TYPE_WRITE && !bFresh);\n'),
        ('        if (!MapUnderlyingSynchronize(pRenameResource, PlaneIndex, MapType, DoNotWait, pReadWriteRange, pMap))\n        {\n            return false;\n        }\n',
         '        if (!MapUnderlyingSynchronize(pRenameResource, PlaneIndex, MapType, DoNotWait, pReadWriteRange, pMap))\n        {\n            return false;\n        }\n'
         '        if (bFresh)\n        {\n'
         '            // Pooled upload memory is not empty; the caller may write less than it locked.\n'
         '            memset(pMap->pData, 0, pReadWriteRange ? pReadWriteRange->right - pReadWriteRange->left : static_cast<size_t>(pRenameResource->AppDesc()->Width()));\n'
         '            ++On12Loading::FreshLockCount;\n        }\n')],
    LAYER + '/include/ImmediateContext.hpp': [
        ('    void Trim(UINT64 TrimThreshold, UINT64 CurrentFenceValue)\n    {\n        auto lock = m_pLock ? std::unique_lock(*m_pLock) : std::unique_lock<std::mutex>();\n',
         '    void Trim(UINT64 TrimThreshold, UINT64 CurrentFenceValue, size_t Keep = 0)\n    {\n        auto lock = m_pLock ? std::unique_lock(*m_pLock) : std::unique_lock<std::mutex>();\n'
         '        if (m_Pool.size() <= Keep)\n        {\n            return;\n        }\n'),
        ('    void Trim(UINT64 CurrentFenceValue)\n    {\n        auto Lock = m_Lock.TakeLock();\n\n        for (TPool& pool : m_MultiPool)\n        {\n            pool.Trim(m_TrimThreshold, CurrentFenceValue);\n        }\n',
         '    void Trim(UINT64 CurrentFenceValue, size_t (*Keep)(size_t) noexcept = nullptr)\n    {\n        auto Lock = m_Lock.TakeLock();\n\n        size_t level = 0;\n        for (TPool& pool : m_MultiPool)\n        {\n            pool.Trim(m_TrimThreshold, CurrentFenceValue, Keep ? Keep(level) : 0);\n            ++level;\n        }\n')],
    RUNTIME + '/src/d3d9on12.def': [
        ('    WePlayOn12WaterQuery=_WePlayOn12WaterQuery@4', '    WePlayOn12WaterQuery=_WePlayOn12WaterQuery@4\n    WePlayOn12Loading=_WePlayOn12Loading@4')],
}
ADDED = {
    LAYER + '/include/on12_buffer_stock.h': 'native/on12_buffer_stock.h',
    LAYER + '/include/on12_loading_switches.h': 'native/on12_loading_switches.h',
    LAYER + '/include/on12_pipeline_store.h': 'native/on12_pipeline_store.h',
    RUNTIME + '/include/on12_loading_control.h': 'native/on12_loading_control.h',
    RUNTIME + '/src/on12_loading_control.cpp': 'native/on12_loading_control.cpp',
}
INPUTS = ('tools/graphics_lab/on12_loading_patch.py', *ADDED.values())


def patched(name, raw):
    value = raw.decode('utf-8')
    line = '\r\n' if '\r\n' in value else '\n'
    for before, after in EDITS[name]:
        before, after = before.replace('\n', line), after.replace('\n', line)
        if value.count(before) != 1:
            raise ValueError('Loading source context is missing or ambiguous: ' + name)
        value = value.replace(before, after)
    return value.encode('utf-8')


def apply(directory):
    source = directory / 'sources'
    for name in EDITS:
        path = source / name
        path.write_bytes(patched(name, path.read_bytes()))
    for name, original in ADDED.items():
        path = source / name
        if path.exists():
            raise ValueError('Loading source already exists.')
        path.write_bytes((ROOT / original).read_bytes())
