#pragma once

#include <cstdint>

namespace kitterm {

struct Color {
    std::uint8_t r { 241 };
    std::uint8_t g { 245 };
    std::uint8_t b { 249 };
    std::uint8_t a { 255 };

    bool operator==(const Color&) const = default;
};

struct TerminalCell {
    char ch { ' ' };
    std::uint32_t cp { ' ' };
    Color fg { 241, 245, 249, 255 };
    Color bg { 0, 0, 0, 0 };
    bool hasBg { false };
    bool inverse { false };
};

} // namespace kitterm
