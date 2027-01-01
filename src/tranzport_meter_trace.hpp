#pragma once

#include "tranzport_midi_output.hpp"

#include <array>
#include <chrono>
#include <cstdio>

namespace tranzport {

// Optional diagnostic sink; normal feedback still goes through Feedback.
class MeterTrace {
public:
    MeterTrace(Feedback &feedback, bool enabled)
        : feedback_(feedback), enabled_(enabled)
    {
        reset_midi();
        reset_usb();
    }

    void note(unsigned note, unsigned velocity) { feedback_.note(note, velocity); }

    void lcd(const unsigned char *payload, std::size_t size)
    {
        // Feedback validates the complete frame, offset, and length first.
        if (feedback_.lcd(payload, size) && enabled_)
            update("MIDI", midi_, payload[5], payload + 6, size - 6);
    }

    void usb_sent(const OutputReport &packet)
    {
        if (enabled_ && packet[1] == 1)
            update("USB", usb_, 4 * packet[2], packet.data() + 3, 4);
    }

    void reset_midi() { midi_.fill(unseen); }
    void reset_usb() { usb_.fill(unseen); }

private:
    // The native surface uses six character positions starting at row 2, column 1.
    static constexpr unsigned first = 20, count = 6;
    static constexpr unsigned char unseen = 0xff;
    using Meter = std::array<unsigned char, count>;
    using Clock = std::chrono::steady_clock;
    Feedback &feedback_;
    bool enabled_;
    const Clock::time_point start_ = Clock::now();
    Meter midi_{}, usb_{};

    void update(const char *side, Meter &meter, std::size_t start,
                const unsigned char *bytes, std::size_t size) const
    {
        bool changed = false;
        for (std::size_t i = 0; i < size; ++i) {
            const auto position = start + i;
            if (position >= first && position < first + count && meter[position - first] != bytes[i]) {
                meter[position - first] = bytes[i];
                changed = true;
            }
        }
        if (!changed)
            return;
        const auto elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start_);
        std::fprintf(stderr, "+%.1f ms %s meter [20–25]:", elapsed.count(), side);
        for (const auto value : meter) {
            if (value == unseen)
                std::fputs(" --", stderr);
            else
                std::fprintf(stderr, " %02X", static_cast<unsigned>(value));
        }
        std::fputc('\n', stderr);
    }
};

} // namespace tranzport
