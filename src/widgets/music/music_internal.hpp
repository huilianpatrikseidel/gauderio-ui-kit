#pragma once

#include <cstdint>
#include <string>

namespace gauderio::ui::detail {

[[nodiscard]] inline std::string midiNoteToName(uint8_t note) {
    static constexpr const char* kNames[12] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    const int oct = static_cast<int>(note / 12) - 1;
    return std::string(kNames[note % 12]) + std::to_string(oct);
}

} // namespace gauderio::ui::detail
