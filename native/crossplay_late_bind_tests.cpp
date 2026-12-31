#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include "crossplay_production_launch.h"
#include "crossplay_production_context.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
// Late room binding contract (docs/OPEN-ROOMS-PLAN.md, step A): text handoff
// parser and the once-only, owner-thread bind of a running solo/LAN process.
namespace {
unsigned checks=0;
void Check(bool value){++checks;if(!value){std::fprintf(stderr,"Late-bind contract failed at check %u\n",checks);std::exit(1);}}
using Crossplay::Edition;
using namespace CrossplayProduction;
std::wstring Profile;
std::string Text(Edition edition,const std::string& profile,const std::string& skip=""){
    std::vector<std::pair<std::string,std::string>> lines={
        {"SLOT","2"},{"HOST_SLOT","1"},{"GENERATION","42"},{"MAP_SLOTS","413"},{"MAP","Maps/Skirmish/Monhaim"},{"CAPACITY","4"},
        {"PORT","32100"},{"SESSION",std::string(32,'1')},{"KEY",std::string(64,'2')},{"IDENTITY","7b"+std::string(30,'0')},
        {"CONTENT",std::string(64,'4')},{"NAME","WePlay Guest"},{"PROFILE",profile}};
    if(edition==Edition::Gold){lines.push_back({"GOLD_AUTH_PORT","32101"});lines.push_back({"GOLD_CONFIG_PORT","32102"});}
    std::string text;
    for(const auto& line:lines)if(line.first!=skip)text+=line.first+"="+line.second+"\n";
    return text;
}
std::string Narrow(const std::wstring& value){std::string text;for(const auto c:value)text.push_back(static_cast<char>(c));return text;}
DWORD WINAPI ForeignBind(void* text){return BindRoomFromText(*static_cast<const std::string*>(text))?1:0;}
}
int main(){
    wchar_t temp[MAX_PATH]{};Check(GetTempPathW(MAX_PATH,temp)>0);
    Profile=std::wstring(temp)+L"s7-late-bind-"+std::to_wstring(GetCurrentProcessId());
    Check(CreateDirectoryW(Profile.c_str(),nullptr)!=FALSE);
    const std::string profile=Narrow(Profile);
    Crossplay::Digest executable{};executable[0]=7;Launch output;
    // Parser: same contract as the environment handoff.
    for(const auto edition:{Edition::Gold,Edition::UbisoftHistory,Edition::SteamHistory}){
        Check(ParseRoomHandoffText(Text(edition,profile),edition,executable,Profile,output) && output.IsRoom() && !output.host
            && output.room.channel.slot==2 && output.room.channel.host_slot==1 && output.room.channel.member_count==3
            && output.room.map=="Maps/Skirmish/Monhaim" && output.name=="WePlay Guest");
        std::string crlf;for(const char c:Text(edition,profile)){if(c=='\n')crlf+='\r';crlf+=c;}
        Check(ParseRoomHandoffText(crlf,edition,executable,Profile,output) && output.IsRoom());
        for(const char* key:{"SLOT","HOST_SLOT","GENERATION","MAP_SLOTS","MAP","CAPACITY","PORT","SESSION","KEY","IDENTITY","CONTENT","NAME","PROFILE"})
            Check(!ParseRoomHandoffText(Text(edition,profile,key),edition,executable,Profile,output) && !output.mixed);
        Check(!ParseRoomHandoffText(Text(edition,profile)+"SLOT=2\n",edition,executable,Profile,output));
        Check(!ParseRoomHandoffText(Text(edition,profile)+"EXTRA=1\n",edition,executable,Profile,output));
        Check(!ParseRoomHandoffText(Text(edition,profile)+"ROLE=host\n",edition,executable,Profile,output));
        Check(!ParseRoomHandoffText(Text(edition,profile)+"SLOT",edition,executable,Profile,output));
        Check(!ParseRoomHandoffText(Text(edition,profile)+"\n",edition,executable,Profile,output));
        Check(!ParseRoomHandoffText(Text(edition,profile)+"=1\n",edition,executable,Profile,output));
        Check(!ParseRoomHandoffText(Text(edition,profile)+"NAME=\xc3\xa4\n",edition,executable,Profile,output));
        Check(!ParseRoomHandoffText("",edition,executable,Profile,output));
        Check(!ParseRoomHandoffText(std::string(4097,'a'),edition,executable,Profile,output));
        Check(!ParseRoomHandoffText(Text(edition,"Z:\\Other\\Profile"),edition,executable,Profile,output));
        Check(!ParseRoomHandoffText(Text(edition,profile),edition,Crossplay::Digest{},Profile,output));
    }
    // Gold ports belong to Gold only.
    Check(!ParseRoomHandoffText(Text(Edition::Gold,profile),Edition::UbisoftHistory,executable,Profile,output));
    Check(!ParseRoomHandoffText(Text(Edition::UbisoftHistory,profile),Edition::Gold,executable,Profile,output));
    // Rooms with five to eight members on maps with as many castles; nine of either, or a seat twice, is refused.
    const auto Seats=[&](const std::string& slots,char seats){
        std::string body=Text(Edition::Gold,profile);
        body.replace(body.find("MAP_SLOTS=413"),13,"MAP_SLOTS="+slots);body.replace(body.find("CAPACITY=4"),10,std::string("CAPACITY=")+seats);
        return ParseRoomHandoffText(body,Edition::Gold,executable,Profile,output);
    };
    for(unsigned count=5;count<=8;++count){
        const std::string slots=std::string("12345678").substr(0,count);
        Check(Seats(slots,static_cast<char>('0'+count)) && output.room.capacity==count && output.room.channel.member_count==count);
        Check(Seats("1"+std::string(1,slots.back())+"3",static_cast<char>('0'+count)) && output.room.map_slots[1]==count);
        Check(!Seats(slots,static_cast<char>('0'+count-1)));
        Check(!Seats(slots.substr(0,count-1)+"1",static_cast<char>('0'+count)));
    }
    Check(!Seats("123456789",'9') && !Seats("12345678",'9') && !Seats("12345679",'8') && !Seats("123",'9'));
    // Binding: only after a normal (unmixed) start, once, on the owner thread.
    Check(!BindRoomFromText(Text(Edition::UbisoftHistory,profile)) && !CurrentLaunch());
    Check(PrepareLaunch(Edition::UbisoftHistory,executable,Profile));
    Check(CurrentLaunch() && !CurrentLaunch()->mixed && !RoomIsLateBound());
    const auto text=Text(Edition::UbisoftHistory,profile);
    Check(!BindRoomFromText("garbage") && !CurrentLaunch()->mixed);
    std::string foreign_text=text;HANDLE thread=CreateThread(nullptr,0,&ForeignBind,&foreign_text,0,nullptr);
    Check(thread!=nullptr);WaitForSingleObject(thread,INFINITE);DWORD code=7;GetExitCodeThread(thread,&code);CloseHandle(thread);
    Check(code==0 && !CurrentLaunch()->mixed);
    Check(BindRoomFromText(text) && RoomIsLateBound() && CurrentLaunch()->mixed && CurrentLaunch()->IsRoom() && !CurrentLaunch()->host);
    Check(!BindRoomFromText(text) && !BindRoomFromFile());
    UnbindRoom();Check(!RoomIsLateBound() && !CurrentLaunch()->mixed && !CurrentLaunch()->IsRoom());
    // File: read once, deleted whether valid or not, size and reparse guarded.
    const std::wstring file=Profile+L"\\weplay-room-handoff.v2";
    auto write=[&](const std::string& body){
        HANDLE handle=CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        Check(handle!=INVALID_HANDLE_VALUE);DWORD put=0;Check(WriteFile(handle,body.data(),static_cast<DWORD>(body.size()),&put,nullptr) && put==body.size());
        CloseHandle(handle);
    };
    auto exists=[&]{return GetFileAttributesW(file.c_str())!=INVALID_FILE_ATTRIBUTES;};
    Check(!BindRoomFromFile());
    write("not a handoff\n");Check(!BindRoomFromFile() && !exists() && !CurrentLaunch()->mixed);
    write(std::string(4097,'a'));Check(!BindRoomFromFile() && !exists());
    write("");Check(!BindRoomFromFile() && !exists());
    write(text);Check(BindRoomFromFile() && !exists() && RoomIsLateBound() && CurrentLaunch()->room.channel.slot==2);
    write(text);Check(!BindRoomFromFile());DeleteFileW(file.c_str());
    UnbindRoom();Check(CurrentLaunch() && !CurrentLaunch()->mixed);
    // Leaving a room restores the launch of the plain start every time, so the next bind is like the first:
    // guest, then host, then guest again in the same process (docs/CROSSPLAY-USABILITY-PLAN.md, stage 3).
    const std::wstring plain_profile=CurrentLaunch()->profile;const std::string plain_name=CurrentLaunch()->name;
    for(unsigned round=0;round<3;++round){
        const bool host=round==1;
        std::string next=text;
        if(host)next.replace(next.find("SLOT=2"),6,"SLOT=1");
        if(round&1)write(next);
        Check((round&1?BindRoomFromFile():BindRoomFromText(next)) && !exists() && RoomIsLateBound());
        Check(CurrentLaunch()->mixed && CurrentLaunch()->IsRoom() && CurrentLaunch()->host==host
            && CurrentLaunch()->room.channel.slot==(host?1:2) && CurrentLaunch()->name=="WePlay Guest");
        Check(!BindRoomFromText(next));
        std::string other_thread=next;thread=CreateThread(nullptr,0,&ForeignBind,&other_thread,0,nullptr);
        Check(thread!=nullptr);WaitForSingleObject(thread,INFINITE);code=7;GetExitCodeThread(thread,&code);CloseHandle(thread);
        Check(code==0 && RoomIsLateBound());
        UnbindRoom();
        Check(!RoomIsLateBound() && CurrentLaunch() && !CurrentLaunch()->mixed && !CurrentLaunch()->IsRoom() && !CurrentLaunch()->host
            && CurrentLaunch()->profile==plain_profile && CurrentLaunch()->name==plain_name);
        UnbindRoom();Check(!RoomIsLateBound() && !CurrentLaunch()->mixed);
    }
    // The host's map decides the seats: two to eight, once, and only while the placeholder stands.
    std::string choice=text;
    choice.replace(choice.find("SLOT=2"),6,"SLOT=1");
    const auto map_at=choice.find("\nMAP=")+5;
    choice.replace(map_at,choice.find('\n',map_at)-map_at,CrossplaySessionConfig::HostChoiceMap);
    const std::array<unsigned char,Crossplay::RoomSnapshot::MaximumMembers> places{1,2,3,4,5,6,7,8};
    const std::string chosen="WIPMaps\\Skirmish\\WP_Example (4vs4)";
    for(unsigned capacity=0;capacity<=10;++capacity){
        Check(BindRoomFromText(choice) && CurrentLaunch()->host);
        const bool valid=capacity>=2 && capacity<=8;
        Check(!ResolveHostChoice("",static_cast<unsigned char>(capacity),places));
        Check(ResolveHostChoice(chosen,static_cast<unsigned char>(capacity),places)==valid);
        Check(!valid || (CurrentLaunch()->room.map==chosen && CurrentLaunch()->room.capacity==capacity && CurrentLaunch()->room.map_slots==places));
        Check(!valid || !ResolveHostChoice(chosen,static_cast<unsigned char>(capacity),places));
        UnbindRoom();
    }
    RemoveDirectoryW(Profile.c_str());
    std::printf("Late-bind contract: %u checks passed.\n",checks);
}
