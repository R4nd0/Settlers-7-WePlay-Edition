#pragma once
#include <windows.h>
#include <intrin.h>
#include <cstdint>
#include <cstring>
// Reads game memory inside the simulation. Detail::Readable asks Windows before every read, 0.4 to 0.9 us each; one
// comparison of two bookings reads about 150 words, a turn makes about 140 comparisons (docs/CORE-PERFORMANCE.md). Here
// the read itself is tried, and a page that cannot be read answers false as before.
// Not for stack addresses that are not known to be in use: touching a guard page uses it up.
namespace CrossplayGuardedRead {
inline int Filter(DWORD code){
 return code==EXCEPTION_ACCESS_VIOLATION || code==EXCEPTION_GUARD_PAGE || code==EXCEPTION_IN_PAGE_ERROR?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH;
}
inline bool Word(uintptr_t at,uint32_t& value){
 if(at<0x10000 || at>UINT32_MAX-3)return false;
 __try{value=*reinterpret_cast<const volatile uint32_t*>(at);return true;}
 __except(Filter(GetExceptionCode())){return false;}
}
// False may leave a part of the bytes in output.
inline bool Copy(void* output,uintptr_t at,size_t size){
 if(at<0x10000 || !size || at+size<at)return false;
 __try{memcpy(output,reinterpret_cast<const void*>(at),size);return true;}
 __except(Filter(GetExceptionCode())){return false;}
}
// True: every page of the range could be read. One byte per page and the last one are read, nothing is copied.
inline bool Touch(uintptr_t at,size_t size){
 if(at<0x10000 || !size || at+size<at)return false;
 const uintptr_t last=at+size-1;
 __try{
  for(uintptr_t page=at;;){
   (void)*reinterpret_cast<const volatile unsigned char*>(page);
   const uintptr_t next=(page|4095u)+1;if(!next || next>last)break;page=next;
  }
  (void)*reinterpret_cast<const volatile unsigned char*>(last);return true;
 }
 __except(Filter(GetExceptionCode())){return false;}
}
inline bool Touch(const void* at,size_t size){return Touch(reinterpret_cast<uintptr_t>(at),size);}
// The same for memory that is written next: an atomic "or 0" per page changes no byte, a page that refuses writing answers false.
inline bool TouchWrite(uintptr_t at,size_t size){
 if(at<0x10000 || !size || at+size<at)return false;
 const uintptr_t last=at+size-1;
 __try{
  for(uintptr_t page=at;;){
   _InterlockedOr8(reinterpret_cast<volatile char*>(page),0);
   const uintptr_t next=(page|4095u)+1;if(!next || next>last)break;page=next;
  }
  _InterlockedOr8(reinterpret_cast<volatile char*>(last),0);return true;
 }
 __except(Filter(GetExceptionCode())){return false;}
}
inline bool TouchWrite(const void* at,size_t size){return TouchWrite(reinterpret_cast<uintptr_t>(at),size);}
}
