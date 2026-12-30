#include "offline_bootstrap.cpp"
#include "neo_road_guard_fixture.h"
#include <cstdio>
void ReportLocalStatus(const char*) {}
namespace {
uint32_t stock_good=0,seen_request=0;
void __fastcall StockFixture(uint32_t* request,void*,uint32_t* result) { // stands in for the search in the own storehouse
    seen_request=static_cast<uint32_t>(reinterpret_cast<uintptr_t>(request));
    for(int i=0;i<11;++i)result[i]=7;
    result[2]=stock_good;
}
uint32_t outcome=0,kept_request=0,kept_result=0;
__declspec(naked) void OrderFixture() { __asm {
    mov outcome,1
    mov kept_request,esi
    mov kept_result,edi
    ret
} }
__declspec(naked) void FoundFixture() { __asm {
    mov outcome,2
    mov kept_request,esi
    mov kept_result,edi
    ret
} }
void CallFound(uint32_t* request,uint32_t* result) {
    __asm {
        push esi
        push edi
        mov esi,request
        mov edi,result
        call NeoScarceFoundBridge
        pop edi
        pop esi
    }
}
void CallOwn(uint32_t* request,uint32_t* result) {
    __asm {
        push result
        mov ecx,request
        call NeoScarceOwnStockBridge
    }
}
}
int main() {
    unsigned checks=0,failures=0;
    auto check=[&](bool value,int line){++checks;if(!value){++failures;std::printf("FAIL line %d\n",line);}};
#define CHECK(value) check((value),__LINE__)
    auto* image=static_cast<unsigned char*>(VirtualAlloc(nullptr,0x1106000,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE));
    if(!image)return 2;
    image_base=reinterpret_cast<uintptr_t>(image);
    auto address=[](const void* p){return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p));};
    auto put=[](uintptr_t p,uint32_t value){memcpy(reinterpret_cast<void*>(p),&value,4);};
    for(bool steam:{false,true}) {
        steam_history=steam;initialization=2;local_connect_probe=true;bootstrap_thread=GetCurrentThreadId();
        uint32_t replay[16]{},logic[0x160/4]{},main[4]{},priority[0x1140/4]{},slots[14]{};
        put(NativeVA(0x13a5200),address(replay));put(NativeVA(0x13a5220),address(logic));
        replay[0]=NativeVA(0x1133f40);replay[11]=100;
        logic[0]=NativeVA(0x1141534);logic[0x14c/4]=address(main);
        main[0]=NativeVA(0x1147f40);main[1]=address(priority);priority[0]=NativeVA(0x1148328);
        priority[0x1134/4]=address(slots);priority[0x1138/4]=address(slots+14);
        // Two workyards of player 1. Job A lacks coal and iron, job B only coal.
        uint32_t job[2][0x78/4]{},request[4][0xdc/4]{},list[2][2]{};
        for(unsigned i=0;i<2;++i) {
            slots[2+i*2]=0x10001+i;slots[3+i*2]=address(job[i]);
            job[i][0]=NativeVA(0x1148b6c);job[i][2]=0x10001+i;job[i][0x48/4]=13;job[i][0x4c/4]=65564+i;
            job[i][0x3c/4]=address(list[i]);job[i][0x40/4]=address(list[i]+2);
        }
        for(unsigned i=0;i<4;++i) { // 0,1: coal and iron for A; 2,3: coal and iron for B
            slots[6+i*2]=0x10003+i;slots[7+i*2]=address(request[i]);auto* r=request[i];
            r[0]=NativeVA(0x1148a68);r[2]=0x10003+i;r[0x2c/4]=50;r[0x34/4]=1;r[0x48/4]=i%2?5:4;
            r[0x24/4]=0x10001+i/2;r[0x38/4]=address(job[i/2]);list[i/2][i%2]=address(r);
        }
        request[3][1]=6; // the iron of B has arrived
        SetUpNeoRoadQueryGuards();
        neo_scarce_layout={NativeVA(0x13a5220),NativeVA(0x13a5200),NativeVA(0x1148a68),0x1134,0x48,0x3c,0x48};
        neo_scarce_own_stock=address(&StockFixture);neo_scarce_found=address(&FoundFixture);neo_scarce_order=address(&OrderFixture);
        memset(neo_fifo_marks,0,sizeof(neo_fifo_marks));
        neo_fifo_priority=address(priority);neo_fifo_last_turn=100;neo_fifo_enabled=true;neo_fifo_fresh=true;neo_fifo_compare_errors=0;
        uint32_t result[11];
        auto gets=[&](unsigned i){
            stock_good=4;SetLastError(777);CallOwn(request[i],result);CHECK(GetLastError()==777 && seen_request==address(request[i]));
            const bool own=result[2]!=0;
            if(own)for(int k=0;k<11;++k)CHECK(result[k]==(k==2?4u:7u));
            else for(int k=0;k<11;++k)CHECK(result[k]==(k==3 || k==4?0x7f7fffffu:0u));
            for(auto& word:result)word=7;
            CallFound(request[i],result);
            CHECK(outcome==(own?2u:1u) && kept_request==address(request[i]) && kept_result==address(result));
            return own;
        };
        CHECK(!gets(0));CHECK(gets(2));                                  // the job that lacks less gets the coal
        request[3][1]=0;CHECK(gets(0));CHECK(gets(2));request[3][1]=6;   // equal: first come, first served, as before
        request[2][1]=3;CHECK(gets(0));request[2][1]=0;                  // nobody else waits
        request[2][1]=4;CHECK(!gets(0));request[2][1]=0;                 // a workyard that was asked counts as waiting
        request[2][0x34/4]=2;CHECK(gets(0));request[2][0x34/4]=1;        // other player
        request[2][0x48/4]=9;CHECK(gets(0));request[2][0x48/4]=4;        // other good
        job[1][0x48/4]=15;CHECK(gets(0));job[1][0x48/4]=13;              // a building site is not compared with a workyard
        job[0][0x48/4]=15;CHECK(gets(0));job[0][0x48/4]=13;
        replay[11]=3049;CHECK(!gets(0));replay[11]=3050;CHECK(gets(0));  // patience: 3000 turns
        replay[11]=100;neo_fifo_priority=address(priority);neo_fifo_last_turn=100;neo_fifo_enabled=true;neo_fifo_fresh=true;
        // A mark set by hand decides first, also when it was set for the whole job.
        auto mark=[&](uint32_t* task,neo_fifo::Intent intent){neo_fifo_marks[task[2]&65535u]={task[2],task[0x2c/4],address(task),intent};};
        mark(request[0],neo_fifo::Intent::Prefer);CHECK(gets(0));CHECK(!gets(2));
        mark(request[0],neo_fifo::Intent::Ordinary);mark(job[0],neo_fifo::Intent::Prefer);CHECK(gets(0));CHECK(!gets(2));
        mark(job[0],neo_fifo::Intent::Ordinary);mark(request[2],neo_fifo::Intent::Defer);CHECK(gets(0));
        mark(request[2],neo_fifo::Intent::Ordinary);CHECK(!gets(0));
        // Nothing found stays nothing found, and nothing in the world changes.
        uint32_t before[4][0xdc/4];memcpy(before,request,sizeof(request));
        stock_good=0;CallOwn(request[2],result);CHECK(!result[2] && result[0]==7);
        CHECK(!memcmp(before,request,sizeof(request)));
        // Without NEO, on another thread or in an unknown world the original answer stands.
        neo_fifo_enabled=false;CHECK(gets(0));neo_fifo_enabled=true;
        neo_fifo_fresh=false;CHECK(gets(0));neo_fifo_fresh=true;
        bootstrap_thread=GetCurrentThreadId()+1;CHECK(gets(0));bootstrap_thread=GetCurrentThreadId();
        priority[0]=1;CHECK(gets(0));priority[0]=NativeVA(0x1148328);CHECK(!gets(0));
        CHECK(!neo_fifo_compare_errors);
        request[0][0x38/4]=16;stock_good=4;CallOwn(request[0],result);CHECK(result[2]==4 && neo_fifo_compare_errors==1);
        request[0][0x38/4]=address(job[0]);
    }
    VirtualFree(image,0,MEM_RELEASE);
    std::printf("%s %u NEO scarce-goods checks (%u failures)\n",failures?"FAIL":"PASS",checks,failures);return failures?1:0;
}
