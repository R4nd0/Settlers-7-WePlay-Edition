#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "crossplay_diag.h"
#include "crossplay_room_clock.h"
#include <winsock2.h>
#include <windows.h>
#include <intrin.h>
#pragma comment(lib,"user32.lib")
#include "crossplay_production_runtime.h"
#include "crossplay_production_observer.h"
#include "crossplay_admission.h"
#include "crossplay_connection.h"
#include "crossplay_history_role.h"
#include "crossplay_history_claim.h"
#include "crossplay_load_progress_codec.h"
#include "crossplay_bootstrap.h"
#include "crossplay_session_config_codec.h"
#include "crossplay_gold_host_choices.h"
#include "crossplay_configuration_observer.h"
#include "crossplay_configuration_native.h"
#ifdef S7_CROSSPLAY_ROOM_LOBBY
#include "crossplay_room_configuration_frame.h"
#include "crossplay_room_teams.h"
#include "crossplay_room_options.h"
#include "crossplay_room_ai.h"
#include "crossplay_room_editions.h"
#include "crossplay_room_closed_seat.h"
#include "crossplay_room_root_flag.h"
#include "crossplay_history_start_hold.h"
#include "crossplay_gold_sdk_ready_hold.h"
#endif
#include "crossplay_configuration_readiness.h"
#include "crossplay_history_choices.h"
#include "crossplay_outgoing_observer.h"
#include "crossplay_ready_codec.h"
#include "crossplay_logistics_intent.h"
#include "crossplay_logistics_scarce.h"
#include "crossplay_neo_selection.h"
#include "crossplay_gold_start_hold.h"
#include "crossplay_closed_preparation.h"
#include "crossplay_neutral_setup_codec.h"
#include "crossplay_setup_root_reader.h"
#include "crossplay_setup_root_stream.h"
#include "crossplay_shared_engine_mode.h"
#include "crossplay_fresh_start_barrier.h"
#include "crossplay_turn_batch_codec.h"
#include "crossplay_desync_turn_codec.h"
#include "crossplay_leave_turn_codec.h"
#include "crossplay_gold_building_math.h"
#include "crossplay_gold_workshop_angles.h"
#include "crossplay_gold_combat_rounding.h"
#include "crossplay_gold_walk_rounding.h"
#include "crossplay_gold_action_point_rounding.h"
#include "crossplay_gold_resource_math.h"
#include "crossplay_road_command_codec.h"
#include "crossplay_priority_command_codec.h"
#include "crossplay_logic_command_codec.h"
#include "crossplay_world_event_queue.h"
#include "crossplay_gold_animal_path_points.h"
#include "crossplay_ai_playing_row.h"
#include "crossplay_neo_snapshot.h"
#include "crossplay_gold_movement_wrapper.h"
#include "crossplay_selected_saved_source.h"
#include "crossplay_resume_request_codec.h"
#include "crossplay_resume_info_codec.h"
#include "crossplay_resume_credit.h"
#include "crossplay_resume_admission.h"
#include "crossplay_gold_resume_postload.h"
#include "crossplay_room_hooks.h"
#include "crossplay_saved_ready_codec.h"
#include <bcrypt.h>
#include <deque>
namespace CrossplayProduction {
namespace {
struct Runtime;
Runtime* current=nullptr;
void CaptureLocal(void* session,const unsigned char* event);
void CaptureConfiguration(void* cache,const unsigned char* event);
void CaptureOutgoing(void* manager,const void* event,uint32_t mode,uint32_t target);
void __stdcall CaptureGoldLocal(void* manager,const void* event,uint32_t mode);
bool __stdcall CaptureGoldStart(void* manager,const void* event);
#ifdef S7_CROSSPLAY_ROOM_LOBBY
bool __stdcall CaptureRoomGoldStart(void* manager,const void* event);
bool __stdcall CaptureRoomGoldSdkReady(void* manager,const void* event);
#endif
bool NeoWorldReady();
bool WorldMathReady();
void CALLBACK Tick(HWND,UINT,UINT_PTR,DWORD);
struct ErrorScope {DWORD value=GetLastError();~ErrorScope(){SetLastError(value);}};
constexpr UINT TickEvery=20;
unsigned long long TickClock(){  // milliseconds
    LARGE_INTEGER now{},rate{};
    return QueryPerformanceCounter(&now) && QueryPerformanceFrequency(&rate) && rate.QuadPart?
        static_cast<unsigned long long>(now.QuadPart/(rate.QuadPart/1000)):0;
}
// The first failure of a launch goes into the copy's LocalData/native-status.txt, which the support package carries
// (room drops in the field, 2026-12-21: the failing line was only readable through the lab's room-diag command).
// Only the shipped adapters write: History's Base/Bin/uplay_r1_loader.dll and Gold's Launcher/weplay_gold_startup.dll.
// Test fixtures and every other host of this code match neither path and write nothing.
void ReportFailureLine(const char* line){
    ErrorScope error;
    HMODULE module=nullptr;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&ReportFailureLine),&module))return;
    wchar_t path[MAX_PATH]{};
    const DWORD length=GetModuleFileNameW(module,path,MAX_PATH);
    if(!length || length>=MAX_PATH)return;
    const std::wstring file(path,length);
    std::wstring root;
    for(const wchar_t* suffix:{L"\\Base\\Bin\\uplay_r1_loader.dll",L"\\Launcher\\weplay_gold_startup.dll"}){
        const size_t size=wcslen(suffix);
        if(file.size()>size && !_wcsicmp(file.c_str()+file.size()-size,suffix)){root=file.substr(0,file.size()-size);break;}
    }
    if(root.empty())return;
    const HANDLE output=CreateFileW((root+L"\\LocalData\\native-status.txt").c_str(),FILE_APPEND_DATA,FILE_SHARE_READ,nullptr,
        OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(output==INVALID_HANDLE_VALUE)return;
    BY_HANDLE_FILE_INFORMATION info{};
    if(GetFileInformationByHandle(output,&info) && !info.nFileSizeHigh && info.nFileSizeLow<65536
        && !(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))){
        DWORD written=0;
        WriteFile(output,line,static_cast<DWORD>(strlen(line)),&written,nullptr);
        WriteFile(output,"\r\n",2,&written,nullptr);
    }
    CloseHandle(output);
}
bool RoundTrip(Crossplay::Edition edition,const void* event){
    using namespace CrossplayNativeCodec::Detail;
    const auto p=Pin(edition);if(!Methods(p))return false;
    std::vector<unsigned char> wire;
    if(!Encode(p,event,wire))return false;
    OwnedStream stream(p);if(!stream.initialized)return false;
    stream.value.bytes=wire.data();stream.value.capacity=stream.value.length=static_cast<uint32_t>(wire.size());stream.value.external=1;
    Visitor reader{p.reader_vt,1,&stream.value,0};constexpr char name[]="WePlayEvent";
    void* decoded=p.gold?GoldRead(p.read,&reader,name):reinterpret_cast<void* (__thiscall*)(void*,const char*,uint32_t)>(p.read)(&reader,name,0);
    if(!decoded || !Readable(decoded,0x10) || *static_cast<uintptr_t*>(decoded)!=p.event_vt)return false;
    std::vector<unsigned char> repeated;
    const bool okay=stream.value.position==wire.size() && Encode(p,decoded,repeated) && repeated==wire;
    reinterpret_cast<void (__thiscall*)(void*,uint32_t)>(*reinterpret_cast<const uintptr_t*>(p.event_vt))(decoded,1);
    return okay;
}
struct Runtime {
    Launch launch; // a room host's map and capacity are filled in when its roster arrives (ResolveRoomMap)
    const DWORD owner=GetCurrentThreadId();
    Phase phase=Phase::Dormant;
    Crossplay::Channel channel;
    CrossplayNative::ParticipantEvent original;
    CrossplayNative::LobbyAdmission admission;
    CrossplayNative::HistoryGuestClaim guest_claim;
    CrossplayNative::Participant captured_player;
    std::vector<CrossplayNative::Participant> stale_members; // Gold: rows of an earlier match, removed before this room starts
    ULONGLONG stale_since=0;
    CrossplayCastleSetup::Value captured_castle;
    uintptr_t session=0,gate=0;
    uint32_t extra=0;
    bool backend_projected=false,native_bound=false,gate_installed=false,lobby_captured=false;
    bool bootstrap_sent=false,bootstrap_received=false;
    CrossplayBootstrap::Context bootstrap;
    bool configuration_observer_installed=false,configuration_sent=false,configuration_enqueued=false,configuration_applied=false;
    ULONGLONG configuration_started=0;
    CrossplayConfigurationReceipt::Interval configuration_interval;
    CrossplayConfigurationReceipt::Receipt configuration_receipt;
    bool configuration_readiness_queued=false;
    CrossplayNativeCodec::PendingHistoryReadyState configuration_readiness;
    bool outgoing_installed=false;
    std::deque<std::vector<unsigned char>> ready_requests;
    std::deque<CrossplayReadyState::Snapshot> ready_states;
    CrossplayNativeCodec::PendingReadyToggle ready_pending;
    CrossplayNativeCodec::PendingHistoryReadyState ready_projection;
    uint32_t ready_sent=0,ready_received=0;
    bool guest_ready_observed=false;
    ULONGLONG ready_started=0,projection_started=0;
    bool neo_installed=false,neo_staged=false,neo_choice=false,neo_dirty=false;
    CrossplayNeoSelection::Value neo_selection;
    std::deque<std::vector<unsigned char>> neo_selections;
    ULONGLONG neo_selection_started=0;
    // Full world agreement and original queue ownership are separate from the
    // fresh selection frame. The native world controller binds this agreement
    // separately and records only its actual original start delivery.
    CrossplayNeo::Agreement neo_world_agreement;
    bool neo_world_queued=false;
    uintptr_t neo_world_session=0;
    UINT_PTR timer=0;
    bool lobby_end_notice=false,room_end_notice=false;
    // The end of a room is told in the game's own lobby (a line of text, no Windows dialog): the menu script reads
    // this kind with "room-end" for as long as the failed runtime exists (late-bound: until the player left the room).
    const char* end_notice="";
    // A world start cleared the Gold engine flag; leaving a late-bound room puts it back (LateUnbindRoom).
    bool engine_mode_cleared=false;
    bool PrepareEngineMode(){
        bool changed=false;
        const bool prepared=SharedEngineMode::Prepare(launch.channel.edition,owner,changed);
        engine_mode_cleared=engine_mode_cleared || changed;
        return prepared;
    }
    explicit Runtime(const Launch& input):launch(input){}
    bool Fail(unsigned line=__builtin_LINE()){
        if(!CrossplayDiag::fail_line){
            CrossplayDiag::fail_line=line;CrossplayDiag::failed_at=CrossplayDiag::last;
            ReportFailure();
        }
        if(phase==Phase::Connecting || phase==Phase::Admitting)lobby_end_notice=true;
#ifdef S7_CROSSPLAY_ROOM_WORLD
        // A room that fails after the roster but before the world starts leaves the game in a lobby whose
        // network hooks are gone: the lobby says so and keeps START and Ready disabled (room-end).
        else if(launch.IsRoom() && phase==Phase::RosterBound && !room_world_arming && !room_world_queued && !room_world_running)
            lobby_end_notice=room_end_notice=true;
#endif
        phase=Phase::Failed;channel.Close();original.Reset();return false;
    }
    void ReportFailure()const{
        unsigned flags=launch.host?CrossplayDiag::Host:0u,receipts=0;
        unsigned long long age=0;
#ifdef S7_CROSSPLAY_ROOM_LOBBY
        if(!room_offer.empty())flags|=CrossplayDiag::Offer;
        if(room_consumer_seen)flags|=CrossplayDiag::ConsumerSeen;
        if(room_guest_receipt_sent)flags|=CrossplayDiag::ReceiptSent;
        if(room_configuration_complete)flags|=CrossplayDiag::ConfigurationComplete;
        if(room_configuration_interval.cache)flags|=CrossplayDiag::CacheCaptured;
        if(room_primed)flags|=CrossplayDiag::Primed;
        receipts=room_receipts;
        if(room_configuration_started)age=GetTickCount64()-room_configuration_started;
#endif
        char text[128]{};
        if(CrossplayDiag::FailureLine(text,sizeof(text),static_cast<unsigned>(phase),flags,receipts,age))ReportFailureLine(text);
        if(!launch.host && CrossplayDiag::WaitLine(text,sizeof(text)))ReportFailureLine(text);
        if(CrossplayDiag::ticks.slow && CrossplayDiag::TickLine(text,sizeof(text)))ReportFailureLine(text);
        CrossplayDiag::ticks={};
    }
    bool Owned()const{return owner==GetCurrentThreadId() && CurrentLaunch() && CurrentLaunch()->mixed;}
#include "crossplay_production_start_setup.inc"
#include "crossplay_production_ai_setup.inc"
#include "crossplay_production_setup_root.inc"
#include "crossplay_production_world.inc"
#include "crossplay_production_resume.inc"
#ifdef S7_CROSSPLAY_ROOM_LOBBY
#include "crossplay_production_room_lobby.inc"
#endif
    void Capture(void* source,const unsigned char* event){
        if(!Owned() || lobby_captured || !stale_members.empty() || phase==Phase::Closed || phase==Phase::Failed)return;
        CrossplayNative::LobbySnapshot lobby;CrossplayCastleSetup::Value castle;
        const bool gold=launch.channel.edition==Crossplay::Edition::Gold;
        CrossplayDiag::session=99;
        std::vector<CrossplayNative::Participant> stale;
        const unsigned refused=!native_bound?90u
            :!(gold?original.CaptureOwnLobby(*reinterpret_cast<const uint32_t*>(event+0x14),lobby,stale):original.CaptureLobby(lobby))?CrossplayDiag::session
            :lobby.instance!=reinterpret_cast<uintptr_t>(source)?91u:lobby.members.size()!=1?100u+static_cast<unsigned>(lobby.members.size())
            :!lobby.host?92u:lobby.local_slot!=1?200u+lobby.local_slot:lobby.members[0].status!=2?93u:!lobby.members[0].player.local?94u
            :!original.CaptureCastleSetup(event+0x44,castle)?CrossplayDiag::session:0u;
        if(refused){
            if(refused==9)for(const auto* row:{&CrossplayDiag::roster_first,&CrossplayDiag::roster_second}){
                char text[128]{};if(CrossplayDiag::RosterLine(text,sizeof(text),*row))ReportFailureLine(text);
            }
            CrossplayDiag::Mark(CrossplayDiag::CaptureFile+refused);Fail();return;
        }
        session=lobby.instance;extra=*reinterpret_cast<const uint32_t*>(event+(gold?0x94:0x8c));
        if(!original.ConstructConfirmedSetup(lobby.members[0].player,castle,extra) || !RoundTrip(launch.channel.edition,event)){
            Fail();return;
        }
        captured_player=lobby.members[0].player;captured_castle=std::move(castle);
        stale_members=std::move(stale);lobby_captured=stale_members.empty();
    }
    // The rows of an earlier match leave through the original "removed" event, outside the dispatcher's callback. The
    // room goes on once the lobby holds this player alone.
    bool PumpStaleMembers(){
        if(stale_members.empty())return true;
        if(!stale_since){
            stale_since=GetTickCount64();
            CrossplayNative::ParticipantEvent removed;
            if(!removed.Bind(launch.channel.edition))return CrossplayDiag::Mark(CrossplayDiag::CaptureFile+95);
            for(const auto& member:stale_members)
                if(!removed.Construct(CrossplayNative::Change::Removed,member) || !removed.EnqueueLocal() || !removed.Reset())
                    return CrossplayDiag::Mark(CrossplayDiag::CaptureFile+96);
            char text[64]{};
            if(std::snprintf(text,sizeof(text),"crossplay-roster-stale-n%u",static_cast<unsigned>(stale_members.size()))>0)ReportFailureLine(text);
            return true;
        }
        CrossplayNative::LobbySnapshot lobby;
        if(original.CaptureLobby(lobby) && lobby.instance==session && lobby.host && lobby.local_slot==1 && lobby.members.size()==1
            && lobby.members[0].player.local && lobby.members[0].player.connection==captured_player.connection){
            stale_members.clear();lobby_captured=true;return true;
        }
        return GetTickCount64()-stale_since<10000 || CrossplayDiag::Mark(CrossplayDiag::CaptureFile+97);
    }
    static bool __fastcall GoldSlot(void* self,void*,uint32_t station,uint32_t* result){
        const DWORD error=GetLastError();auto* runtime=current;
#ifdef S7_CROSSPLAY_ROOM_LOBBY
        if(runtime && runtime->Owned() && runtime->launch.IsRoom() && runtime->gate==reinterpret_cast<uintptr_t>(self)
            && runtime->phase!=Phase::Failed && reinterpret_cast<uintptr_t>(_ReturnAddress())==0xa51d9b
            && runtime->channel.GetState()==Crossplay::State::Connected
            && CrossplayNativeCodec::Detail::Readable(result,4)){
            const auto* room=runtime->channel.GetRoom();
            CrossplayNative::LobbySnapshot lobby;
            if(room && runtime->original.CaptureLobby(lobby) && lobby.instance==runtime->session){
                for(unsigned i=0;i<room->member_count;++i){
                    uint32_t alias=0;
                    if(room->Has(i+1) && i+1!=room->local_slot && CrossplayNative::GoldRoutingAlias(room->members[i].in_local_namespace,alias)
                        && station==alias){
                        const auto position=runtime->room_admission.MapSlot(static_cast<unsigned char>(i+1));
                        if(!position)break;
                        *result=position;SetLastError(error);return true;
                    }
                }
            }
        }
#endif
        if(runtime && runtime->Owned() && runtime->phase!=Phase::Failed && runtime->gate==reinterpret_cast<uintptr_t>(self)
            && runtime->launch.host && reinterpret_cast<uintptr_t>(_ReturnAddress())==0xa51d9b
            && runtime->channel.GetState()==Crossplay::State::Connected){
            const auto* peer=runtime->channel.GetPeer();uint32_t alias=0;
            if(peer)memcpy(&alias,peer->peer_in_local_namespace.data(),4);
            CrossplayNative::LobbySnapshot lobby;
            if(alias && station==alias && CrossplayNativeCodec::Detail::Readable(result,4)
                && runtime->original.CaptureLobby(lobby) && lobby.instance==runtime->session && lobby.host && lobby.local_slot==1){
                *result=2;SetLastError(error);return true;
            }
        }
        SetLastError(error);
        return reinterpret_cast<bool (__thiscall*)(void*,uint32_t,uint32_t*)>(0x98fec0)(self,station,result);
    }
    bool InstallGoldSlot(){
        using CrossplayNativeCodec::Detail::Readable;
        if(launch.channel.edition!=Crossplay::Edition::Gold)return true;
        const auto* main=*reinterpret_cast<const unsigned char* const*>(0x10f83dc);
        if(!Readable(main,0x18) || *reinterpret_cast<const uintptr_t*>(main)!=0xf55600)return false;
        const auto* transport=*reinterpret_cast<const unsigned char* const*>(main+0x10);
        if(!Readable(transport,0x14) || *reinterpret_cast<const uintptr_t*>(transport)!=0xf566cc)return false;
        const auto* head=*reinterpret_cast<const unsigned char* const*>(transport+8);
        if(!Readable(head,12))return false;
        const auto* node=*reinterpret_cast<const unsigned char* const*>(head);
        for(unsigned i=0;node!=head && i<64;++i){
            if(!Readable(node,12))return false;
            auto* plugin=*reinterpret_cast<const unsigned char* const*>(node+8);
            if(!Readable(plugin,4))return false;
            if(*reinterpret_cast<const uint32_t*>(plugin)==0xf4e074){if(gate)return false;gate=reinterpret_cast<uintptr_t>(plugin);}
            node=*reinterpret_cast<const unsigned char* const*>(node);
        }
        if(node!=head || !gate)return false;
        const unsigned char prefix[]={0x55,0x8b,0xec,0x53,0x56,0x8b,0x75,0x0c,0x57,0x8b,0xf9};
        gate_installed=Readable(reinterpret_cast<void*>(0x98fec0),sizeof(prefix)) && !memcmp(reinterpret_cast<void*>(0x98fec0),prefix,sizeof(prefix))
            && SessionObserver::Exchange(0xf4e074+0x34,0x98fec0,reinterpret_cast<uintptr_t>(&GoldSlot));
        return gate_installed;
    }
    bool Bootstrap(){
        const auto* peer=channel.GetPeer();if(!peer)return false;
        if(launch.host && !bootstrap_sent){
            if(!lobby_captured)return true;
            CrossplayNative::LobbySnapshot lobby;
            if(!original.CaptureLobby(lobby) || lobby.instance!=session || !lobby.host || lobby.members.size()!=1)return false;
            CrossplayBootstrap::Context captured;std::vector<unsigned char> frame;
            const auto observed=CrossplayGoldChoices::Capture(original,owner,session,captured_player,captured);
            if(observed==CrossplayGoldChoices::Observation::Pending)return true;
            if(observed!=CrossplayGoldChoices::Observation::Captured)return false;
            // A saved UI handoff can precede the original asynchronous cache
            // consumer. Do not advertise/admit the temporary fresh map as a
            // saved session, or change its kind after peer admission.
            if(!resume_ui_token.empty() && !captured.saved)return true;
            if(!CrossplayBootstrap::Encode(*peer,captured,frame) || !channel.Send(frame))return false;
            bootstrap=std::move(captured);bootstrap_sent=true;
        }
        if(!launch.host && !bootstrap_received){
            std::vector<unsigned char> frame;if(!channel.Receive(frame))return true;
            if(!CrossplayBootstrap::Decode(*peer,frame,bootstrap))return false;
            bootstrap_received=true;
        }
        return true;
    }
    CrossplaySessionConfig::Connections LocalConnections()const{
        return launch.host?CrossplaySessionConfig::Connections{admission.OwnConnection(),admission.PeerLocalConnection()}
            :CrossplaySessionConfig::Connections{admission.PeerLocalConnection(),admission.OwnConnection()};
    }
    static bool Jump(uintptr_t at,unsigned size,uintptr_t target){
        unsigned char code[16];if(size<5 || size>sizeof(code) || !CrossplayGuardedRead::Copy(code,at,size))return false;
        int32_t delta=0;memcpy(&delta,code+1,4);
        if(code[0]!=0xe9 || at+5+delta!=target)return false;
        for(unsigned i=5;i<size;++i)if(code[i]!=0x90)return false;
        return true;
    }
    bool NeoModules()const{
        if(!neo_installed || !CrossplayLogisticsActive::installed || !CrossplayLogisticsIntent::installed
            || CrossplayLogisticsActive::owner!=owner || CrossplayLogisticsIntent::owner!=owner
            || CrossplayLogisticsActive::edition!=launch.channel.edition || CrossplayLogisticsIntent::edition!=launch.channel.edition
            || CrossplayLogisticsActive::ready!=&NeoWorldReady)return false;
        const auto intent=CrossplayLogisticsIntent::Pin(launch.channel.edition);
        const bool gold=launch.channel.edition==Crossplay::Edition::Gold;
        if(CrossplayLogisticsIntent::resume!=intent.entry+intent.prefix)return false;
        const auto expected=CrossplayLogisticsBinding::Pin(launch.channel.edition);
        const auto actual=CrossplayLogisticsBinding::pin;
        if(actual.global!=expected.global || actual.logic!=expected.logic || actual.main!=expected.main
            || actual.priority!=expected.priority || actual.request!=expected.request || actual.production!=expected.production
            || actual.task_registry!=expected.task_registry || actual.record_registry!=expected.record_registry
            || actual.inverse!=expected.inverse || actual.wrapper!=expected.wrapper || actual.wrapper_value!=expected.wrapper_value
            || actual.compare!=expected.compare || !CrossplayLogisticsScarce::Installed(launch.channel.edition,owner))return false;
        if(gold){
            if(GoldLogisticsSort::entry!=0x91ad00 || GoldLogisticsSort::resume!=0x91ad05 || GoldLogisticsSort::caller!=0x93b5f3
                || GoldLogisticsSort::owner!=owner || GoldLogisticsInline::owner!=owner
                || GoldLogisticsSort::ready!=&NeoWorldReady || GoldLogisticsInline::ready!=&NeoWorldReady
                || GoldLogisticsSort::orphans!=&CrossplayLogisticsActive::GoldOrphans
                || GoldLogisticsSort::policy!=&CrossplayLogisticsActive::CompareGold || GoldLogisticsInline::policy!=&CrossplayLogisticsActive::Gold
                || GoldLogisticsSort::original!=reinterpret_cast<uintptr_t>(&GoldLogisticsSort::Replay)
                || GoldLogisticsInline::resume!=GoldLogisticsInline::Resume)return false;
        }else if(CrossplayLogisticsActive::history_entry!=expected.compare || CrossplayLogisticsActive::history_resume!=expected.compare+5
            || CrossplayLogisticsActive::history_global!=expected.global
            || CrossplayLogisticsActive::orphan_caller!=(launch.channel.edition==Crossplay::Edition::SteamHistory?neo_consumer_sort::Steam:neo_consumer_sort::Ubisoft).compare_return
            || CrossplayLogisticsActive::history_original!=reinterpret_cast<uintptr_t>(&CrossplayLogisticsActive::HistoryReplay))return false;
        if(!Jump(intent.entry,intent.prefix,reinterpret_cast<uintptr_t>(gold?&CrossplayLogisticsIntent::GoldBridge:&CrossplayLogisticsIntent::HistoryBridge)))return false;
        return gold?(Jump(GoldLogisticsSort::entry,5,reinterpret_cast<uintptr_t>(&GoldLogisticsSort::Bridge))
            && Jump(GoldLogisticsInline::Site,9,reinterpret_cast<uintptr_t>(&GoldLogisticsInline::Bridge)))
            :Jump(CrossplayLogisticsBinding::Pin(launch.channel.edition).compare,5,reinterpret_cast<uintptr_t>(&CrossplayLogisticsActive::HistoryBridge));
    }
    bool InstallNeo(){
        if(!CrossplayLogisticsActive::installed && !CrossplayLogisticsActive::Install(launch.channel.edition,owner,&NeoWorldReady))return false;
        if(CrossplayLogisticsActive::edition!=launch.channel.edition || CrossplayLogisticsActive::owner!=owner
            || CrossplayLogisticsActive::ready!=&NeoWorldReady)return false;
        if(!CrossplayLogisticsIntent::installed && !CrossplayLogisticsIntent::Install(launch.channel.edition,owner))return false;
        if(!CrossplayLogisticsScarce::installed && !CrossplayLogisticsScarce::Install(launch.channel.edition,owner))return false;
        neo_installed=true;return NeoModules();
    }
    CrossplayGoldChoices::Observation NeoContext(Crossplay::Digest& digest,bool& guest_ready){
        using Observation=CrossplayGoldChoices::Observation;using namespace CrossplayNativeCodec;
        digest={};guest_ready=false;
        // Poll validates a preparation session. A UI query after native start
        // must never retire the live world by polling its former lobby.
        if(!Owned() || phase!=Phase::RosterBound || start_started || neo_world_queued || !NeoModules() || bootstrap.saved
            || !CrossplayBootstrap::Valid(bootstrap) || !admission.Poll())return Observation::Invalid;
        if(launch.host?!configuration_sent:!configuration_applied)return Observation::Pending;
        CrossplayBootstrap::Context first,second;std::vector<unsigned char> wire,canonical;
        const auto ids=LocalConnections();
        if(launch.host){
            auto observed=CrossplayGoldChoices::CaptureConfigured(original,owner,session,ids,first);
            if(observed!=Observation::Captured)return observed;
            if(!CaptureGoldSessionConfig(original,ids,wire))return Observation::Pending;
            observed=CrossplayGoldChoices::CaptureConfigured(original,owner,session,ids,second);
            if(observed!=Observation::Captured)return observed;
        }else{
            first=bootstrap;second=bootstrap;
            if(!AppliedGuestChoices(first.flags,first.map_template))return Observation::Invalid;
            if(!CrossplayConfigurationNative::Snapshot(launch.channel.edition,original,ids,configuration_interval,wire))return Observation::Pending;
            if(!AppliedGuestChoices(second.flags,second.map_template))return Observation::Invalid;
        }
        if(first.map!=bootstrap.map || first.flags!=bootstrap.flags || first.map_template!=bootstrap.map_template
            || first.saved || second.map!=first.map || second.flags!=first.flags || second.map_template!=first.map_template
            || second.saved || !CrossplayNeoSelection::Canonical(wire,ids,first,canonical))return Observation::Invalid;
        CrossplaySessionConfig::Layout layout;
        if(!CrossplaySessionConfig::Inspect(wire,ids,layout))return Observation::Invalid;
        guest_ready=wire[layout.slots_at+CrossplaySessionConfig::SlotBytes]!=0;
        BCRYPT_ALG_HANDLE algorithm=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;
        bool okay=BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0
            && BCryptCreateHash(algorithm,&hash,nullptr,0,nullptr,0,0)>=0;
        if(okay)okay=BCryptHashData(hash,canonical.data(),static_cast<ULONG>(canonical.size()),0)>=0
            && BCryptFinishHash(hash,digest.data(),static_cast<ULONG>(digest.size()),0)>=0;
        if(hash)BCryptDestroyHash(hash);if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);
        return okay && CrossplayNeoSelection::Nonzero(digest)?Observation::Captured:Observation::Invalid;
    }
    bool NeoSelectionCurrent(std::string& output){
        if(start_started || neo_world_queued || !neo_staged || neo_dirty || !CrossplayNeoSelection::Valid(neo_selection))return false;
        Crossplay::Digest context{};bool guest_ready=false;
        if(NeoContext(context,guest_ready)!=CrossplayGoldChoices::Observation::Captured
            || context!=neo_selection.configuration || neo_selection.content!=launch.channel.content)return false;
        output=neo_selection.enabled?"1":"0";return true;
    }
    bool PumpNeoSelection(){
        if((launch.host && !neo_dirty) || (!launch.host && neo_selections.empty()))return true;
        Crossplay::Digest context{};bool guest_ready=false;const auto observed=NeoContext(context,guest_ready);
        if(observed==CrossplayGoldChoices::Observation::Invalid)return false;
        if(observed==CrossplayGoldChoices::Observation::Pending){
            const auto now=GetTickCount64();if(!neo_selection_started)neo_selection_started=now;
            return now-neo_selection_started<=10000;
        }
        neo_selection_started=0;
        const auto* peer=channel.GetPeer();if(!peer)return false;
        if(launch.host){
            if(!neo_staged || guest_ready || neo_selection.revision==UINT32_MAX)return false;
            CrossplayNeoSelection::Value value{neo_selection.revision+1,neo_choice,launch.channel.content,context};
            std::vector<unsigned char> frame;
            if(!CrossplayNeoSelection::Encode(*peer,value,frame) || !channel.Send(frame))return false;
            neo_selection=value;neo_dirty=false;return true;
        }
        while(!neo_selections.empty()){
            CrossplayNeoSelection::Value value;
            if(!CrossplayNeoSelection::Decode(*peer,neo_selections.front(),neo_selection.revision,launch.channel.content,context,value))return false;
            neo_selection=value;neo_staged=true;neo_choice=value.enabled;neo_selections.pop_front();
        }
        return true;
    }
    void Outgoing(void* manager,const void* event,uint32_t mode,uint32_t target){
        using namespace CrossplayNativeCodec;
#ifdef S7_CROSSPLAY_ROOM_LOBBY
        if(launch.IsRoom()){
#ifdef S7_CROSSPLAY_ROOM_WORLD
            if(room_world_queued){OutgoingRoomWorld(manager,event,mode,target);return;}
            if(room_saved_started){OutgoingRoomSaved(manager,event,mode,target);return;}
#endif
            RoomOutgoing(manager,event,mode,target);return;
        }
#endif
        if(OutgoingWorld(manager,event,mode,target))return;
        if(OutgoingSaved(manager,event,mode,target))return;
        if(Owned() && phase==Phase::RosterBound && launch.host){GoldNeutralTeam(manager,event,mode,target);return;}
        if(!Owned() || launch.host || phase!=Phase::RosterBound || start_started || neo_world_queued || !configuration_applied
            || (mode!=2 && (mode!=1 || target!=admission.PeerLocalConnection())))return;
        const auto pin=ReadyDetail::Pin(launch.channel.edition);
        if(!Detail::Readable(event,4) || *static_cast<const uintptr_t*>(event)!=pin.event_vt)return;
        uintptr_t send=0;CrossplayNative::LobbySnapshot lobby;uint32_t flags=0;std::string map_template,choice;
        std::vector<unsigned char> wire,frame;
        if(manager!=Detail::Transport(launch.channel.edition,send) || !original.CaptureLobby(lobby)
            || lobby.instance!=session || !AppliedGuestChoices(flags,map_template) || !NeoSelectionCurrent(choice)){Fail();return;}
        const auto* peer=channel.GetPeer();
        if(!peer || !EncodeReadyRequest(launch.channel.edition,original,LocalConnections(),event,wire)
            || !CrossplayReady::Encode(*peer,wire,admission.OwnConnection(),frame) || !channel.Send(frame))Fail();
        else guest_ready_observed=true;
    }
    bool Readiness(){
        using namespace CrossplayNativeCodec;
        if(bootstrap.saved && !neo_world_queued)return PumpSaved();
        if(launch.host?!configuration_sent:!configuration_applied)return true;
        const auto* peer_pointer=channel.GetPeer();if(!peer_pointer)return false;
        const auto peer=*peer_pointer;
        const auto ids=LocalConnections();std::vector<unsigned char> frame,wire;
        for(unsigned i=0;i<8 && channel.Receive(frame);++i){
            bool recognized=false;if(!WorldFrame(frame,recognized))return false;if(recognized)continue;
            if(CheckpointFrame(frame)){
                if((setup_roots_verified[0] && setup_roots_verified[1]) || setup_checkpoint_frames.size()>=4
                    || frame.size()!=CrossplaySetupCheckpoint::FrameSize)return false;
                setup_checkpoint_frames.push_back(std::move(frame));continue;
            }
            if(RootFrame(frame)){
                if((setup_roots_verified[0] && setup_roots_verified[1]) || setup_root_frames.size()>=16 || frame.size()<CrossplaySetupRootStream::Header
                    || frame.size()>CrossplaySetupRootStream::Header+CrossplaySetupRootStream::ChunkBytes)return false;
                setup_root_frames.push_back(std::move(frame));continue;
            }
            if(StartFrame(frame)){
                if(launch.host || start_frames.size()>=5 || frame.size()>CrossplaySessionConfig::Header+CrossplaySessionConfig::MaximumWire)return false;
                start_frames.push_back(std::move(frame));continue;
            }
            if(start_started)return false;
            if(frame.size()>=8 && !memcmp(frame.data(),CrossplayNeoSelection::Magic,8)){
                if(launch.host || !neo_installed || neo_selections.size()>=4 || frame.size()!=CrossplayNeoSelection::FrameSize)return false;
                neo_selections.push_back(std::move(frame));continue;
            }
            if(launch.host){
                std::string choice;if(!NeoSelectionCurrent(choice))return false;
                if(ready_requests.size()>=4 || !CrossplayReady::Decode(peer,frame,admission.PeerSourceConnection(),ids.guest,wire))return false;
                ready_requests.push_back(std::move(wire));
            }else{
                CrossplayReadyState::Snapshot value;
                if(ready_states.size()>=4 || !CrossplayReadyState::Decode(peer,frame,ready_received,value))return false;
                ready_received=value.revision;ready_states.push_back(value);
            }
        }
        if(neo_world_queued)return PumpWorldEvents();
        if(start_started)return PumpStartFrames() && PumpSetupRoot() && PumpWorldStart() && PumpWorldEvents();
        if(!PumpNeoSelection())return false;
        const auto now=GetTickCount64();
        if(launch.host){
            if(ready_pending.configuration){
                const auto observed=ObserveReadyToggle(original,ready_pending);
                if(observed==ReadyObservation::Invalid)return false;
                if(observed==ReadyObservation::Pending)return now-ready_started<=10000;
                CrossplayReadyState::Snapshot value;
                if(ready_sent==UINT32_MAX || !CaptureGoldReadySnapshot(original,ready_pending,ready_sent+1,value)
                    || !CrossplayReadyState::Encode(peer,value,frame) || !channel.Send(frame))return false;
                ++ready_sent;ready_pending={};
            }
            if(!ready_requests.empty()){
                if(!EnqueueReadyToggle(launch.channel.edition,original,ids,ready_requests.front(),ready_pending))return false;
                ready_requests.pop_front();ready_started=now;
            }
        }else{
            if(ready_projection.session){
                const auto observed=ObserveHistoryReadySnapshot(launch.channel.edition,original,ids,ready_projection);
                if(observed==ReadyObservation::Invalid)return false;
                if(observed==ReadyObservation::Pending)return now-projection_started<=10000;
                ready_projection={};
            }
            if(!ready_states.empty()){
                uint32_t flags=0;std::string map_template;
                if(!AppliedGuestChoices(flags,map_template)
                    || !ApplyHistoryReadySnapshot(launch.channel.edition,original,ids,ready_states.front(),ready_projection))return false;
                ready_states.pop_front();projection_started=now;
            }
        }
        return PumpStartFrames() && PumpSetupRoot() && PumpWorldStart() && PumpWorldEvents();
    }
    void ConfigurationConsumed(void* cache,const unsigned char* event){
#ifdef S7_CROSSPLAY_ROOM_LOBBY
        if(launch.IsRoom()){RoomConfigurationConsumed(cache,event);return;}
#endif
        if(Owned() && phase==Phase::RosterBound && StartConfigurationConsumed(cache,event))return;
        if(!Owned() || launch.host || phase!=Phase::RosterBound || !configuration_enqueued || configuration_applied)return;
        using namespace CrossplayNativeCodec;
        CrossplayNative::LobbySnapshot lobby;std::vector<unsigned char> wire;
        const auto ids=LocalConnections();const auto pin=SessionConfigDetail::Pin(launch.channel.edition);
        if(reinterpret_cast<uintptr_t>(cache)!=configuration_interval.cache
            || !original.CaptureLobby(lobby) || lobby.instance!=session
            || !SessionConfigDetail::Roster(original,ids,false)
            || !SessionConfigDetail::Source(pin,event,ids) || !Detail::Encode(pin,event,wire)
            || !configuration_receipt.Consumed({owner,lobby.instance,reinterpret_cast<uintptr_t>(cache)},wire,GetTickCount64()))Fail();
    }
    bool Configure(){
        if(bootstrap.saved)return ConfigureSaved();
        if(configuration_applied || (launch.host && configuration_sent))return true;
        const auto now=GetTickCount64();if(!configuration_started)configuration_started=now;
        if(now-configuration_started>10000 || bootstrap.saved)return false; // Saved configuration has a separate source-bound protocol.
        const auto* peer=channel.GetPeer();if(!peer)return false;
        const auto ids=LocalConnections();std::vector<unsigned char> wire;
        if(launch.host){
            if(!CrossplayNativeCodec::CaptureGoldSessionConfig(original,ids,wire))return true;
            CrossplaySessionConfig::Layout layout;std::vector<unsigned char> frame;
            if(!CrossplaySessionConfig::Inspect(wire,ids,layout) || layout.map!=bootstrap.map
                || !CrossplaySessionConfig::Encode(*peer,wire,ids,frame) || !channel.Send(frame))return false;
            configuration_sent=true;return true;
        }
        if(!guest_claim.Applied(original,admission))return true;
        if(!configuration_enqueued){
            std::vector<unsigned char> frame;if(!channel.Receive(frame))return true;
            uint32_t own_at_peer=UINT32_MAX;
            if(!CrossplayNative::ProjectConnection(peer->edition,admission.PeerSourceConnection(),peer->local_in_peer_namespace,own_at_peer))return false;
            const CrossplaySessionConfig::Connections source{admission.PeerSourceConnection(),own_at_peer};
            auto* cache=CrossplayNativeCodec::ReadyStateDetail::HistoryConfiguration(launch.channel.edition);
            if(!cache || !CrossplaySessionConfig::Decode(*peer,frame,source,ids,wire))return false;
            configuration_interval={owner,session,reinterpret_cast<uintptr_t>(cache)};
            if(!configuration_receipt.Arm(configuration_interval,ids,bootstrap.map,wire,now))return false;
            // Arm before the original clone operation, including a synchronous consumer.
            configuration_enqueued=true;
            if(!CrossplayNativeCodec::EnqueueSessionConfig(launch.channel.edition,original,ids,wire))return false;
        }
        if(!configuration_receipt.HasConsumed())return true;
        if(configuration_readiness_queued){
            const auto ready=CrossplayNativeCodec::ObserveHistoryReadySnapshot(launch.channel.edition,original,ids,configuration_readiness);
            if(ready==CrossplayNativeCodec::ReadyObservation::Invalid)return false;
            if(ready==CrossplayNativeCodec::ReadyObservation::Pending)return true;
        }
        if(!CrossplayConfigurationNative::Snapshot(launch.channel.edition,original,ids,configuration_interval,wire))return false;
        CrossplayReadyState::Snapshot observed_ready;
        const auto difference=CrossplayConfigurationReadiness::Compare(configuration_receipt.Expected(),wire,ids,observed_ready);
        if(difference==CrossplayConfigurationReadiness::Difference::Invalid)return false;
        if(difference==CrossplayConfigurationReadiness::Difference::HostOnly){
            if(configuration_readiness_queued
                || !CrossplayNativeCodec::ApplyHistoryReadySnapshot(launch.channel.edition,original,ids,observed_ready,configuration_readiness))return false;
            configuration_readiness_queued=true;return true;
        }
        const auto observed=configuration_receipt.Observe(configuration_interval,wire,GetTickCount64());
        if(observed==CrossplayConfigurationReceipt::Observation::Invalid)return false;
        configuration_applied=observed==CrossplayConfigurationReceipt::Observation::Applied;
        return true;
    }
    void Pump(){
        if(!Owned() || phase==Phase::Dormant || phase==Phase::Closed)return;
        if(phase==Phase::Failed){
            if(lobby_end_notice){
                // Decided once, after unwinding any native participant callback and retiring the authenticated
                // channel. The lobby script shows it as text (UiCommand "room-end"); nothing here stops the game.
                lobby_end_notice=false;
#ifdef S7_CROSSPLAY_ROOM_LOBBY
                // A late-bound game goes back to its plain state without a restart (unbind-room): leave the lobby,
                // then join again or open a new lobby through WePlay Online.
                if(RoomIsLateBound()){room_end_notice=false;end_notice="late";return;}
#endif
                end_notice=room_end_notice?"room":"lobby";room_end_notice=false;
            }
            return;
        }
        if(!channel.Poll() || (outgoing_installed && OutgoingObserver::failed)
            || (gold_local_installed && CrossplayNativeObserver::GoldLocalObserver::Current().failed)
             || (start_hold_installed && StartHoldFailed() && !RearmStartHold())){Fail();return;}
        // Closing before the local lobby exists can leave a peer's offer
        // buffered. There is no admission consumer yet to finish draining it.
        if(phase==Phase::Connecting && channel.GetState()==Crossplay::State::Draining){Fail();return;}
        if(!PumpStaleMembers()){Fail();return;}
#ifdef S7_CROSSPLAY_ROOM_LOBBY
        if(launch.IsRoom()){
            if((room_gold_sdk_ready_installed && CrossplayNativeReady::GoldSdkReadyHold::Current().failed)
                || (!PumpRoomLobby() && !RecoverRoom()))Fail();
            return;
        }
#endif
        if(neo_world_queued){if(!Readiness())Fail();return;}
        if(phase==Phase::Connecting){
            if(channel.GetState()!=Crossplay::State::Connected)return;
            if(!Bootstrap()){Fail();return;}
            if(!lobby_captured || (launch.host?!bootstrap_sent:!bootstrap_received))return;
            const auto* event=static_cast<const unsigned char*>(original.Get());
            if(!event || !InstallGoldSlot() || !admission.Begin(channel,launch.channel.edition,launch.host,event+0x44,extra)){
                Fail();return;
            }
            original.Reset();phase=Phase::Admitting;
        }
        if(phase==Phase::Admitting || phase==Phase::RosterBound){
            if(!admission.Poll()){Fail();return;}
            if(admission.GetState()==CrossplayNative::AdmissionState::RosterBound){
                if(!launch.host && !backend_projected){
                    if(!guest_claim.Begin(launch.channel.edition,original,admission,captured_player.principal,captured_castle,extra)){Fail();return;}
                    if(!CrossplayNative::ProjectHistoryGuestHost(launch.channel.edition,original,admission)){Fail();return;}
                    backend_projected=true;
                }
                phase=Phase::RosterBound;
                if(!outgoing_installed){
                    if(!OutgoingObserver::Install(launch.channel.edition,owner,&CaptureOutgoing)){Fail();return;}
                    outgoing_installed=true;
                }
                if(launch.host && !gold_local_installed){
                    if(!CrossplayNativeObserver::GoldLocalObserver::InstallBound(original,admission,&CaptureGoldLocal)){Fail();return;}
                    gold_local_installed=true;
                }
                if(launch.host && !start_hold_installed){
                    if(!CrossplayNativeStart::GoldStartHold::InstallBound(original,admission,&CaptureGoldStart)){Fail();return;}
                    start_hold_installed=true;
                }
                if(!neo_installed && !InstallNeo()){Fail();return;}
                if(!Configure()){Fail();return;}
                if(!Readiness()){Fail();return;}
            }
        }
    }
    // The original game has a lobby or a started session this runtime can read. Never unbind inside one.
    bool SessionPresent()const{
#ifdef S7_LATE_UNBIND_TESTING
        if(test_detached_runtime)return test_session_present;
#endif
        CrossplayNative::LobbySnapshot snapshot;
        return original.CaptureLobby(snapshot) || original.CaptureStartedSession(snapshot);
    }
    // Everything CloseRuntime releases is still this runtime's own and not executing: checked before the first release.
    bool Releasable()const{
        using CrossplayNativeCodec::Detail::Readable;
        const auto slot=[](uintptr_t at,uintptr_t expected){
            return at && Readable(reinterpret_cast<void*>(at),4) && *reinterpret_cast<const uintptr_t*>(at)==expected;
        };
        if(!Owned())return false;
        if(gate_installed && !slot(0xf4e074+0x34,reinterpret_cast<uintptr_t>(&GoldSlot)))return false;
#ifdef S7_CROSSPLAY_ROOM_LOBBY
        // Each module answers with the very conditions its Release checks (owner thread, not executing, its own
        // jump still in place), so a difference is a refusal here and never a stop after the point of no return.
        if(room_gold_sdk_ready_installed && !CrossplayNativeReady::GoldSdkReadyHold::Releasable())return false;
        if(start_hold_installed && launch.IsRoom() && launch.channel.edition!=Crossplay::Edition::Gold){
            if(!CrossplayNativeStart::HistoryStartHold::Releasable())return false;
        }else
#endif
        if(start_hold_installed && !CrossplayNativeStart::GoldStartHold::Releasable())return false;
        if(gold_local_installed && !CrossplayNativeObserver::GoldLocalObserver::Releasable())return false;
        if(outgoing_installed && !OutgoingObserver::Releasable())return false;
        if(configuration_observer_installed && (!ConfigurationObserver::installed || ConfigurationObserver::owner!=owner
            || !slot(ConfigurationObserver::profile.table+4,reinterpret_cast<uintptr_t>(&ConfigurationObserver::Dispatch))))return false;
        return SessionObserver::installed && SessionObserver::owner==owner
            && slot(SessionObserver::profile.table+4,reinterpret_cast<uintptr_t>(&SessionObserver::Dispatch));
    }
    bool Close(){
        if(!Owned())return false;
        if(timer){if(!KillTimer(nullptr,timer))return false;timer=0;}
        channel.Close();original.Reset();
        if(gate_installed && !SessionObserver::Exchange(0xf4e074+0x34,reinterpret_cast<uintptr_t>(&GoldSlot),0x98fec0))return false;
        gate=0;gate_installed=false;phase=Phase::Closed;return true;
    }
    bool StartHoldFailed()const{
#ifdef S7_CROSSPLAY_ROOM_LOBBY
        if(launch.IsRoom() && launch.channel.edition!=Crossplay::Edition::Gold)
            return CrossplayNativeStart::HistoryStartHold::Current().failed;
#endif
        return CrossplayNativeStart::GoldStartHold::Current().failed;
    }
    // An open room survives a START that came at the wrong moment (a guest just joined or left): it is dropped, the
    // lobby stays and the host presses START again.
    bool RearmStartHold(){
#ifdef S7_CROSSPLAY_ROOM_LOBBY
        if(RoomRecoverable()){
            room_held_start.clear();
            return launch.channel.edition==Crossplay::Edition::Gold?CrossplayNativeStart::GoldStartHold::Rearm()
                :CrossplayNativeStart::HistoryStartHold::Rearm();
        }
#endif
        return false;
    }
    bool ReleaseStartHold(){
#ifdef S7_CROSSPLAY_ROOM_LOBBY
        if(launch.IsRoom() && launch.channel.edition!=Crossplay::Edition::Gold)
            return CrossplayNativeStart::HistoryStartHold::Release();
#endif
        return CrossplayNativeStart::GoldStartHold::Release();
    }
};
void CaptureLocal(void* session,const unsigned char* event){
    if(current)try{current->Capture(session,event);}catch(...){current->Fail();}
}
void CaptureConfiguration(void* cache,const unsigned char* event){
    if(current)try{current->ConfigurationConsumed(cache,event);}catch(...){current->Fail();}
}
void CaptureOutgoing(void* manager,const void* event,uint32_t mode,uint32_t target){
    if(current)try{current->Outgoing(manager,event,mode,target);}catch(...){current->Fail();}
}
void __stdcall CaptureGoldLocal(void* manager,const void* event,uint32_t mode){
    if(current)try{current->GoldLocal(manager,event,mode);}catch(...){current->Fail();}
}
bool __stdcall CaptureGoldStart(void* manager,const void* event){
    if(current)try{return current->HoldGoldStart(manager,event);}catch(...){current->Fail();}return false;
}
#ifdef S7_CROSSPLAY_ROOM_LOBBY
bool __stdcall CaptureRoomGoldStart(void*,const void* event){
    if(current)try{return current->HoldRoomGoldStart(event);}catch(...){current->Fail();}
    return false;
}
bool __stdcall CaptureRoomGoldSdkReady(void* manager,const void* event){
    if(current)try{return current->HoldRoomGoldSdkReady(manager,event);}catch(...){current->Fail();}
    return false;
}
#endif
bool NeoWorldReady(){
#ifdef S7_CROSSPLAY_ROOM_WORLD
    if(current && current->launch.IsRoom())
        return current->RoomStarted() && current->NeoModules() && current->RoomWorldClockFresh();
#endif
    return current && current->Owned() && current->phase==Phase::RosterBound && current->neo_world_queued
        && current->neo_world_agreement.Ready() && current->NeoModules()
        && CrossplayNativeCodec::LoadProgressDetail::World(current->original,current->owner,current->neo_world_session,
            current->admission.OwnConnection(),current->admission.PeerLocalConnection());
}
bool WorldMathReady(){
#ifdef S7_CROSSPLAY_ROOM_WORLD
    if(current && current->launch.IsRoom())
        return current->Owned() && current->phase==Phase::RosterBound
            && (current->room_world_arming || current->room_world_queued)
            && (current->room_saved_started?current->room_saved_world_prepared:
                current->room_root_phase==Runtime::RoomRootPhase::Confirmed)
            && current->launch.channel.edition==Crossplay::Edition::Gold
            && current->channel.GetState()==Crossplay::State::Connected;
#endif
    return current && current->Owned() && current->phase==Phase::RosterBound
        && current->launch.channel.edition==Crossplay::Edition::Gold && current->world_bound
        && (current->bootstrap.saved
            ?current->resume_world_prepared && current->resume_neo_armed && current->resume_bound
                && CrossplayResumeTransfer::Valid(current->resume_checkpoint) && current->WorldNeoScope()
            :current->setup_roots_verified[0] && current->setup_roots_verified[1])
        && current->channel.GetState()==Crossplay::State::Connected;
}
void CALLBACK Tick(HWND,UINT,UINT_PTR id,DWORD){
    if(!current || current->timer!=id)return;
    const auto began=TickClock();
    PumpRuntime();
    const bool slow=CrossplayDiag::Ticked(TickClock()-began);
    // The game draws a frame only when no message waits, and an elapsed timer always is one: after a long tick count the
    // 20 ms anew, so that the game gets its turn. The same id replaces the timer; if that fails, the old one goes on.
    if(slow && current && current->timer==id){
        ErrorScope error;
        const auto next=SetTimer(nullptr,id,TickEvery,&Tick);
        if(next)current->timer=next;
    }
}
}
bool PrepareRuntime(){
    ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
    const auto* launch=CurrentLaunch();if(!launch || !launch->mixed || current)return false;
    std::unique_ptr<Runtime> next(new Runtime(*launch));
    bool native=true;
#ifdef S7_LATE_UNBIND_TESTING
    native=!test_detached_runtime;
#endif
    if(native){
        if(!next->original.Bind(launch->channel.edition))return false;
        next->native_bound=true;
#ifdef S7_CROSSPLAY_ROOM_LOBBY
        if(launch->IsRoom()){
            if(!next->channel.StartRoom(launch->room.channel))return false;
        }else
#endif
        if(!next->channel.Start(launch->channel))return false;
    }
    if(!SessionObserver::Install(launch->channel.edition,GetCurrentThreadId(),&CaptureLocal))return false;
    // (A detached fixture runtime has no original configuration consumer to observe.)
    if(native && !launch->host){
        if(!ConfigurationObserver::Install(launch->channel.edition,GetCurrentThreadId(),&CaptureConfiguration)){
            SessionObserver::Release();return false;
        }
        next->configuration_observer_installed=true;
    }
    next->timer=SetTimer(nullptr,0,TickEvery,&Tick);
    if(!next->timer){
        if(next->configuration_observer_installed)ConfigurationObserver::Release();
        SessionObserver::Release();return false;
    }
    next->phase=Phase::Connecting;current=next.release();return true;
}
#ifdef S7_CROSSPLAY_ROOM_LOBBY
bool LateBindRoom(){
    ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
    if(current || !BindRoomFromFile())return false;
    const bool release=late_bind_release_lan!=nullptr;
    if(release && !late_bind_release_lan()){UnbindRoom();return false;}
    const bool install=late_bind_install!=nullptr;
    if(install && !late_bind_install()){
        UnbindRoom();
        if(release && !late_bind_restore_lan())__fastfail(7);
        return false;
    }
    if(PrepareRuntime()){
        // The runtime is up; a login that cannot start leaves a room without an account.
        if(late_bind_activate && !late_bind_activate()){if(!CloseRuntime())__fastfail(7);}
        else return true;
    }
    if(install && !late_bind_uninstall())__fastfail(7);
    UnbindRoom();
    if(release && !late_bind_restore_lan())__fastfail(7);
    return false;
}
bool RoomDeparted(){
    return RoomIsLateBound() && current && current->Owned() && current->launch.IsRoom()
        && (current->phase==Phase::Failed || current->phase==Phase::Closed);
}
bool LateUnbindRoom(){
    ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
    // Validate first. Everything that can refuse does so here, before anything is changed.
    if(!RoomIsLateBound() || !current || !current->Owned() || !current->launch.IsRoom()
        || current->SessionPresent() || !current->Releasable())return false;
    const auto edition=current->launch.channel.edition;const DWORD owner=current->owner;
    const bool intent=CrossplayLogisticsIntent::installed,active=CrossplayLogisticsActive::installed,scarce=CrossplayLogisticsScarce::installed;
    if(scarce && (!active || !CrossplayLogisticsScarce::Releasable()))return false;
    if((intent && (!active || !CrossplayLogisticsIntent::Releasable())) || (active && !CrossplayLogisticsActive::Releasable()))return false;
    const bool resume=edition==Crossplay::Edition::Gold && CrossplayGoldResume::installed;
    if(resume && (CrossplayGoldResume::owner!=owner || !CrossplayGoldResume::OwnsHooks()))return false;
    const bool engine=current->engine_mode_cleared;
    if(engine && !SharedEngineMode::Restorable(edition,owner))return false;
    // The logistics releases stop the process when a fingerprint differs after their rollback. Take those
    // fingerprints now, over the bytes the releases below will have written back.
    if(!CrossplayRoomHooks::ReleaseFingerprints(edition))return false;
    // The room's own NEO hooks sit on four of the sites the LAN/solo mode patches; they are released below.
    uintptr_t pending[4]{};size_t count=0;
    if(intent)pending[count++]=CrossplayLogisticsIntent::pin.entry;
    if(active && edition!=Crossplay::Edition::Gold)pending[count++]=CrossplayLogisticsActive::history_entry;
    if(scarce && edition!=Crossplay::Edition::Gold){pending[count++]=CrossplayLogisticsScarce::site.call;pending[count++]=CrossplayLogisticsScarce::site.after;}
    if(late_unbind_ready && !late_unbind_ready(pending,count))return false;
    // Point of no return: a release that fails now would leave a half-bound process, so it stops instead.
    // The order is data (crossplay_room_hooks.h): the Gold resume hooks go before the logistics hooks, whose
    // fingerprint covers one of them, and the edition step comes last (History puts its LAN patches back there).
    for(const auto step:CrossplayRoomHooks::ReleaseOrder)switch(step){
    case CrossplayRoomHooks::Step::Runtime:if(!CloseRuntime())__fastfail(7);break;
    case CrossplayRoomHooks::Step::GoldResume:if(resume && !CrossplayGoldResume::Release())__fastfail(7);break;
    case CrossplayRoomHooks::Step::Scarce:if(scarce && !CrossplayLogisticsScarce::Release())__fastfail(7);break;
    case CrossplayRoomHooks::Step::Intent:if(intent && !CrossplayLogisticsIntent::Release())__fastfail(7);break;
    case CrossplayRoomHooks::Step::Active:if(active && !CrossplayLogisticsActive::Release())__fastfail(7);break;
    case CrossplayRoomHooks::Step::EngineMode:if(engine && !SharedEngineMode::Restore(edition,owner))__fastfail(7);break;
    case CrossplayRoomHooks::Step::Edition:if(late_unbind_edition && !late_unbind_edition())__fastfail(7);break;
    }
    UnbindRoom();
    CrossplayDiag::reject=CrossplayDiag::bound=CrossplayDiag::hold=CrossplayDiag::root=CrossplayDiag::view=0;
    CrossplayDiag::last=CrossplayDiag::failed_at=CrossplayDiag::fail_line=0;
    CrossplayDiag::wait={};
    return true;
}
#endif
std::string RoomEndNotice(){
    return current && current->Owned() && current->phase==Phase::Failed ? current->end_notice : "";
}
void PumpRuntime(){ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
    // Answers leave within the same pass: a guest that queued the start of a saved world loads it in the game's next
    // frame, and the host waited in vain for an answer that was still in the buffer (lab run 13).
    if(current)try{current->Pump();current->channel.Flush();}catch(...){current->Fail();}
}
bool CloseRuntime(){
    ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
    if(!current || !current->Close())return false;
#ifdef S7_CROSSPLAY_ROOM_LOBBY
    if(current->room_gold_sdk_ready_installed){
        if(!CrossplayNativeReady::GoldSdkReadyHold::Release())return false;
        current->room_gold_sdk_ready_installed=false;
    }
#endif
    if(current->start_hold_installed){
        if(!current->ReleaseStartHold())return false;current->start_hold_installed=false;
    }
    if(current->gold_local_installed){
        if(!CrossplayNativeObserver::GoldLocalObserver::Release())return false;current->gold_local_installed=false;
    }
    if(current->outgoing_installed){
        if(!OutgoingObserver::Release())return false;
        current->outgoing_installed=false;
    }
    if(current->configuration_observer_installed){
        if(!ConfigurationObserver::Release())return false;
        current->configuration_observer_installed=false;
    }
    if(!SessionObserver::Release())return false;
    delete current;current=nullptr;return true;
}
Phase RuntimePhase(){return current && current->Owned()?current->phase:Phase::Dormant;}
bool RoomConfigurationApplied(){
#ifdef S7_CROSSPLAY_ROOM_LOBBY
    return current && current->Owned() && current->launch.IsRoom() && current->room_configuration_complete
        && current->phase==Phase::RosterBound && current->channel.GetState()==Crossplay::State::Connected;
#else
    return false;
#endif
}
bool RoomGuestReadyActionAvailable(){
#ifdef S7_CROSSPLAY_ROOM_LOBBY
    const auto* room=current && current->Owned()?current->channel.GetRoom():nullptr;
    return room && RoomConfigurationApplied() && !current->launch.host
#ifdef S7_CROSSPLAY_ROOM_WORLD
        && current->room_lobby_neo_choice.revision
        && (current->launch.channel.edition==Crossplay::Edition::Gold
            ?current->room_gold_guest_rows_bound:current->room_history_rows_confirmed)
#endif
        && current->outgoing_installed && current->ReadyRoomSupported(*room);
#else
    return false;
#endif
}
bool RoomAllHumansReadyObserved(){
#ifdef S7_CROSSPLAY_ROOM_LOBBY
    if(!RoomConfigurationApplied() || !current->room_ready_requests.empty() || !current->room_ready_after.empty())return false;
    std::vector<unsigned char> wire;
    return current->ReadRoomSnapshot(wire) && current->RoomReadySnapshot(wire);
#else
    return false;
#endif
}
std::string RoomStartCaptureState(){
#ifdef S7_CROSSPLAY_ROOM_LOBBY
    if(RoomConfigurationApplied() && current->launch.host && current->start_hold_installed)
        return current->room_held_start.empty()?"armed":"captured";
#endif
    return "waiting";
}
bool RoomSynchronizeTeams(){
#ifdef S7_CROSSPLAY_ROOM_LOBBY
    if(!RoomConfigurationApplied())return false;
    const auto* room=current->channel.GetRoom();
    return room && current->ReadyRoomSupported(*room) && current->StartRoomTeams(*room);
#else
    return false;
#endif
}
bool RoomTeamsConfirmed(){
#ifdef S7_CROSSPLAY_ROOM_LOBBY
    CrossplayRoomTeams::Teams observed;
    return RoomConfigurationApplied() && current->room_team_phase==Runtime::TeamPhase::Confirmed
        && current->RoomSetupConfigurationCurrent() && current->ReadRoomTeams(observed) && observed==current->room_teams;
#else
    return false;
#endif
}
bool RoomSetupConfirmed(){
#ifdef S7_CROSSPLAY_ROOM_LOBBY
    return RoomTeamsConfirmed() && current->room_root_phase==Runtime::RoomRootPhase::Confirmed;
#else
    return false;
#endif
}
std::string RoomWorldState(){
#ifdef S7_CROSSPLAY_ROOM_WORLD
    const auto* room=current && current->Owned()?current->channel.GetRoom():nullptr;
    if(room && current->phase==Phase::RosterBound && current->room_world_queued){
        if(!current->RoomStarted())return "queued";
        for(unsigned char slot=1;slot<=room->member_count;++slot)
            if(room->Has(slot) && slot!=room->local_slot && !current->room_world_events.Received(CrossplayWorldEvents::Kind::Turn,slot)
                && !current->room_world_events.Received(CrossplayWorldEvents::Kind::Departed,slot))return "started";
        return "turn-events";
    }
#endif
    return "waiting";
}
bool RoomHistorySaveRoster(bool confirm,std::string& output){
    output.clear();
#ifdef S7_CROSSPLAY_ROOM_WORLD
    if(!current || !current->Owned() || !current->launch.IsRoom() || !current->launch.host
        || current->launch.channel.edition==Crossplay::Edition::Gold || current->room_saved_started)return false;
    if(!confirm && current->room_history_save_roster && current->RoomStarted()){
        output="ready";return true;
    }
    if(!RoomConfigurationApplied() || current->room_world_queued || current->room_held_start.empty()
        || current->room_root_phase!=Runtime::RoomRootPhase::Idle || !RoomTeamsConfirmed())return false;
    if(confirm)current->room_history_save_roster=true;
    output=current->room_history_save_roster?"ready":"pending";
    return true;
#else
    (void)confirm;
    return false;
#endif
}
bool RoomGoldAIChoice(std::string& output){
    output.clear();
#ifdef S7_CROSSPLAY_ROOM_WORLD
    if(!current || !current->Owned() || !current->launch.IsRoom() || current->launch.host
        || current->launch.channel.edition!=Crossplay::Edition::Gold || current->phase!=Phase::RosterBound
        || current->RoomAIApplied())return false;
    // The CPU seat this Gold guest applies now (seats are applied one at a time).
    const auto slot=current->RoomAIPendingSeat();
    if(!slot || !CrossplayAIPreparation::Valid(current->room_ai[slot-1]))return false;
    CrossplayAIProfile::ContextSnapshot context;
    std::vector<unsigned char> configuration;
    uint32_t seats=0;
    unsigned char* rows=nullptr;
    if(!current->ReadRoomSnapshot(configuration) || !CrossplayRoomAI::Seats(configuration,current->room_local_routes,seats)
        || !(seats&(1u<<slot)) || !current->RoomAIRows(slot,rows,context)
        || !CrossplayRoomAI::GoldIdentity(rows,slot))return false;
    const auto& choice=current->room_ai[slot-1];
    output=std::to_string(choice.slot)+","+std::to_string(choice.profile)+","+std::to_string(choice.difficulty)
        +","+std::to_string(choice.peaceful);
    return true;
#else
    return false;
#endif
}
bool RoomAIConfigured(){
#ifdef S7_CROSSPLAY_ROOM_LOBBY
    return RoomConfigurationApplied() && current->room_ai_seats && current->RoomAIApplied();
#else
    return false;
#endif
}
std::string RoomSavedSeats(){
#ifdef S7_CROSSPLAY_ROOM_WORLD
    if(current && current->Owned() && current->launch.IsRoom() && current->launch.host && current->room_saved_seats){
        unsigned count=0;
        for(uint32_t rest=current->room_saved_seats;rest;rest&=rest-1)++count;
        return std::to_string(count);
    }
#endif
    return {};
}
std::string RoomSavedRoster(){
#ifdef S7_CROSSPLAY_ROOM_WORLD
    if(current && current->Owned() && current->launch.IsRoom()
        && current->phase!=Phase::Failed && current->phase!=Phase::Closed)
        return CrossplaySavedPlayers::Roster(current->room_saved_players,current->launch.room.capacity);
#endif
    return {};
}
std::string RoomSavedProgressText(){
#ifdef S7_CROSSPLAY_ROOM_WORLD
    const auto* room=current && current->Owned() && current->launch.IsRoom() && current->phase==Phase::RosterBound
        ?current->channel.GetRoom():nullptr;
    const int percent=room?current->RoomSavedPercent(*room):-1;
    if(percent>=0)return std::to_string(percent);
#endif
    return {};
}
bool RoomSavedCapturing(){
#ifdef S7_CROSSPLAY_ROOM_WORLD
    return current && current->Owned() && current->launch.IsRoom() && current->launch.host && current->phase==Phase::RosterBound
        && current->room_saved_send && !current->room_saved_file_digest.Verified();
#else
    return false;
#endif
}
#ifdef S7_CROSSPLAY_ROOM_LOBBY
[[maybe_unused]] const bool room_saved_capturing_set=(room_saved_capturing=&RoomSavedCapturing,true);
#endif
std::string RoomNoticeText(){
#ifdef S7_CROSSPLAY_ROOM_LOBBY
    if(current && current->Owned() && current->launch.IsRoom() && current->room_notice_number)
        return std::to_string(current->room_notice_number)+":"+current->room_notice;
#endif
    return {};
}
// Host: may its lobby page change this seat? `edit`: it is about to.
bool RoomSeatFree(unsigned slot,bool edit){
#ifdef S7_CROSSPLAY_ROOM_LOBBY
    if(current && current->Owned() && current->launch.IsRoom() && current->launch.host)return current->RoomSeatFree(slot,edit);
#endif
    (void)slot;(void)edit;
    return true;
}
std::string RoomSavedState(){
#ifdef S7_CROSSPLAY_ROOM_WORLD
    const auto* room=current && current->Owned()?current->channel.GetRoom():nullptr;
    if(room && current->phase==Phase::RosterBound){
        if(!current->room_saved_started)
            return current->launch.host && current->room_saved_selection_wait?"selection-available":"waiting";
        if(current->launch.host){
            const unsigned all=room->Mask();
            if(current->room_saved_ready_applied==all)return "ready-verified";
            if(current->room_saved_resident==(all&~(1u<<(room->local_slot-1))))return "streams-verified";
            return current->room_saved_requests==all?"requests-verified":"offered";
        }
        if(current->room_saved_ready_acked)return "ready-verified";
        if(current->room_saved_guest_prepared)return "stream-verified";
        return current->room_saved_requested?"requested":"configuration-received";
    }
#endif
    return "waiting";
}
std::string BootstrapMap(){
    return current && current->Owned() && !current->launch.host && current->bootstrap_received
        && current->phase!=Phase::Failed && current->phase!=Phase::Closed?current->bootstrap.map:std::string();
}
bool BootstrapChoices(uint32_t& flags,std::string& map_template){
    flags=0;map_template.clear();
    if(!current || !current->Owned() || current->launch.host || !current->bootstrap_received
        || current->phase==Phase::Failed || current->phase==Phase::Closed || !CrossplayBootstrap::Valid(current->bootstrap))return false;
    flags=current->bootstrap.flags;map_template=current->bootstrap.map_template;return true;
}
bool AppliedGuestChoices(uint32_t& flags,std::string& map_template){
    ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
    flags=0;map_template.clear();
    if(current && current->Owned() && current->bootstrap.saved && !current->launch.host){
        if(!current->configuration_applied || !current->resume_stream_observed || !current->ResumeNativeReady()
            || !current->guest_claim.Applied(current->original,current->admission))return false;
        const auto edition=current->launch.channel.edition;
        const auto* cache=CrossplayNativeCodec::ReadyStateDetail::HistoryConfiguration(edition);if(!cache)return false;
        const CrossplayConfigurationReceipt::Interval interval{current->owner,current->session,reinterpret_cast<uintptr_t>(cache)};
        CrossplayHistoryChoices::Value observed;
        if(CrossplayHistoryChoices::CaptureSaved(edition,current->original,current->LocalConnections(),interval,
                current->resume_stream_object,current->resume_stream_data,current->resume_checkpoint.bytes,observed)!=CrossplayHistoryChoices::Observation::Captured
            || observed.map!=current->bootstrap.map || observed.flags!=current->bootstrap.flags || observed.map_template!=current->bootstrap.map_template)return false;
        flags=observed.flags;map_template=std::move(observed.map_template);return true;
    }
    if(!current || !current->Owned() || current->launch.host || current->start_started || current->neo_world_queued || !current->configuration_applied
        || current->phase!=Phase::RosterBound || !CrossplayBootstrap::Valid(current->bootstrap)
        || !current->guest_claim.Applied(current->original,current->admission))return false;
    CrossplayHistoryChoices::Value observed;
    if(CrossplayHistoryChoices::Capture(current->launch.channel.edition,current->original,current->LocalConnections(),false,
            current->configuration_interval,observed)!=CrossplayHistoryChoices::Observation::Captured
        || observed.map!=current->bootstrap.map || observed.flags!=current->bootstrap.flags
        || observed.map_template!=current->bootstrap.map_template)return false;
    flags=observed.flags;map_template=std::move(observed.map_template);return true;
}
bool GuestPresentationBound(){
    uint32_t flags=0;std::string map_template;
    return AppliedGuestChoices(flags,map_template);
}
bool GuestReadyActionAvailable(){
    ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
    uint32_t flags=0;std::string map_template;
    if(current && current->Owned() && current->bootstrap.saved && !current->launch.host){
        return !current->guest_ready_observed && current->resume_stream_observed
            && current->resume_neo_admitted && current->ResumeNativeReady();
    }
    return current && !current->guest_ready_observed && AppliedGuestChoices(flags,map_template);
}
bool StartUsesSavedWorld(bool& saved){
    ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;saved=false;
#ifdef S7_CROSSPLAY_ROOM_WORLD
    if(current && current->launch.IsRoom()){
        if(!current->RoomStarted())return false;
        saved=current->room_saved_started!=0;
        return !saved || current->room_saved_world_prepared;
    }
#endif
    if(!current || !current->Owned() || current->phase!=Phase::RosterBound || !current->neo_world_queued
        || !current->world_bound || !current->neo_world_agreement.Ready() || !current->NeoModules()
        || !CrossplayNativeCodec::LoadProgressDetail::World(current->original,current->owner,current->neo_world_session,
            current->admission.OwnConnection(),current->admission.PeerLocalConnection()))return false;
    if(current->bootstrap.saved){
        if(!current->resume_start_attempted || !current->resume_world_prepared || !current->resume_neo_armed
            || !current->resume_bound || !current->resume_digest.Verified()
            || !CrossplayResumeTransfer::Valid(current->resume_checkpoint))return false;
        saved=true;
    }
    return true;
}
void ReportGoldTurnRefused(){
    char line[96]{};
    if(CrossplayDiag::GoldTurnLine(line,sizeof(line)))ReportFailureLine(line);
}
bool GoldWorldOwnsStartedSession(uintptr_t session){
    ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
#ifdef S7_CROSSPLAY_ROOM_WORLD
    if(current && current->launch.IsRoom())
        return current->launch.channel.edition==Crossplay::Edition::Gold && session && current->session==session
            && current->RoomStarted();
#endif
    return current && current->Owned() && current->launch.channel.edition==Crossplay::Edition::Gold
        && session && current->neo_world_session==session && current->StartedWorldObservation();
}
#ifdef S7_CROSSPLAY_ROOM_WORLD
bool GoldRoomSessionEnded(uintptr_t session){
    return current && current->Owned() && current->launch.IsRoom()
        && current->launch.channel.edition==Crossplay::Edition::Gold
        && current->room_world_running && current->phase==Phase::Failed
        && current->channel.GetState()==Crossplay::State::Closed
        && session && current->session==session;
}
unsigned GoldWorldHumanSeats(uintptr_t session){
    if(!GoldWorldOwnsStartedSession(session) || !current->launch.IsRoom())return 0;
    unsigned seats=0;
    const auto& routes=current->room_local_routes;
    for(unsigned i=0;i<routes.capacity;++i)if(routes.stations[i]!=UINT32_MAX)seats|=1u<<(i+1);
    return seats;
}
unsigned GoldWorldDepartedSeats(uintptr_t session){
    const auto humans=GoldWorldHumanSeats(session);
    unsigned seats=0;
    for(unsigned row=1;row<=CrossplaySessionConfig::Slots;++row)
        if((humans&(1u<<row)) && current->room_admission.DepartedPosition(row))seats|=1u<<row;
    return seats;
}
#endif
bool GoldWorldAIPlayer(uintptr_t session,uintptr_t rows,unsigned row){
    ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
    if(!GoldWorldOwnsStartedSession(session) || row<1 || row>CrossplaySessionConfig::Slots || !(GoldWorldExpectedAIPlayers(session)&(1u<<row))
        || !CrossplayGuardedRead::Touch(reinterpret_cast<const void*>(rows),25*0x5c4))return false;
    // Asked for every AI seat at every turn check: the reads are tried, Windows is not asked.
    if(!CrossplayGuardedRead::Touch(reinterpret_cast<const void*>(0x10f834c),4))return false;
    const auto* manager=*reinterpret_cast<const unsigned char* const*>(0x10f834c);
    if(!CrossplayGuardedRead::Touch(manager,8+2*0xd4) || CrossplayChat::Word(manager)!=0xf51af0 || manager[4]>1)return false;
    const auto mode=manager[4];const auto* reference=reinterpret_cast<const unsigned char*>(CrossplayChat::Word(manager+mode*0xd4+0xa4));
    if(!CrossplayGuardedRead::Touch(reference,4) || CrossplayChat::Word(reference)!=rows)return false;
    const auto* player=reinterpret_cast<const unsigned char*>(rows)+row*0x5c4;
    bool expected=false;
#ifdef S7_CROSSPLAY_ROOM_WORLD
    if(current->launch.IsRoom())expected=current->room_saved_started
        ?CrossplaySavedAI::Playing(player,0x5c4,current->room_saved_ai[row-1])
        :CrossplayAIPreparation::GoldPlayingRow(player,0x5c4,current->room_ai[row-1]);
    else
#endif
    {
        // The two-human bridge only has CPU rows 3 and 4.
        if(row<3 || row>4)return false;
        expected=current->bootstrap.saved
            ?CrossplaySavedAI::Playing(player,0x5c4,current->resume_source.ai[row-1])
            :(current->ai_values[row-3].slot==row && CrossplayAIPreparation::GoldPlayingRow(player,0x5c4,current->ai_values[row-3]));
    }
    return expected
        && *reinterpret_cast<const unsigned char* const*>(0x10f834c)==manager && manager[4]==mode
        && CrossplayChat::Word(manager+mode*0xd4+0xa4)==reinterpret_cast<uintptr_t>(reference)
        && CrossplayChat::Word(reference)==rows && GoldWorldOwnsStartedSession(session);
}
unsigned GoldWorldExpectedAIPlayers(uintptr_t session){
    ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
    if(!GoldWorldOwnsStartedSession(session))return 0;
#ifdef S7_CROSSPLAY_ROOM_WORLD
    if(current->launch.IsRoom())return current->room_saved_started?current->room_saved_ai_mask:
        current->room_ai_seats;
#endif
    return current->bootstrap.saved?current->resume_source.ai_mask:(current->ai_layout?24u:0u);
}
bool NeoCommand(const std::string& command,std::string& output){
    ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;output.clear();
    if(!current || !current->Owned() || current->phase==Phase::Failed || current->phase==Phase::Closed)return false;
    if(command.compare(0,12,"select-file:")==0){
        if(current->phase!=Phase::Connecting || current->lobby_captured || current->bootstrap_sent || !current->launch.host)return false;
        CrossplayResumeSource::ArchiveIdentity identity{};std::string token;
        if(!CrossplaySelectedSavedSource::SelectFile(current->launch,command.substr(12),identity,token))return false;
        current->resume_ui_archive=identity;current->resume_ui_token=std::move(token);
#ifdef S7_CROSSPLAY_ROOM_WORLD
        current->SelectRoomSavedSeats();
#endif
        output="1";return true;
    }
#ifdef S7_CROSSPLAY_ROOM_WORLD
    if(current->launch.IsRoom())return current->RoomNeoCommand(command,output);
#endif
    if(command=="capabilities"){
        if(!current->NeoModules())return false;output="NEO-FIFO-INTENT-1";return true;
    }
    if(command=="selectable"){
        if(!current->launch.host || current->start_started || current->neo_world_queued || current->bootstrap.saved){output="0";return true;}
        Crossplay::Digest context{};bool guest_ready=false;
        const bool selectable=current->phase==Phase::RosterBound && !current->ready_pending.configuration
            && current->ready_requests.empty() && current->ready_states.empty()
            && current->NeoContext(context,guest_ready)==CrossplayGoldChoices::Observation::Captured && !guest_ready;
        output=selectable?"1":"0";return true;
    }
    if(command=="stage:0" || command=="stage:1"){
        if(!current->launch.host || current->neo_world_queued || current->bootstrap.saved || current->start_started)return false;
        const bool choice=command.back()=='1';
        if(current->phase==Phase::RosterBound){
            Crossplay::Digest context{};bool guest_ready=false;
            if(current->ready_pending.configuration || !current->ready_requests.empty()
                || current->NeoContext(context,guest_ready)!=CrossplayGoldChoices::Observation::Captured || guest_ready)return false;
        }
        if(!current->neo_staged || current->neo_choice!=choice){current->neo_dirty=true;current->neo_selection_started=0;}
        current->neo_staged=true;current->neo_choice=choice;output="1";return true;
    }
    if(command=="network-state" || command=="selection"){
        if(current->start_started || current->neo_world_queued)return current->WorldNeoSelection(output);
        if(current->bootstrap.saved){
            if(!current->resume_bound || !CrossplayResumeTransfer::Valid(current->resume_checkpoint)
                || (current->launch.host && !CrossplaySelectedSavedSource::Current(current->original,current->resume_source)))return false;
            // Selected-file metadata only. Original Ready, full native file
            // consumption and saved start receipts remain independently gated.
            output=current->resume_checkpoint.enabled?"1":"0";return true;
        }
        return current->NeoSelectionCurrent(output);
    }
    // World lifecycle acknowledgements describe the authenticated original
    // start/restoration; the original engine still owns start and file I/O.
    return current->WorldNeoCommand(command,output);
}
}
