#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

// Some maps (Twin Peaks, Throne of Tandria) set one flag of the setup root in the host's map screen. The room
// configuration does not carry it (646d1d7 took it over for Gold hosts only), so a guest keeps the value of its own menu and its root can never equal the
// host's (rooms ended about 1.5 s after START, field dev.24, 2026-12-22). The flag also decides whether closed seats
// are listed, so its byte cannot be compared alone. A guest therefore tries both values and keeps the one whose whole
// root has the digest the host announced; the stream is still compared byte for byte afterwards.
namespace CrossplayRoomRootFlag {
constexpr size_t DigestAt=60,DigestBytes=32;

// set(value) writes the flag, capture(bytes) serializes the own root, hash(bytes, digest) is the root digest.
// False without a match; the flag is then back at its first value.
template<class Digest,class Set,class Capture,class Hash>
bool Adopt(const std::vector<unsigned char>& frame,unsigned current,Set set,Capture capture,Hash hash) {
    if(frame.size()<DigestAt+DigestBytes || current>1)return false;
    for(const unsigned value:{current,1u-current}) {
        std::vector<unsigned char> own;
        Digest digest{};
        if(!set(value) || !capture(own) || !hash(own,digest)) {set(current);return false;}
        if(digest.size()==DigestBytes && std::equal(digest.begin(),digest.end(),frame.begin()+DigestAt))return true;
    }
    set(current);
    return false;
}
}
