#pragma once
#include "crossplay_load_progress_codec.h"
#include <array>
// Read-only cross-edition logistics binding. No hooks or native calls.
// Caller must bind the exact supported executable, its authenticated owned world
// and the simulation owner thread. CaptureWorld alone grants no session rights.
// See docs/GOLD-HISTORY-NEO-BINDING.md for actual qualification and limits.
namespace CrossplayLogisticsBinding {
using namespace CrossplayNativeCodec;
static_assert(sizeof(void*)==4,"Cross-edition logistics binding requires x86");
struct Profile {uintptr_t global=0;uint32_t logic=0,main=0,priority=0,request=0,production=0,task_registry=0,record_registry=0,inverse=0,wrapper=0,wrapper_value=0;uintptr_t compare=0;};
inline Profile pin{};
struct ErrorScope {DWORD value=GetLastError();~ErrorScope(){SetLastError(value);}};
struct World {uint32_t logic=0,main=0,priority=0,transfers=0;};
struct Request {uint32_t record=0,reservation=0,task=0,id=0,birth=0,priority=0,player=0,group=0,bucket=0,parent_id=0,parent_pointer=0;bool ordinary_request=false;};
inline bool Word(uintptr_t at,uint32_t& value) {
 if(at<0x10000 || at>UINT32_MAX-3 || !Detail::Readable(reinterpret_cast<const void*>(at),4))return false;
 memcpy(&value,reinterpret_cast<const void*>(at),4);return true;
}
template<size_t Count> inline bool Words(uintptr_t at,std::array<uint32_t,Count>& values) {
 static_assert(Count && Count<=128,"Only bounded native headers may be captured");
 constexpr size_t bytes=Count*sizeof(uint32_t);
 if(at<0x10000 || at>UINT32_MAX-(bytes-1))return false;
 if(Detail::Readable(reinterpret_cast<const void*>(at),bytes)){
  memcpy(values.data(),reinterpret_cast<const void*>(at),bytes);return true;
 }
 // Readable deliberately bounds one VirtualQuery region. A valid native
 // header may straddle two readable regions with different protections.
 std::array<uint32_t,Count> split{};
 for(size_t i=0;i<Count;++i)if(!Word(at+i*sizeof(uint32_t),split[i]))return false;
 values=split;return true;
}
inline bool Registry(uintptr_t begin_at,uintptr_t end_at,uint32_t id,uint32_t& object) {
 uint32_t begin=0,end=0;object=0;
 if(end_at==begin_at+4){std::array<uint32_t,2> range{};if(!Words(begin_at,range))return false;begin=range[0];end=range[1];}
 else if(!Word(begin_at,begin) || !Word(end_at,end))return false;
 if(begin<0x10000 || begin>end || (end-begin)%8 || (end-begin)/8>65536 || (id&65535u)>=(end-begin)/8)return false;
 std::array<uint32_t,2> entry{};
 if(!Words(begin+(id&65535u)*8,entry) || entry[0]!=id || !entry[1])return false;
 object=entry[1];return true;
}
inline bool CaptureWorld(World& output) {
 ErrorScope error;World row{};uint32_t table=0,wrapper=0;
 std::array<uint32_t,0x150/4> logic{};std::array<uint32_t,3> main{};
 if(!Word(pin.global,row.logic) || !Words(row.logic,logic) || logic[0]!=pin.logic)return false;
 row.main=logic[0x14c/4];if(!Words(row.main,main) || main[0]!=pin.main)return false;
 row.priority=main[1];row.transfers=main[2];
 if(!Word(row.priority,table) || table!=pin.priority
  || (pin.wrapper && (!Word(row.transfers+pin.wrapper,wrapper) || wrapper!=row.transfers+pin.wrapper_value)))return false;
 output=row;return true;
}
inline bool Task(const World& world,uint32_t id,uint32_t& output) {
 uint32_t task=0,identity=0;
 if(!Registry(world.priority+pin.task_registry,world.priority+pin.task_registry+4,id,task) || !Word(task+8,identity) || identity!=id)return false;
 output=task;return true;
}
inline bool CaptureRequest(const World& world,uint32_t reservation,Request& output) {
 ErrorScope error;Request row{};row.reservation=reservation;uint32_t bound=0;
 std::array<uint32_t,3> record{};std::array<uint32_t,0x3c/4> task{};
 if(!Registry(world.transfers+pin.record_registry,world.transfers+pin.record_registry+4,reservation,row.record)
  || !Words(row.record,record) || record[0]!=reservation)return false;
 row.id=record[2];
 if(!Registry(world.priority+pin.task_registry,world.priority+pin.task_registry+4,row.id,row.task)
  || !Words(row.task,task) || task[2]!=row.id || (task[0]!=pin.request && task[0]!=pin.production)
  || (task[0]==pin.request && pin.inverse && (!Word(row.task+pin.inverse,bound) || bound!=reservation)))return false;
 row.priority=task[0x14/4];row.birth=task[0x2c/4];row.group=task[0x1c/4];row.bucket=task[0x20/4];
 row.parent_id=task[0x24/4];row.parent_pointer=task[0x38/4];
 row.ordinary_request=task[0]==pin.request;row.player=task[0x34/4]&255u;if(row.player>=25 || row.group>10 || row.bucket>10)return false;
 output=row;return true;
}
inline bool CaptureRecord(const World& world,uint32_t record,Request& out) {
 uint32_t id=0;return Word(record,id) && CaptureRequest(world,id,out) && out.record==record;
}
}
namespace CrossplayLogisticsBinding {
inline Profile Pin(Crossplay::Edition edition){
 if(edition==Crossplay::Edition::Gold)return {0x10f8354,0xf317e0,0xf4bb0c,0xf4beb4,0xf4c684,0xf4c74c,0x164c,0x19c,0x70,0x1a8,0x194,0x0};
 if(edition==Crossplay::Edition::UbisoftHistory)return {0x13a5220,0x1141534,0x1147f40,0x1148328,0x1148a68,0x1148b6c,0x1134,0x148,0x0,0x0,0x0,0x78f380};
 if(edition==Crossplay::Edition::SteamHistory)return {0x13a2314,0x113fa54,0x11464d0,0x1146850,0x1146f90,0x1147094,0x1134,0x148,0x0,0x0,0x0,0x78f150};
 return {};
}
}

#include "crossplay_logistics_guards.h"
