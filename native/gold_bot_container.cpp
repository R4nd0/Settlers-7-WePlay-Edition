// Private Gold fixture. The pin names the network-denied lab AppContainer.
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

// A plain AppContainer without network capabilities may still connect to a
// listener in its own process over loopback; Windows blocks every other
// destination. Confirm that Windows refuses TCP connections leaving the
// process to public (documentation) and private IPv4 and IPv6 addresses. A
// refused UDP send still reports success, so UDP is not probed here; the
// in-process offline network guard covers it as for every Gold start. The
// sockets are non-blocking; a refused TCP attempt completes with WSAEACCES
// within three seconds, while an allowed one stays pending or connects.
DWORD DeniedOutside(int family, bool datagram, const char* text, DWORD test) {
    Socket sender{socket(family,datagram ? SOCK_DGRAM : SOCK_STREAM,0)};
    if (sender.value==INVALID_SOCKET) return Failure(test,1,WSAGetLastError());
    u_long nonblocking=1;
    if (ioctlsocket(sender.value,FIONBIO,&nonblocking)) return Failure(test,2,WSAGetLastError());
    sockaddr_storage address{};
    int size = 0;
    if (family==AF_INET) {
        auto* ip=reinterpret_cast<sockaddr_in*>(&address);
        ip->sin_family=AF_INET;
        ip->sin_port=htons(9);
        if (inet_pton(AF_INET,text,&ip->sin_addr)!=1) return Failure(test,3);
        size=sizeof(*ip);
    } else {
        auto* ip=reinterpret_cast<sockaddr_in6*>(&address);
        ip->sin6_family=AF_INET6;
        ip->sin6_port=htons(9);
        if (inet_pton(AF_INET6,text,&ip->sin6_addr)!=1) return Failure(test,3);
        size=sizeof(*ip);
    }
    const auto* target=reinterpret_cast<const sockaddr*>(&address);
    const int result=datagram ? sendto(sender.value,"x",1,0,target,size) : connect(sender.value,target,size);
    if (result!=SOCKET_ERROR) return Failure(test,4);
    int error=WSAGetLastError();
    if (!datagram && error==WSAEWOULDBLOCK) {
        // Windows reports the refusal when the pending connect completes.
        fd_set written, failed;
        FD_ZERO(&written);
        FD_ZERO(&failed);
        FD_SET(sender.value,&written);
        FD_SET(sender.value,&failed);
        timeval wait{3,0};
        const int ready=select(0,nullptr,&written,&failed,&wait);
        if (ready<=0) return Failure(test,6,ready==0 ? WSAEWOULDBLOCK : WSAGetLastError());
        if (FD_ISSET(sender.value,&written) && !FD_ISSET(sender.value,&failed)) return Failure(test,7);
        int length=sizeof(error);
        if (getsockopt(sender.value,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&error),&length))
            return Failure(test,8,WSAGetLastError());
    }
    // Without an IPv6 route nothing can leave either; IPv4 must be refused by Windows.
    if (error==WSAEACCES || (family==AF_INET6 && (error==WSAENETUNREACH || error==WSAEHOSTUNREACH))) return 0;
    return Failure(test,5,error);
}
}

DWORD GoldBotContainerFailure() {
    if (!ContainerMatches()) return Failure(0,1);
    WSADATA data{};
    const int startup=WSAStartup(MAKEWORD(2,2),&data);
    if (startup) return Failure(0,2,startup);
    DWORD failure=DeniedOutside(AF_INET,false,"192.0.2.1",1);
    if (!failure) failure=DeniedOutside(AF_INET6,false,"2001:db8::1",2);
    if (!failure) failure=DeniedOutside(AF_INET6,false,"fd00::1",3);
    if (!failure) failure=DeniedOutside(AF_INET,false,"10.255.255.1",4);
    WSACleanup();
    return failure;
}
