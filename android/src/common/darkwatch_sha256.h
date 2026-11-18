// SHA-256 (FIPS 180-4), small header-only implementation shared by the Darkwatch hooks that
// used BCrypt on Windows (shader_preparation.cpp, character_content.cpp). No NDK crypto
// dependency: the NDK ships no OpenSSL/BoringSSL headers to link against, and the SDK's own
// crypto (kernel/crypto.h) is SHA-1 only. Verified against sha256sum (see analysis/hooks-port.md).
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace darkwatch {

namespace sha256_detail {

inline constexpr std::array<uint32_t, 64> kRoundConstants = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

inline uint32_t RotateRight(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

inline void Block(const uint8_t* p, std::array<uint32_t, 8>& state) {
    std::array<uint32_t, 64> w{};
    for (int i = 0; i < 16; ++i)
        w[i] = (uint32_t(p[i * 4]) << 24) | (uint32_t(p[i * 4 + 1]) << 16) | (uint32_t(p[i * 4 + 2]) << 8) |
               uint32_t(p[i * 4 + 3]);
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = RotateRight(w[i - 15], 7) ^ RotateRight(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = RotateRight(w[i - 2], 17) ^ RotateRight(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
    for (int i = 0; i < 64; ++i) {
        uint32_t s1 = RotateRight(e, 6) ^ RotateRight(e, 11) ^ RotateRight(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = h + s1 + ch + kRoundConstants[i] + w[i];
        uint32_t s0 = RotateRight(a, 2) ^ RotateRight(a, 13) ^ RotateRight(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = s0 + maj;
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    state[4] += e; state[5] += f; state[6] += g; state[7] += h;
}

}  // namespace sha256_detail

// SHA-256 of data as 64 lowercase hex digits; empty on a >4 GiB input (the callers' old BCrypt
// limit, kept so oversized reads still fail closed instead of hashing a prefix).
inline std::string Sha256Hex(const void* data, size_t size) {
    if (size > UINT32_MAX) return {};
    std::array<uint32_t, 8> state = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                                     0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    const auto* p = static_cast<const uint8_t*>(data);
    size_t done = 0;
    while (done + 64 <= size) {
        sha256_detail::Block(p + done, state);
        done += 64;
    }
    std::array<uint8_t, 128> tail{};
    size_t left = size - done;
    std::memcpy(tail.data(), p + done, left);
    tail[left] = 0x80;
    size_t tail_blocks = (left + 9 + 63) / 64;
    uint64_t bits = uint64_t(size) * 8;
    for (int i = 0; i < 8; ++i) tail[tail_blocks * 64 - 1 - i] = uint8_t(bits >> (8 * i));
    for (size_t i = 0; i < tail_blocks; ++i) sha256_detail::Block(tail.data() + i * 64, state);
    std::string result;
    constexpr char digits[] = "0123456789abcdef";
    for (uint32_t word : state)
        for (int shift = 28; shift >= 0; shift -= 4) result += digits[(word >> shift) & 15];
    return result;
}

inline std::string Sha256Hex(std::string_view text) { return Sha256Hex(text.data(), text.size()); }

// Streaming form for files too large to hold in memory (the multi-GB .pck archives in
// character_content.cpp): same digest as Sha256Hex, fed in chunks.
class Sha256 {
public:
    Sha256() = default;
    void Update(const void* data, size_t size) {
        bytes_ += size;
        const auto* p = static_cast<const uint8_t*>(data);
        if (!buffered_.empty()) {
            size_t need = 64 - buffered_.size();
            size_t take = size < need ? size : need;
            buffered_.insert(buffered_.end(), p, p + take);
            p += take;
            size -= take;
            if (buffered_.size() == 64) {
                sha256_detail::Block(buffered_.data(), state_);
                buffered_.clear();
            }
        }
        while (size >= 64) {
            sha256_detail::Block(p, state_);
            p += 64;
            size -= 64;
        }
        if (size) buffered_.insert(buffered_.end(), p, p + size);
    }
    std::string Finish() {
        // Pad the buffered tail exactly like Sha256Hex does (buffered_ is < 64 bytes).
        std::array<uint8_t, 128> tail{};
        std::memcpy(tail.data(), buffered_.data(), buffered_.size());
        tail[buffered_.size()] = 0x80;
        size_t tail_blocks = (buffered_.size() + 9 + 63) / 64;
        uint64_t bits = bytes_ * 8;
        for (int i = 0; i < 8; ++i) tail[tail_blocks * 64 - 1 - i] = uint8_t(bits >> (8 * i));
        for (size_t i = 0; i < tail_blocks; ++i) sha256_detail::Block(tail.data() + i * 64, state_);
        std::string result;
        constexpr char digits[] = "0123456789abcdef";
        for (uint32_t word : state_)
            for (int shift = 28; shift >= 0; shift -= 4) result += digits[(word >> shift) & 15];
        return result;
    }

private:
    std::array<uint32_t, 8> state_ = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                                      0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    std::vector<uint8_t> buffered_;
    uint64_t bytes_ = 0;
};

}  // namespace darkwatch
