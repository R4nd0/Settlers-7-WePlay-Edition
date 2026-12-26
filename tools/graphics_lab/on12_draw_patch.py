"""Cheaper draws of the product runtime (docs/ON12-DRAW-CPU.md).

Applied after on12_loading_patch; edits D3D9On12 and D3D12TranslationLayer
(both bound by the pinned upstream archives, contexts must occur exactly).
Each aid has its own switch in native/on12_draw_switches.h:

- Settled: a resource bound for a draw that this command list already uses in
  the wanted state leaves the list of transitions at once.
- Constants: a constant set to the value it has is no change, and a change
  behind the registers the bound program reads waits until a program reads it.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LAYER, RUNTIME = 'D3D12TranslationLayer', 'D3D9On12'
PCH = '#include "pch.h"\n'

EDITS = {
    LAYER + '/src/ResourceState.cpp': [
        (PCH, PCH + '#include "on12_draw_switches.h"\n'),
        ('    void ResourceStateManager::ApplyAllResourceTransitions(bool bIsPreDraw) noexcept(false)\n    {\n',
         '    void ResourceStateManager::ApplyAllResourceTransitions(bool bIsPreDraw) noexcept(false)\n    {\n'
         '        if (bIsPreDraw && On12Draws::On(On12Draws::Settled))\n'
         '        {\n'
         '            // Most resources of a draw were used by this command list before, in the same state.\n'
         '            // Everything below would then only store the values that are there already.\n'
         '            constexpr auto Graphics = COMMAND_LIST_TYPE::GRAPHICS;\n'
         '            const UINT64 CurrentID = m_ImmCtx.GetCommandListManager(Graphics)->GetCommandListID();\n'
         '            ForEachTransitioningResource([=](TransitionableResourceBase& ResourceBase) -> TransitionResult\n'
         '            {\n'
         '                if (!ResourceBase.m_DesiredState.AreAllSubresourcesSame())\n'
         '                {\n'
         '                    return TransitionResult::Keep;\n'
         '                }\n'
         '                const CDesiredResourceState::SubresourceInfo Desired = ResourceBase.m_DesiredState.GetSubresourceInfo(0);\n'
         '                if (Desired.Flags != SubresourceTransitionFlags::TransitionPreDraw || Desired.CommandListType != Graphics)\n'
         '                {\n'
         '                    return TransitionResult::Keep;\n'
         '                }\n'
         '                if (Desired.State != UNKNOWN_RESOURCE_STATE)\n'
         '                {\n'
         '                    Resource& CurResource = static_cast<Resource&>(ResourceBase);\n'
         '                    if (IsD3D12WriteState(Desired.State, Desired.Flags) || !ResourceBase.m_ResourceDeferredWaits.empty() ||\n'
         '                        CurResource.m_LastUsedCommandListID[(UINT)Graphics] != CurrentID)\n'
         '                    {\n'
         '                        return TransitionResult::Keep;\n'
         '                    }\n'
         '                    const CCurrentResourceState& Current = CurResource.GetIdentity()->m_currentState;\n'
         '                    if (!Current.AreAllSubresourcesSame() || !Current.IsExclusiveState(0))\n'
         '                    {\n'
         '                        return TransitionResult::Keep;\n'
         '                    }\n'
         '                    const auto& Exclusive = Current.GetExclusiveSubresourceState(0);\n'
         '                    if (Exclusive.CommandListType != Graphics || Exclusive.FenceValue != CurrentID ||\n'
         '                        (Exclusive.State & Desired.State) != Desired.State)\n'
         '                    {\n'
         '                        return TransitionResult::Keep;\n'
         '                    }\n'
         '                    const auto* pResidency = CurResource.GetResidencyHandle();\n'
         '                    if (pResidency && !pResidency->CommandListsUsedOn[(UINT)Graphics])\n'
         '                    {\n'
         '                        return TransitionResult::Keep;\n'
         '                    }\n'
         '                }\n'
         '                ResourceBase.m_DesiredState.Reset();\n'
         '                return TransitionResult::Remove;\n'
         '            });\n'
         '            if (D3D12TranslationLayer::IsListEmpty(&m_TransitionListHead))\n'
         '            {\n'
         '                return;\n'
         '            }\n'
         '        }\n\n')],
    RUNTIME + '/include/9on12Constants.h': [
        ('#pragma once\n', '#pragma once\n#include <emmintrin.h>\n#include "on12_draw_switches.h"\n'),
        ('                m_lastCopySize(0),\n                m_dataDirty(false),\n', '                m_uploaded(0),\n'),
        ('                memcpy(pDest, pData, copySize);\n                m_dataDirty = true;\n',
         '                if (!On12Draws::On(On12Draws::Constants))\n'
         '                {\n'
         '                    memcpy(pDest, pData, copySize);\n'
         '                    m_uploaded = 0;\n'
         '                    return;\n'
         '                }\n'
         '                // Compared as bits: -0 is a change, a NaN set again is none.\n'
         '                const BYTE* pSource = static_cast<const BYTE*>(pData);\n'
         '                UINT same = 0;\n'
         '                while (copySize - same >= 16 && _mm_movemask_epi8(_mm_cmpeq_epi32(\n'
         '                    _mm_loadu_si128(reinterpret_cast<const __m128i*>(pDest + same)), _mm_loadu_si128(reinterpret_cast<const __m128i*>(pSource + same)))) == 0xffff)\n'
         '                {\n'
         '                    same += 16;\n'
         '                }\n'
         '                if (same == copySize || memcmp(pDest + same, pSource + same, copySize - same) == 0)\n'
         '                {\n'
         '                    return;\n'
         '                }\n'
         '                memcpy(pDest + same, pSource + same, copySize - same);\n'
         '                m_uploaded = min(m_uploaded, startReg + same / m_sizePerElement);\n'),
        ('                if (maxSet && (m_dataDirty || maxSet > m_lastCopySize))\n', '                if (maxSet > m_uploaded)\n'),
        ('                    m_dataDirty = false;\n                    m_lastCopySize = maxSet;\n', '                    m_uploaded = maxSet;\n'),
        ('            size_t m_lastCopySize;\n\n            bool m_dataDirty;\n', '            UINT m_uploaded; // leading registers the bound copy holds as they are now\n')],
    RUNTIME + '/src/d3d9on12.def': [
        ('    WePlayOn12Loading=_WePlayOn12Loading@4', '    WePlayOn12Loading=_WePlayOn12Loading@4\n    WePlayOn12Draws=_WePlayOn12Draws@4')],
}
ADDED = {
    LAYER + '/include/on12_draw_switches.h': 'native/on12_draw_switches.h',
    RUNTIME + '/src/on12_draw_control.cpp': 'native/on12_draw_control.cpp',
}
INPUTS = ('tools/graphics_lab/on12_draw_patch.py', *ADDED.values())


def patched(name, raw):
    value = raw.decode('utf-8')
    line = '\r\n' if '\r\n' in value else '\n'
    for before, after in EDITS[name]:
        before, after = before.replace('\n', line), after.replace('\n', line)
        if value.count(before) != 1:
            raise ValueError('Draw source context is missing or ambiguous: ' + name)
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
            raise ValueError('Draw source already exists.')
        path.write_bytes((ROOT / original).read_bytes())
