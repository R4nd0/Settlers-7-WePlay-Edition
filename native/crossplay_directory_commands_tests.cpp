// Authored fixtures: the in-game lobby choice bridge on a temporary LocalData directory.
#include "crossplay_directory_commands.h"
#include <cstdio>
using CrossplayProduction::DirectoryCommands::Handle;
static void Put(const std::wstring& path,const std::string& text){
    HANDLE f=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    DWORD n=0;WriteFile(f,text.data(),static_cast<DWORD>(text.size()),&n,nullptr);CloseHandle(f);
}
int main(){
    wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);
    const std::wstring data=std::wstring(temp)+L"weplay-directory-commands-test-"+std::to_wstring(GetCurrentProcessId());
    if(!CreateDirectoryW(data.c_str(),nullptr))return 1;
    const std::string nonce(32,'a'),id(32,'b'),other(32,'c');
    std::string out;
    if(Handle("directory-read",data,out))return 2;
    Put(data+L"\\global-games-v1.txt","weplay-games-ui-v1|"+nonce+"|1\n"+id+"|o|1|2|41\n");
    if(!Handle("directory-read",data,out)||out.compare(0,19,"weplay-games-ui-v1|")!=0)return 3;
    const std::wstring request=data+L"\\global-join-v1.txt";
    if(Handle("directory-join:"+other+":"+id,data,out)||GetFileAttributesW(request.c_str())!=INVALID_FILE_ATTRIBUTES)return 4;
    if(Handle("directory-join:"+nonce+":"+std::string(31,'b')+"g",data,out)||Handle("directory-join:"+nonce+":"+id+"0",data,out)
        ||Handle("directory-join:"+nonce+";"+id,data,out)||Handle("directory-join:"+nonce+":"+std::string(32,'B'),data,out))return 5;
    if(Handle("directory-other",data,out)||Handle("directory-read",L"",out))return 6;
    if(!Handle("directory-join:"+nonce+":"+id,data,out)||out!="1")return 7;
    std::string written;
    if(!CrossplayProduction::DirectoryCommands::Read(request,written)||written!=nonce+":"+id)return 8;
    if(Handle("directory-join:"+nonce+":"+id,data,out))return 9;
    DeleteFileW(request.c_str());
    Put(data+L"\\global-games-v1.txt",std::string(32769,'x'));
    if(Handle("directory-read",data,out))return 11;
    Put(data+L"\\global-games-v1.txt","wrong-header|"+nonce+"|1\n");
    if(Handle("directory-read",data,out)||Handle("directory-join:"+nonce+":"+id,data,out))return 12;
    DeleteFileW((data+L"\\global-games-v1.txt").c_str());RemoveDirectoryW(data.c_str());
    std::puts("In-game lobby choice bridge: snapshot read, exact nonce/id request file written once, malformed/stale/oversized input refused.");
    return 0;
}
