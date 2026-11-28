#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
namespace {
unsigned queries=0,checks=0;
SIZE_T WINAPI CountedVirtualQuery(LPCVOID at,PMEMORY_BASIC_INFORMATION info,SIZE_T size){++queries;return ::VirtualQuery(at,info,size);}
}
#define VirtualQuery CountedVirtualQuery
#include "crossplay_logistics_policy.h"
#undef VirtualQuery
namespace {
uint32_t logic[0x200/4]{},main_object[3]{},priority[0x1660/4]{},transfers[0x1b0/4]{};
uint32_t task[0x100/4]{},record[3]{},tasks[2]{},records[2]{};
uintptr_t root=0;
CrossplayLogistics::Ledger ledger{};
#define REQUIRE(value) do{++checks;if(!(value)){std::printf("FAIL line %u check %u\n",__LINE__,checks);return 1;}}while(0)
void Set(uint32_t* object,unsigned offset,uintptr_t value){object[offset/4]=static_cast<uint32_t>(value);}
}
int main(){
 using namespace CrossplayLogisticsBinding;
 for(unsigned value=1;value<=3;++value){
  pin=Pin(static_cast<Crossplay::Edition>(value));root=reinterpret_cast<uintptr_t>(logic);pin.global=reinterpret_cast<uintptr_t>(&root);
  logic[0]=pin.logic;Set(logic,0x14c,reinterpret_cast<uintptr_t>(main_object));main_object[0]=pin.main;
  main_object[1]=reinterpret_cast<uintptr_t>(priority);main_object[2]=reinterpret_cast<uintptr_t>(transfers);priority[0]=pin.priority;
  Set(priority,pin.task_registry,reinterpret_cast<uintptr_t>(tasks));Set(priority,pin.task_registry+4,reinterpret_cast<uintptr_t>(tasks+2));
  Set(transfers,pin.record_registry,reinterpret_cast<uintptr_t>(records));Set(transfers,pin.record_registry+4,reinterpret_cast<uintptr_t>(records+2));
  if(pin.wrapper)Set(transfers,pin.wrapper,reinterpret_cast<uintptr_t>(transfers)+pin.wrapper_value);
  tasks[0]=65536;tasks[1]=reinterpret_cast<uintptr_t>(task);records[0]=196608;records[1]=reinterpret_cast<uintptr_t>(record);
  record[0]=196608;record[2]=65536;task[0]=pin.request;task[2]=65536;Set(task,0x14,17);Set(task,0x2c,100);Set(task,0x34,2);
  Set(task,0x1c,9);Set(task,0x20,4);Set(task,0x24,0);Set(task,0x38,0);if(pin.inverse)Set(task,pin.inverse,196608);
  World world{};Request result{};queries=0;REQUIRE(CaptureWorld(world));REQUIRE(queries<=5);
  queries=0;SetLastError(0xabcdef12);REQUIRE(CaptureRequest(world,196608,result));REQUIRE(GetLastError()==0xabcdef12);
  REQUIRE(queries<=(pin.inverse?7u:6u));REQUIRE(result.id==65536 && result.reservation==196608 && result.priority==17 && result.birth==100);
  REQUIRE(result.player==2 && result.group==9 && result.bucket==4 && result.ordinary_request);
  REQUIRE(ledger.Begin(world,0,true));queries=0;SetLastError(0xabcdef12);
  const auto comparison=ledger.CompareRecords(world,reinterpret_cast<uint32_t>(record),reinterpret_cast<uint32_t>(record));
  REQUIRE(comparison.decision==0 && !comparison.native_before && GetLastError()==0xabcdef12);
  REQUIRE(queries<=(pin.inverse?21u:18u));
  neo_fifo::Key key{};REQUIRE(ledger.Key(result,key) && key.created==100);
  task[0x2c/4]=101;REQUIRE(ledger.Key(result,key) && key.created==101);task[0x2c/4]=100;
  tasks[0]^=65536;REQUIRE(!CaptureRequest(world,196608,result));tasks[0]^=65536;
  record[0]^=65536;REQUIRE(!CaptureRequest(world,196608,result));record[0]^=65536;
  task[2]^=65536;REQUIRE(!CaptureRequest(world,196608,result));task[2]^=65536;
  const auto saved=priority[0];priority[0]^=4;REQUIRE(!CaptureWorld(world));priority[0]=saved;
 }
 SYSTEM_INFO info{};GetSystemInfo(&info);const auto page=static_cast<size_t>(info.dwPageSize);
 auto* allocation=static_cast<unsigned char*>(VirtualAlloc(nullptr,page*2,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));REQUIRE(allocation!=nullptr);
 auto* crossing=allocation+page-4;uint32_t values[2]={123,456};memcpy(crossing,values,sizeof(values));std::array<uint32_t,2> captured{};
 REQUIRE(Words(reinterpret_cast<uintptr_t>(crossing),captured) && captured[0]==123 && captured[1]==456);
 DWORD old=0;REQUIRE(VirtualProtect(allocation+page,page,PAGE_NOACCESS,&old));
 REQUIRE(!Words(reinterpret_cast<uintptr_t>(crossing),captured));
 REQUIRE(VirtualProtect(allocation+page,page,PAGE_READONLY,&old));
 REQUIRE(Words(reinterpret_cast<uintptr_t>(crossing),captured));
 REQUIRE(!Words(0,captured));REQUIRE(!Words(UINT32_MAX-3,captured));
 REQUIRE(VirtualFree(allocation,0,MEM_RELEASE));
 std::printf("PASS %u bounded logistics header checks: live page protection, full registry identities/types, LastError and per-capture query budgets. Synthetic only.\n",checks);
 return 0;
}
