// Portable, private hardware test launcher. No game data or account state.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <bcrypt.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "on12_dlss_kit_pins.h"
namespace {
namespace fs=std::filesystem;using Microsoft::WRL::ComPtr;
fs::path result_directory;
void Need(bool value,const char* text){if(!value)throw std::runtime_error(text);}
struct Handle{HANDLE value=nullptr;explicit Handle(HANDLE h=nullptr):value(h){};Handle(const Handle&)=delete;Handle& operator=(const Handle&)=delete;
    Handle(Handle&& h)noexcept:value(h.value){h.value=nullptr;}~Handle(){if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value);}};
std::string Quote(const std::string& text){std::string out="\"";for(unsigned char c:text){if(c=='"'||c=='\\')out+='\\';if(c>=32)out+=static_cast<char>(c);}return out+'"';}
void Write(const fs::path& path,const std::string& text){Handle h(CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));Need(h.value!=INVALID_HANDLE_VALUE,"fresh result file");DWORD written=0;Need(WriteFile(h.value,text.data(),static_cast<DWORD>(text.size()),&written,nullptr)&&written==text.size(),"result write");}
std::string Read(const fs::path& path){Handle h(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));Need(h.value!=INVALID_HANDLE_VALUE,"native result file");LARGE_INTEGER size{};Need(GetFileSizeEx(h.value,&size)&&size.QuadPart>0&&size.QuadPart<=16384,"bounded native result");std::string text(static_cast<size_t>(size.QuadPart),'\0');DWORD got=0;Need(ReadFile(h.value,text.data(),static_cast<DWORD>(text.size()),&got,nullptr)&&got==text.size(),"native result read");return text;}
Handle Lease(const fs::path& path){Handle h(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));Need(h.value!=INVALID_HANDLE_VALUE,"package payload lease");FILE_ATTRIBUTE_TAG_INFO info{};Need(GetFileInformationByHandleEx(h.value,FileAttributeTagInfo,&info,sizeof(info))&&!(info.FileAttributes&FILE_ATTRIBUTE_REPARSE_POINT),"package payload link");return h;}
std::string Hash(const fs::path& path){auto file=Lease(path);BCRYPT_ALG_HANDLE algorithm=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;
    Need(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)==0,"SHA256 provider");
    struct Cleanup{BCRYPT_ALG_HANDLE& algorithm;BCRYPT_HASH_HANDLE& hash;~Cleanup(){if(hash)BCryptDestroyHash(hash);if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);}}cleanup{algorithm,hash};
    Need(BCryptCreateHash(algorithm,&hash,nullptr,0,nullptr,0,0)==0,"SHA256 creation");std::array<unsigned char,65536> bytes{};DWORD got=0;
    for(;;){Need(!!ReadFile(file.value,bytes.data(),static_cast<DWORD>(bytes.size()),&got,nullptr),"payload hash read");if(!got)break;Need(BCryptHashData(hash,bytes.data(),got,0)==0,"SHA256 update");}
    std::array<unsigned char,32> value{};Need(BCryptFinishHash(hash,value.data(),static_cast<ULONG>(value.size()),0)==0,"SHA256 finish");std::string out;constexpr char hex[]="0123456789abcdef";for(auto n:value){out+=hex[n>>4];out+=hex[n&15];}return out;
}
std::uint64_t Luid(LUID value){return(static_cast<std::uint64_t>(static_cast<std::uint32_t>(value.HighPart))<<32)|value.LowPart;}
void NoGame(){Handle h(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));Need(h.value!=INVALID_HANDLE_VALUE,"process inventory");PROCESSENTRY32W row{};row.dwSize=sizeof(row);if(Process32FirstW(h.value,&row))do{Need(_wcsicmp(row.szExeFile,L"Settlers7R.exe")!=0,"close Settlers 7 before the GPU test");}while(Process32NextW(h.value,&row));}
int Report(const char* status,bool verified,int code,const std::string& native="",const std::string& message=""){
    std::ostringstream out;out<<"{\"status\":"<<Quote(status)<<",\"inference_verified\":"<<(verified?"true":"false")<<",\"synthetic_only\":true";
    if(!strcmp(status,"package_verified")||!strcmp(status,"no_nvidia_adapter")||!strcmp(status,"select_nvidia_adapter"))out<<",\"gpu_created\":false,\"sdk_loaded\":false";
    if(!native.empty())out<<",\"native\":"<<native;if(!message.empty())out<<",\"message\":"<<Quote(message);out<<"}\n";
    if(!result_directory.empty())Write(result_directory/L"result.json",out.str());std::fputs(out.str().c_str(),stdout);return code;
}
DWORD Probe(const fs::path& executable,const fs::path& directory,std::uint64_t luid){
    SECURITY_ATTRIBUTES security{sizeof(security),nullptr,TRUE};
    Handle output(CreateFileW((directory/L"stdout.txt").c_str(),GENERIC_WRITE,FILE_SHARE_READ,&security,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
    Handle errors(CreateFileW((directory/L"stderr.txt").c_str(),GENERIC_WRITE,FILE_SHARE_READ,&security,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
    Handle input(CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
    Need(output.value!=INVALID_HANDLE_VALUE&&errors.value!=INVALID_HANDLE_VALUE&&input.value!=INVALID_HANDLE_VALUE,"owned test logs");
    SIZE_T bytes=0;InitializeProcThreadAttributeList(nullptr,1,0,&bytes);Need(bytes>0,"handle list size");std::vector<unsigned char> storage(bytes);auto* attributes=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());Need(!!InitializeProcThreadAttributeList(attributes,1,0,&bytes),"handle list");
    struct Attributes{LPPROC_THREAD_ATTRIBUTE_LIST value;~Attributes(){DeleteProcThreadAttributeList(value);}}attribute_guard{attributes};
    HANDLE inherited[]{input.value,output.value,errors.value};Need(!!UpdateProcThreadAttribute(attributes,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,inherited,sizeof(inherited),nullptr,nullptr),"private log handles");
    STARTUPINFOEXW startup{};startup.StartupInfo.cb=sizeof(startup);startup.StartupInfo.dwFlags=STARTF_USESTDHANDLES;startup.StartupInfo.hStdInput=input.value;startup.StartupInfo.hStdOutput=output.value;startup.StartupInfo.hStdError=errors.value;startup.lpAttributeList=attributes;
    std::wstring command=L"\""+executable.wstring()+L"\" --gpu --require-inference --adapter-luid "+std::to_wstring(luid);PROCESS_INFORMATION process{};
    Need(!!CreateProcessW(executable.c_str(),command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,directory.c_str(),&startup.StartupInfo,&process),"owned DLSS test start");
    Handle owner(process.hProcess),thread(process.hThread);const auto wait=WaitForSingleObject(owner.value,45000);
    if(wait!=WAIT_OBJECT_0){Need(!!TerminateProcess(owner.value,20)&&WaitForSingleObject(owner.value,10000)==WAIT_OBJECT_0,"owned test timeout cleanup");throw std::runtime_error("owned DLSS test timeout; diagnostics retained");}
    DWORD code=0;Need(!!GetExitCodeProcess(owner.value,&code),"owned test exit");return code;
}
int Run(bool verify_only,std::uint64_t requested){
    wchar_t module[32768]{};const auto length=GetModuleFileNameW(nullptr,module,32768);Need(length&&length<32768,"test executable path");const fs::path root=fs::path(module).parent_path();
    std::set<std::wstring> allowed{L"Test-DLSS.exe",L"test-package.json",L"START-HERE.txt"};std::vector<Handle> leases;
    for(const auto& pin:PayloadPins){allowed.insert(pin.name);leases.push_back(Lease(root/pin.name));Need(Hash(root/pin.name)==pin.sha256,"package payload changed");}
    for(const auto& entry:fs::directory_iterator(root)){if(entry.is_directory()){Need(entry.path().filename()==L"results"&&!entry.is_symlink(),"unexpected package directory");}else Need(allowed.count(entry.path().filename().wstring())!=0,"unexpected package file");}
    if(verify_only)return Report("package_verified",false,0);
    NoGame();const auto results=root/L"results";if(!CreateDirectoryW(results.c_str(),nullptr))Need(GetLastError()==ERROR_ALREADY_EXISTS,"results directory");
    const auto attributes=GetFileAttributesW(results.c_str());Need(attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&FILE_ATTRIBUTE_DIRECTORY)&&!(attributes&FILE_ATTRIBUTE_REPARSE_POINT),"plain results directory");
    FILETIME stamp{};GetSystemTimeAsFileTime(&stamp);const auto ticks=(static_cast<std::uint64_t>(stamp.dwHighDateTime)<<32)|stamp.dwLowDateTime;
    const auto directory=results/(std::to_wstring(ticks)+L"-"+std::to_wstring(GetCurrentProcessId()));Need(!!CreateDirectoryW(directory.c_str(),nullptr),"fresh test directory");result_directory=directory;
    ComPtr<IDXGIFactory4> factory;Need(SUCCEEDED(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory))),"adapter factory");std::vector<std::uint64_t> candidates;std::ostringstream inventory;inventory<<"{\"gpu_created\":false,\"sdk_loaded\":false,\"adapters\":[";unsigned count=0;
    for(UINT index=0;;++index){ComPtr<IDXGIAdapter1> adapter;const auto found=factory->EnumAdapters1(index,&adapter);if(found==DXGI_ERROR_NOT_FOUND)break;Need(SUCCEEDED(found),"adapter enumeration");DXGI_ADAPTER_DESC1 desc{};Need(SUCCEEDED(adapter->GetDesc1(&desc)),"adapter metadata");const auto luid=Luid(desc.AdapterLuid);const bool software=(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)!=0;
        inventory<<(count++?",":"")<<"{\"luid\":"<<luid<<",\"vendor_id\":"<<desc.VendorId<<",\"device_id\":"<<desc.DeviceId<<",\"software\":"<<(software?"true":"false")<<"}";
        if(desc.VendorId==0x10de&&!software&&(!requested||requested==luid))candidates.push_back(luid);}
    inventory<<"]}\n";Write(directory/L"adapters.json",inventory.str());
    if(candidates.empty())return Report("no_nvidia_adapter",false,3);if(candidates.size()!=1)return Report("select_nvidia_adapter",false,3);
    for(const auto& pin:PayloadPins){Need(CopyFileW((root/pin.name).c_str(),(directory/pin.name).c_str(),TRUE)!=FALSE,"stage private test payload");leases.push_back(Lease(directory/pin.name));Need(Hash(directory/pin.name)==pin.sha256,"staged test payload changed");}
    const auto code=Probe(directory/L"on12_dlss_gpu.exe",directory,candidates[0]);
    if(code!=0&&code!=3)return Report("failed",false,1,"","native DLSS test failed; inspect logs");
    const auto native=Read(directory/L"dlss-result.private.json");return Report(code==0?"inference_verified":"dlss_unavailable",code==0,code==0?0:3,native);
}
}
int wmain(int argc,wchar_t** argv){try{bool verify=false;std::uint64_t luid=0;
    for(int n=1;n<argc;++n){if(!wcscmp(argv[n],L"--verify-only")&&!verify)verify=true;else if(!wcscmp(argv[n],L"--adapter-luid")&&!luid&&n+1<argc){const auto* text=argv[++n];luid=std::stoull(text);Need(luid&&std::to_wstring(luid)==text,"canonical adapter LUID");}else return 2;}
    Need(!verify||!luid,"verify-only does not select a GPU");return Run(verify,luid);
}catch(const std::exception& error){try{return Report("failed",false,1,"",error.what());}catch(...){std::fputs("DLSS test failed; retain diagnostics.\n",stderr);return 1;}}}
