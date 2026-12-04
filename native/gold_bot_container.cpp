// Private Gold fixture. The pin is generated for one existing sandbox.
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <sddl.h>
#include <array>
#include <cstddef>
#include <vector>

#include "gold-bot-container.private.h"

namespace {
struct Handle {
    HANDLE value{};
    ~Handle() { if (value) CloseHandle(value); }
};
struct Socket {
    SOCKET value{INVALID_SOCKET};
    ~Socket() { if (value != INVALID_SOCKET) closesocket(value); }
};

bool Token(HANDLE handle, TOKEN_INFORMATION_CLASS field, std::vector<unsigned char>& data) {
    DWORD size = 0;
    if (GetTokenInformation(handle,field,nullptr,0,&size)
        || GetLastError() != ERROR_INSUFFICIENT_BUFFER || !size || size > 16384) return false;
    data.resize(size);
    return GetTokenInformation(handle,field,data.data(),size,&size) != FALSE;
}

bool Matches(PSID actual, const wchar_t* expected) {
    PSID pin = nullptr;
    if (!actual || !IsValidSid(actual) || !ConvertStringSidToSidW(expected,&pin)) return false;
    const bool equal = EqualSid(actual,pin) != FALSE;
    LocalFree(pin);
    return equal;
}

bool ContainerMatches() {
    Handle token;
    if (!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token.value)) return false;
    DWORD contained = 0, size = 0;
    if (!GetTokenInformation(token.value,TokenIsAppContainer,&contained,sizeof(contained),&size)
        || contained != 1) return false;
    std::vector<unsigned char> container, capabilities;
    if (!Token(token.value,TokenAppContainerSid,container)
        || !Token(token.value,TokenCapabilities,capabilities)) return false;
    const auto* identity = reinterpret_cast<const TOKEN_APPCONTAINER_INFORMATION*>(container.data());
    const auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(capabilities.data());
    constexpr size_t count = sizeof(GoldBotCapabilities)/sizeof(GoldBotCapabilities[0]);
    if (!Matches(identity->TokenAppContainer,GoldBotContainer) || groups->GroupCount != count
        || capabilities.size() < offsetof(TOKEN_GROUPS,Groups)+count*sizeof(SID_AND_ATTRIBUTES)) return false;
    std::array<bool,count> seen{};
    for (DWORD i=0; i<groups->GroupCount; ++i) {
        const auto sid=groups->Groups[i].Sid;
        if (!IsValidSid(sid) || IsWellKnownSid(sid,WinCapabilityInternetClientSid)
            || IsWellKnownSid(sid,WinCapabilityInternetClientServerSid)
            || IsWellKnownSid(sid,WinCapabilityPrivateNetworkClientServerSid)) return false;
        size_t j=0;
        while (j<count && !Matches(sid,GoldBotCapabilities[j])) ++j;
        if (j==count || seen[j]) return false;
        seen[j]=true;
    }
    return true;
}

DWORD Failure(DWORD test, DWORD step, int error = 0) {
    return 0xe3000000u | (test<<20) | (step<<16) | (static_cast<DWORD>(error)&0xffffu);
}

DWORD DeniedLoopback(int family, bool datagram, DWORD test) {
    const int type=datagram ? SOCK_DGRAM : SOCK_STREAM;
    Socket receiver{socket(family,type,0)}, sender{socket(family,type,0)};
    if (receiver.value==INVALID_SOCKET || sender.value==INVALID_SOCKET) return Failure(test,1,WSAGetLastError());
    sockaddr_storage address{};
    int size = 0;
    if (family==AF_INET) {
        auto* ip=reinterpret_cast<sockaddr_in*>(&address);
        ip->sin_family=AF_INET;
        ip->sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        size=sizeof(*ip);
    } else {
        auto* ip=reinterpret_cast<sockaddr_in6*>(&address);
        ip->sin6_family=AF_INET6;
        ip->sin6_addr=in6addr_loopback;
        size=sizeof(*ip);
    }
    auto* target=reinterpret_cast<sockaddr*>(&address);
    if (bind(receiver.value,target,size) || getsockname(receiver.value,target,&size)) return Failure(test,2,WSAGetLastError());
    if (!datagram) {
        if (listen(receiver.value,1)) return Failure(test,3,WSAGetLastError());
        if (connect(sender.value,target,size)!=SOCKET_ERROR) return Failure(test,4);
        const int error=WSAGetLastError();
        return error==WSAEACCES ? 0 : Failure(test,4,error);
    }
    const int sent=sendto(sender.value,"x",1,0,target,size);
    if (sent!=1 && (sent!=SOCKET_ERROR || WSAGetLastError()!=WSAEACCES)) return Failure(test,5,WSAGetLastError());
    fd_set read;
    FD_ZERO(&read);
    FD_SET(receiver.value,&read);
    timeval wait{0,200000};
    const int ready=select(0,&read,nullptr,nullptr,&wait);
    return ready==0 ? 0 : Failure(test,6,ready==SOCKET_ERROR ? WSAGetLastError() : 0);
}
}

DWORD GoldBotContainerFailure() {
    if (!ContainerMatches()) return Failure(0,1);
    WSADATA data{};
    const int startup=WSAStartup(MAKEWORD(2,2),&data);
    if (startup) return Failure(0,2,startup);
    DWORD failure=DeniedLoopback(AF_INET,false,1);
    if (!failure) failure=DeniedLoopback(AF_INET6,false,2);
    if (!failure) failure=DeniedLoopback(AF_INET,true,3);
    if (!failure) failure=DeniedLoopback(AF_INET6,true,4);
    WSACleanup();
    return failure;
}
