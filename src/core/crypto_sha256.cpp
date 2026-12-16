#include "guik/core/crypto_sha256.hpp"

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace gauderio::ui {

namespace {

constexpr uint32_t kRoundConstants[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

inline uint32_t rotr(uint32_t x, uint32_t n) noexcept {
    return (x >> n) | (x << (32u - n));
}

} // namespace

Sha256::Sha256() noexcept {
    reset();
}

void Sha256::reset() noexcept {
    state_[0] = 0x6a09e667u;
    state_[1] = 0xbb67ae85u;
    state_[2] = 0x3c6ef372u;
    state_[3] = 0xa54ff53au;
    state_[4] = 0x510e527fu;
    state_[5] = 0x9b05688cu;
    state_[6] = 0x1f83d9abu;
    state_[7] = 0x5be0cd19u;
    bit_len_ = 0;
    buffer_len_ = 0;
}

void Sha256::transformBlock(const uint8_t block[64]) noexcept {
    uint32_t w[64]{};
    for (int i = 0; i < 16; ++i) {
        const size_t j = static_cast<size_t>(i) * 4u;
        w[i] = (static_cast<uint32_t>(block[j]) << 24) |
               (static_cast<uint32_t>(block[j + 1]) << 16) |
               (static_cast<uint32_t>(block[j + 2]) << 8) |
               static_cast<uint32_t>(block[j + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        const uint32_t s0 = rotr(w[i - 15], 7u) ^ rotr(w[i - 15], 18u) ^ (w[i - 15] >> 3);
        const uint32_t s1 = rotr(w[i - 2], 17u) ^ rotr(w[i - 2], 19u) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
    uint32_t e = state_[4], f = state_[5], g = state_[6], h = state_[7];

    for (int i = 0; i < 64; ++i) {
        const uint32_t s1 = rotr(e, 6u) ^ rotr(e, 11u) ^ rotr(e, 25u);
        const uint32_t ch = (e & f) ^ ((~e) & g);
        const uint32_t temp1 = h + s1 + ch + kRoundConstants[i] + w[i];
        const uint32_t s0 = rotr(a, 2u) ^ rotr(a, 13u) ^ rotr(a, 22u);
        const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t temp2 = s0 + maj;

        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    state_[0] += a;
    state_[1] += b;
    state_[2] += c;
    state_[3] += d;
    state_[4] += e;
    state_[5] += f;
    state_[6] += g;
    state_[7] += h;
}

void Sha256::update(std::span<const uint8_t> data) noexcept {
    if (data.empty()) return;
    bit_len_ += static_cast<uint64_t>(data.size()) * 8ull;

    size_t idx = 0;
    if (buffer_len_ > 0) {
        const size_t need = 64u - buffer_len_;
        const size_t take = data.size() < need ? data.size() : need;
        std::memcpy(buffer_ + buffer_len_, data.data(), take);
        buffer_len_ += take;
        idx += take;
        if (buffer_len_ == 64u) {
            transformBlock(buffer_);
            buffer_len_ = 0;
        }
    }

    while (idx + 64u <= data.size()) {
        transformBlock(data.data() + idx);
        idx += 64u;
    }

    if (idx < data.size()) {
        buffer_len_ = data.size() - idx;
        std::memcpy(buffer_, data.data() + idx, buffer_len_);
    }
}

void Sha256::update(std::string_view text) noexcept {
    update(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
}

std::array<uint8_t, 32> Sha256::finalize() noexcept {
    buffer_[buffer_len_++] = 0x80u;
    if (buffer_len_ > 56u) {
        while (buffer_len_ < 64u) buffer_[buffer_len_++] = 0u;
        transformBlock(buffer_);
        buffer_len_ = 0;
    }
    while (buffer_len_ < 56u) buffer_[buffer_len_++] = 0u;

    for (int i = 7; i >= 0; --i) {
        buffer_[buffer_len_++] = static_cast<uint8_t>((bit_len_ >> (i * 8)) & 0xFFu);
    }
    transformBlock(buffer_);

    std::array<uint8_t, 32> out{};
    for (int i = 0; i < 8; ++i) {
        out[static_cast<size_t>(i) * 4u + 0u] = static_cast<uint8_t>((state_[i] >> 24) & 0xFFu);
        out[static_cast<size_t>(i) * 4u + 1u] = static_cast<uint8_t>((state_[i] >> 16) & 0xFFu);
        out[static_cast<size_t>(i) * 4u + 2u] = static_cast<uint8_t>((state_[i] >> 8) & 0xFFu);
        out[static_cast<size_t>(i) * 4u + 3u] = static_cast<uint8_t>(state_[i] & 0xFFu);
    }
    reset();
    return out;
}

std::string Sha256::finalizeHex() {
    static constexpr char kHex[] = "0123456789abcdef";
    const auto digest = finalize();
    std::string hex;
    hex.reserve(64);
    for (uint8_t b : digest) {
        hex.push_back(kHex[(b >> 4) & 0x0Fu]);
        hex.push_back(kHex[b & 0x0Fu]);
    }
    return hex;
}

std::string sha256Hex(std::span<const uint8_t> data) {
    Sha256 h;
    h.update(data);
    return h.finalizeHex();
}

std::string sha256Hex(std::string_view text) {
    Sha256 h;
    h.update(text);
    return h.finalizeHex();
}

std::string sha256File(const std::string& utf8_path, const CancellationToken* cancel) {
    if (utf8_path.empty()) return {};
    const std::filesystem::path fspath(std::u8string_view(
        reinterpret_cast<const char8_t*>(utf8_path.data()), utf8_path.size()));
    std::ifstream ifs(fspath, std::ios::binary);
    if (!ifs.is_open()) return {};

    Sha256 hasher;
    std::vector<uint8_t> buf(65536u);
    while (ifs.good()) {
        if (cancel && cancel->isCancelled()) return {};
        ifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        const std::streamsize got = ifs.gcount();
        if (got > 0) {
            hasher.update(std::span<const uint8_t>(buf.data(), static_cast<size_t>(got)));
        }
    }
    if (ifs.bad()) return {};
    return hasher.finalizeHex();
}

} // namespace gauderio::ui
