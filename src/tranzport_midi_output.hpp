#pragma once

#include "tranzport_output.hpp"

#include <cstddef>

namespace tranzport {

class Feedback {
public:
    void clear()
    {
        for (std::size_t id = 0; id < lamps_.size(); ++id)
            lamps_[id].want({0, 0, static_cast<unsigned char>(id), 0, 0, 0, 0, 0});
        screen_.fill(' ');
        for (std::size_t cell = 0; cell < cells_.size(); ++cell)
            cells_[cell].want({0, 1, static_cast<unsigned char>(cell), ' ', ' ', ' ', ' ', 0});
    }

    void note(unsigned note, unsigned velocity)
    {
        if (velocity != 0 && velocity != 0x7f)
            return;
        constexpr unsigned notes[] = {0x5f, 0x00, 0x10, 0x08, 0x73, 0x56};
        for (std::size_t id = 0; id < led_count; ++id) {
            if (notes[id] == note) {
                lamps_[id].want({0, 0, static_cast<unsigned char>(id),
                                 static_cast<unsigned char>(velocity != 0), 0, 0, 0, 0});
                return;
            }
        }
    }

    bool lcd(const unsigned char *payload, std::size_t size)
    {
        constexpr unsigned char header[] = {0, 1, 0x40, 0x10, 0};
        constexpr std::size_t text_start = sizeof header + 1;
        if (size <= text_start)
            return false;
        for (std::size_t i = 0; i < sizeof header; ++i)
            if (payload[i] != header[i])
                return false;

        const std::size_t start = payload[sizeof header];
        const std::size_t length = size - text_start;
        if (start >= screen_.size() || length > screen_.size() - start)
            return false;
        for (std::size_t i = 0; i < length; ++i)
            if (payload[text_start + i] >= 0x80)
                return false;

        for (std::size_t i = 0; i < length; ++i) {
            const auto byte = payload[text_start + i];
            // Native TranzPort meters use custom glyphs 0x00–0x07.
            // Zero is a display byte, not a string terminator.
            screen_[start + i] = byte <= 0x07 || (byte >= 0x20 && byte <= 0x7e) ? byte : ' ';
        }
        for (std::size_t cell = start / 4; cell <= (start + length - 1) / 4; ++cell) {
            cells_[cell].want({0, 1, static_cast<unsigned char>(cell), screen_[4 * cell],
                               screen_[4 * cell + 1], screen_[4 * cell + 2], screen_[4 * cell + 3], 0});
        }
        return true;
    }

    void invalidate()
    {
        for (auto &lamp : lamps_)
            lamp.known_sent = false;
        for (auto &cell : cells_)
            cell.known_sent = false;
    }

    bool next(OutputReport &packet) const
    {
        for (const auto &lamp : lamps_)
            if (lamp.pending()) {
                packet = lamp.desired;
                return true;
            }
        for (const auto &cell : cells_)
            if (cell.pending()) {
                packet = cell.desired;
                return true;
            }
        return false;
    }

    void sent(const OutputReport &packet)
    {
        const auto address = packet[2];
        if (packet[1] == 0 && address < lamps_.size())
            lamps_[address].record(packet);
        if (packet[1] == 1 && address < cells_.size())
            cells_[address].record(packet);
    }

private:
    struct Slot {
        OutputReport desired{}, delivered{};
        bool touched = false, known_sent = false;

        bool pending() const { return touched && (!known_sent || desired != delivered); }
        void want(const OutputReport &packet) { desired = packet; touched = true; }
        void record(const OutputReport &packet) { delivered = packet; known_sent = true; }
    };

    static constexpr std::size_t led_count = 6;
    static constexpr std::size_t cell_count = 10;
    std::array<Slot, led_count> lamps_{};
    std::array<Slot, cell_count> cells_{};
    std::array<unsigned char, cell_count * 4> screen_ = [] {
        std::array<unsigned char, cell_count * 4> screen{};
        screen.fill(' ');
        return screen;
    }();
};

} // namespace tranzport
