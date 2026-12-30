// Who gets a scarce good (neo_scarce_goods.h), at the two places where the
// source choice at 7A7B10 has found a finished good: after the own storehouse,
// and after all other finished goods, before a workyard is asked to make it.
// No saved state: the answer follows from the requests of the running match.
#include "neo_scarce_goods.h"
neo_scarce_goods::Layout neo_scarce_layout{};
uintptr_t neo_scarce_own_stock=0,neo_scarce_found=0,neo_scarce_order=0;
int NeoScarceIntent(uintptr_t priority,uintptr_t request) { // nearest mark set by hand, as the transport order reads it
    unsigned depth=0;
    for(auto node=request;node && depth<32;++depth) {
        const auto id=LabPriorityWord(node+8);
        if(LabPriorityResolve(priority,id)!=node)return 0;
        const auto& mark=neo_fifo_marks[id&65535u];
        if(mark.Matches(id,LabPriorityWord(node+0x2c),node) && mark.intent!=neo_fifo::Intent::Ordinary)return static_cast<int>(mark.intent);
        const auto parent=LabPriorityWord(node+0x24);
        node=parent?LabPriorityResolve(priority,parent):0;
    }
    return 0;
}
void __stdcall ChooseNeoScarceGood(uintptr_t request,uint32_t* result) {
    const auto error=GetLastError();
    __try {
        uint32_t turn=0;const auto priority=result[2] && NeoFifoOwner()?NeoFifoWorld(turn):0;
        if(priority) {
            NeoFifoEpoch(priority,turn);
            if(neo_fifo_enabled && neo_fifo_fresh && neo_scarce_goods::StepsBack(neo_scarce_layout,request,
                [priority](uintptr_t other){return NeoScarceIntent(priority,other);},neo_scarce_goods::Among::Workyards))
                neo_scarce_goods::NoSource(result);
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {++neo_fifo_compare_errors;} // the status command then refuses the match
    SetLastError(error);
}
__declspec(naked) void NeoScarceOwnStockBridge() { // ecx: request, stack: result
    __asm {
        push esi
        mov esi,ecx
        push dword ptr [esp+8]
        call dword ptr [neo_scarce_own_stock]
        push dword ptr [esp+8]
        push esi
        call ChooseNeoScarceGood
        pop esi
        ret 4
    }
}
__declspec(naked) void NeoScarceFoundBridge() { // esi: request, edi: result
    __asm {
        push edi
        push esi
        call ChooseNeoScarceGood
        cmp dword ptr [edi+8],0
        jne taken
        jmp dword ptr [neo_scarce_order]
taken:
        jmp dword ptr [neo_scarce_found]
    }
}
