#pragma once
// DXBC container checksum for the WePlay product build of D3D9On12.
//
// D3D12 accepts DXBC shader bytecode only with a valid container checksum in
// header bytes 4..19. D3D9On12 normally fills it through an OS callback or the
// dxbcSigner.dll redistributable. The WePlay product runtime ships without that
// DLL (docs/ON12-PRODUCT-INTEGRATION.md) and computes the checksum here.
//
// The checksum is MD5 (RFC 1321 transform and initial state) over the container
// after its 20-byte header (magic + checksum), with a DXBC-specific final block:
// the message length in bits is stored as a 32-bit word at the start of the last
// block and (bits >> 2) | 1 at its end, instead of MD5's 64-bit length trailer.
// Verified against compiler-signed shaders and dxbcSigner.dll output
// (on12_dxbc_checksum_fixture.cpp).
#include <cstdint>
#include <cstring>

namespace WePlayDxbc {
inline std::uint32_t Rotate(std::uint32_t value, int bits) { return (value << bits) | (value >> (32 - bits)); }

inline void Transform(std::uint32_t state[4], const unsigned char block[64]) {
    static constexpr std::uint32_t K[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    static constexpr int S[64] = {
        7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
        5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
        4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
        6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
    std::uint32_t m[16];
    for (int i = 0; i < 16; ++i)
        m[i] = std::uint32_t(block[i * 4]) | std::uint32_t(block[i * 4 + 1]) << 8
             | std::uint32_t(block[i * 4 + 2]) << 16 | std::uint32_t(block[i * 4 + 3]) << 24;
    std::uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    for (int i = 0; i < 64; ++i) {
        std::uint32_t f; int g;
        if (i < 16) { f = (b & c) | (~b & d); g = i; }
        else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
        else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; }
        else { f = c ^ (b | ~d); g = (7 * i) & 15; }
        const std::uint32_t next = d; d = c; c = b;
        b = b + Rotate(a + f + K[i] + m[g], S[i]); a = next;
    }
    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
}

inline void Store(unsigned char* at, std::uint32_t value) {
    at[0] = static_cast<unsigned char>(value); at[1] = static_cast<unsigned char>(value >> 8);
    at[2] = static_cast<unsigned char>(value >> 16); at[3] = static_cast<unsigned char>(value >> 24);
}

// Computes the checksum of data[20..size) into checksum[4].
inline void Checksum(const unsigned char* data, std::uint32_t size, std::uint32_t checksum[4]) {
    std::uint32_t state[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    const unsigned char* message = data + 20;
    const std::uint32_t length = size - 20, bits = length * 8;
    std::uint32_t done = 0;
    for (; length - done >= 64; done += 64) Transform(state, message + done);
    const std::uint32_t rest = length - done;
    unsigned char block[64];
    if (rest < 56) {
        std::memset(block, 0, sizeof(block));
        Store(block, bits);
        std::memcpy(block + 4, message + done, rest);
        block[4 + rest] = 0x80;
        Store(block + 60, (bits >> 2) | 1);
        Transform(state, block);
    } else {
        std::memset(block, 0, sizeof(block));
        std::memcpy(block, message + done, rest);
        block[rest] = 0x80;
        Transform(state, block);
        std::memset(block, 0, sizeof(block));
        Store(block, bits);
        Store(block + 60, (bits >> 2) | 1);
        Transform(state, block);
    }
    std::memcpy(checksum, state, sizeof(state));
}

// Same contract as dxbcSigner's SignDxbc: validates the container header and
// writes the checksum in place. Returns 0 (S_OK) or 0x80070057 (E_INVALIDARG).
inline long Sign(unsigned char* data, std::uint32_t size) {
    constexpr long InvalidArgument = static_cast<long>(0x80070057L);
    if (!data || size < 32 || std::memcmp(data, "DXBC", 4)) return InvalidArgument;
    std::uint32_t declared = 0;
    std::memcpy(&declared, data + 24, 4);
    if (declared != size) return InvalidArgument;
    std::uint32_t checksum[4];
    Checksum(data, size, checksum);
    for (int i = 0; i < 4; ++i) Store(data + 4 + i * 4, checksum[i]);
    return 0;
}
}
