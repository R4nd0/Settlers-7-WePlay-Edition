// Lab only, never shipped. Runs elevated from one scheduled task and does one
// thing: start the pinned WFP helper beside it for one of our own test copies.
//   weplay_lab_network.exe serve-lan|install <Settlers7R.exe>
// The program, the helper and the task are writable for administrators only.
// Everything the caller can choose is checked here: the action, the resolved
// path (below a built-in lab root, exact layout, no links) and the file hash.
#include "standalone_image.h"
#include <sddl.h>
#include <cwctype>
#include <string>
#include "lab_network_pins.generated.h" // Roots[], HelperPin

namespace {
constexpr wchar_t Helper[]=L"weplay_network_policy.exe";
struct Edition{const char* sha;const wchar_t* layout;bool lan;};
// Gold plays through the broker and never gets a LAN lease.
constexpr Edition Editions[]{
    {"4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f",L"\\Base\\Bin\\Settlers7R.exe",true},
    {StandaloneImage::SteamFile,L"\\Base\\Bin\\Settlers7R.exe",true},
    {"76ae5c8a9f74d997a662d347803398cf39ea034e5344725c0ccb0a1ea94bf5ab",L"\\Data\\Base\\_Dbg\\Bin\\Release\\Settlers7R.exe",false}};
struct File{HANDLE value=INVALID_HANDLE_VALUE;~File(){if(value!=INVALID_HANDLE_VALUE)CloseHandle(value);}
    // Held without write or delete sharing: neither the file nor a folder above it can be exchanged meanwhile.
    bool Open(const std::wstring& path){value=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);return value!=INVALID_HANDLE_VALUE;}
    bool Final(std::wstring& path)const{wchar_t text[2048]{};const DWORD n=GetFinalPathNameByHandleW(value,text,2048,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
        if(!n||n>=2048||wcsncmp(text,L"\\\\?\\",4)||wcsncmp(text+5,L":\\",2))return false;path=text+4;return true;}};
bool Take(const wchar_t*& at,const wchar_t* prefix){const size_t n=wcslen(prefix);if(_wcsnicmp(at,prefix,n))return false;at+=n;return true;}
// <root>\<one or two lower-case letters or digits>\<32 hex digits><layout of the edition>
bool Place(const std::wstring& path,const wchar_t* layout){
    for(const auto* root:Roots){const wchar_t* at=path.c_str();if(!Take(at,root)||*at++!=L'\\')continue;
        size_t n=0;while(iswascii(*at)&&iswalnum(*at)){++at;++n;}if(!n||n>2||*at++!=L'\\')continue;
        for(n=0;iswascii(*at)&&iswxdigit(*at);++at)++n;if(n==32&&!_wcsicmp(at,layout))return true;}
    return false;}
// The lab runs without rights and may only see that this process ends, and how.
bool Share(){PSECURITY_DESCRIPTOR d=nullptr;if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x101000;;;IU)",SDDL_REVISION_1,&d,nullptr))return false;
    const bool good=SetKernelObjectSecurity(GetCurrentProcess(),DACL_SECURITY_INFORMATION,d)!=FALSE;LocalFree(d);return good;}
int Run(int count,wchar_t** arguments){
    if(count!=3)return 10;const std::wstring action=arguments[1],asked=arguments[2];
    if((action!=L"serve-lan"&&action!=L"install")||asked.empty()||asked.size()>1000||asked.find_first_of(L"\"\r\n")!=std::wstring::npos)return 10;
    if(!Share())return 11;
    File game;std::wstring path;std::vector<unsigned char> bytes;
    if(!game.Open(asked)||!game.Final(path)||!StandaloneImage::ReadLockedFile(game.value,20*1024*1024,bytes))return 12;
    const Edition* edition=nullptr;for(const auto& e:Editions)if(StandaloneImage::Matches(bytes.data(),bytes.size(),e.sha))edition=&e;
    if(!edition)return 13;if(!Place(path,edition->layout))return 14;if(action==L"serve-lan"&&!edition->lan)return 15;
    wchar_t own[1024]{};const DWORD n=GetModuleFileNameW(nullptr,own,1024);if(!n||n>=1024)return 16;
    std::wstring folder=own;folder.resize(folder.find_last_of(L'\\'));const std::wstring helper=folder+L"\\"+Helper;
    File tool;std::vector<unsigned char> code;if(!tool.Open(helper)||!StandaloneImage::ReadLockedFile(tool.value,20*1024*1024,code)||!StandaloneImage::Matches(code.data(),code.size(),HelperPin))return 17;
    std::wstring line=L"\""+helper+L"\" "+action+L" \""+path+L"\"";STARTUPINFOW start{};start.cb=sizeof(start);PROCESS_INFORMATION child{};
    if(!CreateProcessW(helper.c_str(),line.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,folder.c_str(),&start,&child))return 18;
    CloseHandle(child.hThread);WaitForSingleObject(child.hProcess,INFINITE);DWORD result=19;GetExitCodeProcess(child.hProcess,&result);CloseHandle(child.hProcess);return static_cast<int>(result);
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){return Run(__argc,__wargv);}
