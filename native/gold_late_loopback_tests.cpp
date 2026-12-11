// A plain Gold start takes the loopback slot after its guard started (late room bind) and gives it back.
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <cstdio>
extern "C" __declspec(dllimport) bool __cdecl S7TestInstallGuard();
extern "C" __declspec(dllimport) bool __cdecl S7TestGoldLoopback(unsigned int);
extern "C" __declspec(dllimport) bool __cdecl S7TestLateGoldLoopback(unsigned int);
namespace {
unsigned long BoundAddress() {
    SOCKET udp=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    sockaddr_in local{};local.sin_family=AF_INET;local.sin_addr.s_addr=htonl(INADDR_ANY);int size=sizeof(local);
    unsigned long address=0;
    if(udp!=INVALID_SOCKET && !bind(udp,reinterpret_cast<sockaddr*>(&local),sizeof(local))
        && !getsockname(udp,reinterpret_cast<sockaddr*>(&local),&size))address=ntohl(local.sin_addr.s_addr);
    if(udp!=INVALID_SOCKET)closesocket(udp);
    return address;
}
}
int main() {
    WSADATA data{};if(WSAStartup(MAKEWORD(2,2),&data))return 1;
    // Before the guard started the startup path is the only one; releasing without a late bind never works.
    if(S7TestLateGoldLoopback(2) || !S7TestInstallGuard() || S7TestLateGoldLoopback(0))return 2;
    if(BoundAddress()!=0x7f000001u)return 3;
    if(S7TestLateGoldLoopback(1) || S7TestLateGoldLoopback(10))return 4;
    if(!S7TestLateGoldLoopback(2) || BoundAddress()!=0x7f000002u)return 5;
    // Once only: neither a second late slot nor the startup slot may replace it.
    if(S7TestLateGoldLoopback(3) || S7TestLateGoldLoopback(2) || S7TestGoldLoopback(3))return 6;
    if(!S7TestLateGoldLoopback(0) || BoundAddress()!=0x7f000001u || S7TestLateGoldLoopback(0))return 7;
    if(!S7TestLateGoldLoopback(3) || BoundAddress()!=0x7f000003u || !S7TestLateGoldLoopback(0))return 8;
    WSACleanup();std::puts("Gold late loopback slot: taken after the guard started, once only, released exactly once.");return 0;
}
