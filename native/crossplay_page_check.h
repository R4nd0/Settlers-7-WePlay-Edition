#pragma once
#include <windows.h>
#include <psapi.h>
#include <cstddef>
#include <cstdint>
// VirtualQuery walks the whole region behind an address: 25 us in the game's code, 600 us in a 256 MB heap block. The
// adapter checks about a hundred addresses for every kilobyte of a transferred save, so its 20 ms timer never ended in
// time and the game drew no frame any more (lab run 12). This asks for the pages themselves, about 1 us each.
namespace CrossplayPages {
// True: every page of the range is in memory right now and may be read. False says nothing (paged out, guarded, many
// pages): the caller then asks VirtualQuery as before.
inline bool Present(const void* pointer,size_t size){
    constexpr size_t Page=4096,Most=16;
    const uintptr_t at=reinterpret_cast<uintptr_t>(pointer);
    if(!at || !size || at+size<at)return false;
    const uintptr_t first=at&~static_cast<uintptr_t>(Page-1);
    const size_t count=(at+size-1-first)/Page+1;
    if(count>Most)return false;
    const DWORD error=GetLastError();
    PSAPI_WORKING_SET_EX_INFORMATION pages[Most]{};
    for(size_t i=0;i<count;++i)pages[i].VirtualAddress=reinterpret_cast<void*>(first+i*Page);
    bool good=K32QueryWorkingSetEx(GetCurrentProcess(),pages,static_cast<DWORD>(count*sizeof(pages[0])))!=FALSE;
    for(size_t i=0;good && i<count;++i){
        const auto& page=pages[i].VirtualAttributes;
        const DWORD access=static_cast<DWORD>(page.Win32Protection);  // with PAGE_GUARD and other modifiers: not equal
        good=page.Valid && (access==PAGE_READONLY || access==PAGE_READWRITE || access==PAGE_WRITECOPY
            || access==PAGE_EXECUTE_READ || access==PAGE_EXECUTE_READWRITE || access==PAGE_EXECUTE_WRITECOPY);
    }
    SetLastError(error);
    return good;
}
}
