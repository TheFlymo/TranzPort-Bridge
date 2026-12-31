#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace tranzport {

using OutputReport = std::array<unsigned char, 8>;

inline constexpr std::array<std::string_view, 7> led_names = {
    "Record", "Track Record", "Track Mute", "Track Solo",
    "Any Solo", "Loop", "Punch",
};

inline constexpr std::array<std::string_view, 2> lcd_rows = {
    "TranzPort USB test", "LED/LCD diagnostic",
};
static_assert(lcd_rows[0].size() <= 20 && lcd_rows[1].size() <= 20);

constexpr std::array<OutputReport, led_names.size()> led_reports(bool on)
{
    std::array<OutputReport, led_names.size()> out{};
    for (std::size_t id = 0; id < out.size(); ++id)
        out[id] = {0, 0, static_cast<unsigned char>(id), static_cast<unsigned char>(on), 0, 0, 0, 0};
    return out;
}

constexpr std::array<OutputReport, 10> lcd_test_reports()
{
    std::array<OutputReport, 10> out{};
    for (std::size_t cell = 0; cell < out.size(); ++cell) {
        auto &packet = out[cell];
        packet[1] = 1;
        packet[2] = static_cast<unsigned char>(cell);
        const auto row = lcd_rows[cell / 5];
        for (std::size_t i = 0; i < 4; ++i) {
            const auto column = cell % 5 * 4 + i;
            packet[3 + i] = static_cast<unsigned char>(column < row.size() ? row[column] : ' ');
        }
    }
    return out;
}

} // namespace tranzport
