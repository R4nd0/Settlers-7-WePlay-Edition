#include "turn_cost.h"
#include <cstdio>
#include <list>
#include <memory>
#include <random>
#include <vector>
// The replaced calculations against made-up worlds. Against the originals they were compared in running games
// (docs/CORE-PERFORMANCE.md); here: shortest ways, the same list, places in the order of the map.
namespace {
int failures=0;void Check(bool ok,const char* what){if(!ok){++failures;printf("FAIL %s\n",what);}}
void __fastcall Append(GridSearch::Fields* f,void*,const uint32_t* v){*f->end++=*v;}
void Ways(){
 using namespace GridSearch;std::mt19937 random(7);constexpr int N=24;static uint8_t closed[256]{};
 for(int round=0;round<200;++round){
  std::vector<Square> squares(N*N);std::vector<Square*> fields(N*N);std::vector<Link> links;links.reserve(N*N*8);std::vector<uint16_t> stamps(N*N);
  for(int i=0;i<N*N;++i){squares[i]={0,i%N,i/N,1,1,random()%4==0?0x400000u:random()%3==0?0x80u:0u,nullptr,0,0,0};fields[i]=&squares[i];}
  for(int y=0;y<N;++y)for(int x=0;x<N;++x)for(int d=8;d>=0;--d){const int u=x+d%3-1,v=y+d/3-1;if(d==4||u<0||v<0||u>=N||v>=N)continue;
   links.push_back({&squares[v*N+u],squares[y*N+x].links});squares[y*N+x].links=&links.back();}
  Grid grid{{},N,N,0,fields.data()};auto search=std::make_unique<Search>();search->grid=&grid;search->stamps=stamps.data();search->stamp=round%2?0xffff:3;search->start_kind=0;
  at={1,2,3,reinterpret_cast<uintptr_t>(&Append),closed};
  Position goal{random()%N*100+50.0f,random()%N*100+50.0f},start{random()%N*100+50.0f,random()%N*100+50.0f};
  const Positions goals{&goal,&goal+1,&goal+1};uint32_t out[N*N+8];Fields way{out,out,out+N*N+8};uint32_t total=0;
  const int32_t found=Find(search.get(),nullptr,&goals,&start,&way,&total,0x7fffffff,reinterpret_cast<Blocked>(1),reinterpret_cast<Measure>(3),reinterpret_cast<Measure>(2));
  // Plain relaxation until nothing changes.
  const int g=int(goal.y/100)*N+int(goal.x/100),s=int(start.y/100)*N+int(start.x/100);std::vector<uint32_t> cost(N*N,~0u);
  const bool open=!Ai::Closed(nullptr,1,0,squares[g].kind) && !Ai::Closed(nullptr,1,0,squares[s].kind);
  if(open){cost[g]=0;for(bool more=true;more;){more=false;for(int i=0;i<N*N;++i)if(cost[i]!=~0u)for(Link* l=squares[i].links;l;l=l->next){
   Square* q=l->square;const int k=q->y*N+q->x;if(Ai::Closed(nullptr,1,0,q->kind))continue;
   const uint32_t c=cost[i]+Ai::Cost(nullptr,squares[i].x,squares[i].y,q->x,q->y,squares[i].kind,q->kind);if(c<cost[k]){cost[k]=c;more=true;}}}}
  if(g==s){Check(found==(open?0:-1),"start on the goal");continue;}
  Check((found==0)==(cost[s]!=~0u),"way found");if(found==0){Check(total==cost[s],"shortest way");Check(out[0]==uint32_t(s) && way.end[-1]==uint32_t(g),"ends of the way");}
 }
}
void Lists(){
 using namespace RecentList;std::mt19937 random(5);std::list<uintptr_t> plain;Node head{&head,&head,0};List list{&head,0};
 release=reinterpret_cast<uintptr_t>(static_cast<void(__cdecl*)(void*)>([](void* n){delete static_cast<Node*>(n);}));
 for(uintptr_t i=1;i<20000;++i){
  if(random()%3){auto* n=new Node{&head,head.previous,i};head.previous->next=n;head.previous=n;++list.size;plain.push_back(i);}
  else{const uintptr_t v=random()%i+1;Remove(&list,nullptr,&v);plain.remove(v);}
 }
 Check(list.size==plain.size(),"size of the list");const Node* n=head.next;for(uintptr_t v:plain){Check(n->value==v,"order of the list");n=n->next;}
}
void Far(){
 alignas(4) unsigned char task[0x40]{};const auto best=[&](float v){memcpy(task+0x34,&v,4);return reinterpret_cast<uintptr_t>(task);};
 const float points[4]{100,100,400,500};  // 500 apart
 Check(!TurnCost::TooFar(best(3.4028235e38f),points),"no way known yet");Check(!TurnCost::TooFar(best(500),points),"same length");
 Check(!TurnCost::TooFar(best(499),points),"inside the margin");Check(TurnCost::TooFar(best(497),points),"too far");
}
}
int main(){
 Ways();Lists();Far();
 Check(!TurnCost::Install(1,0x500000) && !TurnCost::Install(4,0x400000) && !TurnCost::Install(2,0x500000),"unknown edition");
 if(!failures)puts("turn_cost_tests passed");return failures!=0;
}
