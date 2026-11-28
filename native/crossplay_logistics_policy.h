#pragma once
#include "crossplay_logistics_binding.h"
#include "neo_logistics_state.h"
#include <algorithm>
// Cross-edition metadata ledger and detached ordering policy. No hooks,
// native game writes or implicit activation. Caller serializes every operation
// on the verified simulation owner thread. Allocate this large ledger in stable
// owned heap/static storage, not on a small native callback stack.
// The caller must authenticate the NEO capability/choice/state before Begin or
// Restore, and supply the genuine owned world's next replay turn.
namespace CrossplayLogistics {
using CrossplayLogisticsBinding::World;using CrossplayLogisticsBinding::Request;
struct Comparison {uint32_t decision=2;bool native_before=false;};
struct Ledger {
 World world{};neo_fifo::Mark marks[65536]{};bool enabled=false;uint32_t turn=0;
 bool Same(const World& candidate)const {
  return world.logic && candidate.logic==world.logic && candidate.main==world.main
   && candidate.priority==world.priority && candidate.transfers==world.transfers;
 }
 bool Live(const World& candidate)const {
  World actual{};return Same(candidate) && CrossplayLogisticsBinding::CaptureWorld(actual) && Same(actual);
 }
 void Clear(){world={};memset(marks,0,sizeof(marks));enabled=false;turn=0;}
 bool Begin(const World& candidate,uint32_t next_turn,bool choice) {
  CrossplayLogisticsBinding::ErrorScope error;World actual{};
  if(next_turn>1 || !CrossplayLogisticsBinding::CaptureWorld(actual) || actual.logic!=candidate.logic
   || actual.main!=candidate.main || actual.priority!=candidate.priority || actual.transfers!=candidate.transfers)return false;
  Clear();world=candidate;turn=next_turn;enabled=choice;return true;
 }
 bool Advance(const World& candidate,uint32_t next_turn) {
  CrossplayLogisticsBinding::ErrorScope error;if(!Live(candidate) || next_turn<turn)return false;turn=next_turn;return true;
 }
 bool Mark(uint32_t id,neo_fifo::Intent intent) {
  CrossplayLogisticsBinding::ErrorScope error;uint32_t task=0,birth=0,player=0;
  if(!enabled || !Live(world) || (intent!=neo_fifo::Intent::Prefer && intent!=neo_fifo::Intent::Defer)
   || !id || id==UINT32_MAX || !CrossplayLogisticsBinding::Task(world,id,task) || !CrossplayLogisticsBinding::Word(task+0x2c,birth)
   || !CrossplayLogisticsBinding::Word(task+0x34,player) || (player&255u)>=25 || (static_cast<int32_t>(birth)>=0 && birth>turn))return false;
  marks[id&65535u]={id,birth,task,intent};return true;
 }
private:
 // Only consume a request captured inside this invocation, on the serialized
 // simulation owner thread. Nothing here is retained for the next comparison.
 bool KeyCaptured(const Request& actual,neo_fifo::Key& output)const {
  neo_fifo::Key native_key{neo_fifo::Intent::Prefer,static_cast<int32_t>(actual.priority),static_cast<int32_t>(actual.birth),actual.id,actual.reservation,false,0};
  if(!actual.ordinary_request){output=native_key;return true;}
  auto node=actual.task;auto intent=neo_fifo::Intent::Ordinary;bool complete=false,known_bucket=false;
  for(unsigned depth=0;node && depth<32;++depth) {
   uint32_t id=actual.id,birth=actual.birth,parent=actual.parent_id,parent_pointer=actual.parent_pointer,bucket=actual.bucket;
   bool production=false;
   if(depth){
    std::array<uint32_t,0x3c/4> header{};uint32_t bound=0;
    if(!CrossplayLogisticsBinding::Words(node,header))return false;
    id=header[8/4];birth=header[0x2c/4];parent=header[0x24/4];parent_pointer=header[0x38/4];bucket=header[0x20/4];
    if(!CrossplayLogisticsBinding::Task(world,id,bound) || bound!=node || (header[0x34/4]&255u)!=actual.player || header[0x1c/4]>10 || bucket>10)return false;
    production=header[0]==CrossplayLogisticsBinding::pin.production;
   }
   const auto& mark=marks[id&65535u];if(intent==neo_fifo::Intent::Ordinary && mark.Matches(id,birth,node))intent=mark.intent;
   if(bucket==4 && production)known_bucket=true;
   if(!parent){known_bucket=known_bucket || bucket<8;complete=true;break;}
   uint32_t next=0;if(!CrossplayLogisticsBinding::Task(world,parent,next) || next!=parent_pointer || next==node)return false;
   node=next;
  }
  if(!complete)return false;
  if(!known_bucket){output=native_key;return true;}
  // Group-free NEO: the same public comparator as History. Equal birth turns
  // remain equivalent so the native stable sort retains arrival order.
  output={intent,static_cast<int32_t>(actual.priority),static_cast<int32_t>(actual.birth),actual.id,actual.reservation,false,0};return true;
 }
 uint32_t CompareCaptured(const Request& left,const Request& right,bool consumer_sort)const {
  neo_fifo::Key a{},b{};
  if(!KeyCaptured(left,a) || !KeyCaptured(right,b))return 2;
  if(consumer_sort){
   std::array<uint32_t,2> consumer_a{},consumer_b{};
   if(!CrossplayLogisticsBinding::Words(left.record+0xc,consumer_a) || !CrossplayLogisticsBinding::Words(right.record+0xc,consumer_b))return 2;
   return neo_fifo::BeforeConsumer(a,b,neo_fifo::Consumer(consumer_a[0],consumer_a[1]),neo_fifo::Consumer(consumer_b[0],consumer_b[1]))?1u:0u;
  }
  return neo_fifo::Before(a,b)?1u:0u;
 }
public:
 bool Key(const Request& request,neo_fifo::Key& output)const {
  CrossplayLogisticsBinding::ErrorScope error;Request actual{};
  if(!CrossplayLogisticsBinding::CaptureRequest(world,request.reservation,actual)
   || actual.record!=request.record || actual.task!=request.task || actual.id!=request.id)return false;
  return KeyCaptured(actual,output);
 }
 uint32_t Compare(const World& candidate,const Request& left,const Request& right,bool consumer_sort=false)const {
  CrossplayLogisticsBinding::ErrorScope error;Request a{},b{};
  if(!enabled || !Live(candidate)
   || !CrossplayLogisticsBinding::CaptureRequest(world,left.reservation,a) || a.record!=left.record || a.task!=left.task || a.id!=left.id
   || !CrossplayLogisticsBinding::CaptureRequest(world,right.reservation,b) || b.record!=right.record || b.task!=right.task || b.id!=right.id)return 2;
  return CompareCaptured(a,b,consumer_sort);
 }
 Comparison CompareRecords(const World& candidate,uint32_t left,uint32_t right,bool consumer_sort=false)const {
  CrossplayLogisticsBinding::ErrorScope error;Request a{},b{};
  if(!enabled || !Live(candidate) || !CrossplayLogisticsBinding::CaptureRecord(world,left,a)
   || !CrossplayLogisticsBinding::CaptureRecord(world,right,b))return {};
  return {CompareCaptured(a,b,consumer_sort),static_cast<int32_t>(a.priority)<static_cast<int32_t>(b.priority)};
 }
 bool Snapshot(const World& candidate,uint32_t next_turn,neo_logistics::SavedState& output)const {
  CrossplayLogisticsBinding::ErrorScope error;if(!Live(candidate) || next_turn!=turn)return false;
  neo_logistics::SavedState saved{};saved.enabled=enabled;saved.turn=turn;
  if(enabled)for(const auto& mark:marks) {
   uint32_t task=0,birth=0;if(!mark.id || mark.intent==neo_fifo::Intent::Ordinary)continue;
   if(CrossplayLogisticsBinding::Task(world,mark.id,task) && CrossplayLogisticsBinding::Word(task+0x2c,birth) && mark.Matches(mark.id,birth,task))
    saved.marks.push_back({mark.id,static_cast<int32_t>(birth),mark.intent});
  }
  std::sort(saved.marks.begin(),saved.marks.end(),[](const auto& a,const auto& b){return a.id<b.id;});
  if(neo_logistics::Encode(saved).empty())return false;output=std::move(saved);return true;
 }
 bool Restore(const World& candidate,uint32_t next_turn,const std::string& payload) {
  CrossplayLogisticsBinding::ErrorScope error;World actual{};neo_logistics::SavedState saved{};
  if(!CrossplayLogisticsBinding::CaptureWorld(actual) || actual.logic!=candidate.logic || actual.main!=candidate.main
   || actual.priority!=candidate.priority || actual.transfers!=candidate.transfers || !neo_logistics::Decode(payload,saved)
   || (saved.enabled && saved.turn!=next_turn))return false;
  std::vector<neo_fifo::Mark> bound;
  for(const auto& mark:saved.marks) {
   uint32_t task=0,birth=0,player=0;
   if(!CrossplayLogisticsBinding::Task(candidate,mark.id,task) || !CrossplayLogisticsBinding::Word(task+0x2c,birth) || static_cast<int32_t>(birth)!=mark.created
    || !CrossplayLogisticsBinding::Word(task+0x34,player) || (player&255u)>=25)return false;
   bound.push_back({mark.id,birth,task,mark.intent});
  }
  // Decode and bind the entire payload before replacing any live ledger state.
  Clear();world=candidate;turn=next_turn;enabled=saved.enabled;
  for(const auto& mark:bound)marks[mark.id&65535u]=mark;return true;
 }
};
}
