#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "guik/core/task_pool.hpp"

namespace gauderio::ui {

/// Incremental FIPS 180-4 SHA-256 hasher (zero external dependencies).
class Sha256 {
public:
    Sha256() noexcept;

    void reset() noexcept;
    void update(std::span<const uint8_t> data) noexcept;
    void update(std::string_view text) noexcept;
    [[nodiscard]] std::array<uint8_t, 32> finalize() noexcept;
    [[nodiscard]] std::string finalizeHex();

private:
    void transformBlock(const uint8_t block[64]) noexcept;

    uint32_t state_[8]{};
    uint64_t bit_len_{0};
    uint8_t buffer_[64]{};
    size_t buffer_len_{0};
};

[[nodiscard]] std::string sha256Hex(std::span<const uint8_t> data);
[[nodiscard]] std::string sha256Hex(std::string_view text);

/// Streams a UTF-8 file path in 64 KiB chunks; returns lowercase 64-char hex or empty string on error/cancel.
[[nodiscard]] std::string sha256File(const std::string& utf8_path, const CancellationToken* cancel = nullptr);

} // namespace gauderio::ui
