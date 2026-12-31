#pragma once
// In-game lobby choice for an edition without its own WePlay list (Gold): the same fixed local data
// bridge as game_directory_bridge.inc, reached through the weplay-crossplay-v1 console prefix.
// No sockets, scripts, arbitrary paths or room secrets: one snapshot read, one 65-byte request file.
#include <windows.h>
#include <string>
#include "crossplay_seats.h"
namespace CrossplayProduction {
inline std::wstring (*directory_data_root)()=nullptr;
namespace DirectoryCommands {
inline bool Hex(const char* value,size_t length){
    for(size_t i=0;i<length;++i)if(!((value[i]>='0'&&value[i]<='9')||(value[i]>='a'&&value[i]<='f')))return false;
    return true;
}
inline bool Read(const std::wstring& path,std::string& value){
    HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD count=0;
    bool okay=GetFileInformationByHandle(file,&info)&&!(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))
        &&GetFileSizeEx(file,&size)&&size.QuadPart>0&&size.QuadPart<=32768;
    if(okay){
        value.resize(static_cast<size_t>(size.QuadPart));
        okay=ReadFile(file,value.data(),static_cast<DWORD>(value.size()),&count,nullptr)&&count==value.size()&&value.find('\0')==std::string::npos;
    }
    CloseHandle(file);if(!okay)value.clear();return okay;
}
// command: "directory-read" or "directory-join:<nonce 32 hex>:<lobby id 32 hex>"; data: the LocalData directory.
inline bool Handle(const std::string& command,const std::wstring& data,std::string& output){
    constexpr char header[]="weplay-games-ui-v1|";constexpr size_t offset=sizeof(header)-1;
    if(data.empty())return false;
    const DWORD attributes=GetFileAttributesW(data.c_str());
    if(attributes==INVALID_FILE_ATTRIBUTES||!(attributes&FILE_ATTRIBUTE_DIRECTORY)||(attributes&FILE_ATTRIBUTE_REPARSE_POINT))return false;
    std::string snapshot;
    if(command=="directory-read"){
        if(!Read(data+L"\\global-games-v1.txt",snapshot)||snapshot.compare(0,offset,header)!=0)return false;
        output=snapshot;return true;
    }
    // "room-lock:<nonce 32 hex>:<players 2..8>:<map path as hex>": the host's lobby button (docs/OPEN-ROOMS-PLAN.md).
    constexpr char lock[]="room-lock:";constexpr size_t lock_start=sizeof(lock)-1;
    if(command.compare(0,lock_start,lock)==0){
        if(command.size()<lock_start+35+2||command.size()>lock_start+35+510||command[lock_start+32]!=':'||command[lock_start+34]!=':'
            ||!CrossplaySeats::MapPlayers(static_cast<unsigned>(command[lock_start+33]-'0'))||(command.size()-(lock_start+35))%2
            ||!Hex(command.data()+lock_start,32)||!Hex(command.data()+lock_start+35,command.size()-(lock_start+35)))return false;
        if(!Read(data+L"\\global-games-v1.txt",snapshot)||snapshot.size()<offset+34||snapshot.compare(0,offset,header)!=0
            ||snapshot.compare(offset,32,command,lock_start,32)!=0)return false;
        HANDLE file=CreateFileW((data+L"\\room-lock-v1.txt").c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file==INVALID_HANDLE_VALUE)return false;
        const DWORD size=static_cast<DWORD>(command.size()-lock_start);DWORD written=0;
        const bool okay=WriteFile(file,command.data()+lock_start,size,&written,nullptr)&&written==size;
        CloseHandle(file);if(okay)output="1";return okay;
    }
    constexpr char join[]="directory-join:";constexpr size_t start=sizeof(join)-1;
    if(command.size()!=start+65||command.compare(0,start,join)!=0||command[start+32]!=':'
        ||!Hex(command.data()+start,32)||!Hex(command.data()+start+33,32))return false;
    if(!Read(data+L"\\global-games-v1.txt",snapshot)||snapshot.size()<offset+34||snapshot.compare(0,offset,header)!=0
        ||snapshot.compare(offset,32,command,start,32)!=0)return false;
    HANDLE file=CreateFileW((data+L"\\global-join-v1.txt").c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    DWORD count=0;const bool okay=WriteFile(file,command.data()+start,65,&count,nullptr)&&count==65;
    CloseHandle(file);if(okay)output="1";return okay;
}
}
}
