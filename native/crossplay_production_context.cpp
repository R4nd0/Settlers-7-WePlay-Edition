#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "crossplay_production_context.h"
namespace CrossplayProduction {
namespace {
volatile LONG entered=0;
DWORD owner=0;
Launch launch;
#ifdef S7_CROSSPLAY_ROOM_LOBBY
Crossplay::Edition prepared_edition{};
Crossplay::Digest prepared_executable{};
std::wstring prepared_profile;
Launch unbound;
bool late_bound=false;
#endif
}
bool PrepareLaunch(Crossplay::Edition edition,const Crossplay::Digest& verified_executable,
                   const std::wstring& actual_profile){
    if(InterlockedCompareExchange(&entered,1,0))return false;
    Launch next;
    if(!ReadLaunch(edition,verified_executable,actual_profile,next))return false;
    launch=std::move(next);owner=GetCurrentThreadId();
#ifdef S7_CROSSPLAY_ROOM_LOBBY
    prepared_edition=edition;prepared_executable=verified_executable;prepared_profile=actual_profile;
#endif
    return true;
}
const Launch* CurrentLaunch(){return owner && owner==GetCurrentThreadId()?&launch:nullptr;}
#ifdef S7_CROSSPLAY_ROOM_LOBBY
bool BindRoomFromText(const std::string& text){
    if(!owner || owner!=GetCurrentThreadId() || late_bound || launch.mixed)return false;
    Launch next;
    if(!ParseRoomHandoffText(text,prepared_edition,prepared_executable,prepared_profile,next) || !next.mixed || !next.IsRoom())return false;
    unbound=std::move(launch);launch=std::move(next);late_bound=true;return true;
}
bool ResolveHostChoice(const std::string& map,unsigned char capacity,const std::array<unsigned char,Crossplay::RoomSnapshot::MaximumMembers>& map_slots){
    if(!owner || owner!=GetCurrentThreadId() || !launch.mixed || !launch.IsRoom() || !launch.host
        || launch.room.map!=CrossplaySessionConfig::HostChoiceMap || !CrossplaySeats::MapPlayers(capacity) || map.empty())return false;
    launch.room.map=map;launch.room.capacity=capacity;launch.room.map_slots=map_slots;return true;
}
bool BindRoomFromFile(){
    struct ErrorScope {DWORD value=GetLastError();~ErrorScope(){SetLastError(value);}} error;
    if(!owner || owner!=GetCurrentThreadId() || late_bound || launch.mixed || prepared_profile.empty())return false;
    const std::wstring path=prepared_profile+L"\\weplay-room-handoff.v2";
    HANDLE file=CreateFileW(path.c_str(),GENERIC_READ|DELETE,0,nullptr,OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    // The launcher's secrets leave the disk as soon as they were read once, valid or not.
    BY_HANDLE_FILE_INFORMATION information{};
    std::string text;bool read=false;
    if(GetFileInformationByHandle(file,&information) && !(information.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)
        && !(information.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) && !information.nFileSizeHigh
        && information.nFileSizeLow && information.nFileSizeLow<=4096){
        text.resize(information.nFileSizeLow);DWORD got=0;
        read=ReadFile(file,&text[0],information.nFileSizeLow,&got,nullptr) && got==information.nFileSizeLow;
    }
    CloseHandle(file);
    const bool bound=read && BindRoomFromText(text);
    SecureZeroMemory(&text[0],text.size());
    return bound;
}
void UnbindRoom(){
    if(!late_bound || !owner || owner!=GetCurrentThreadId())return;
    launch=std::move(unbound);unbound={};late_bound=false;
}
bool RoomIsLateBound(){return late_bound;}
#endif
}
