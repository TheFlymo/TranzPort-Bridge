#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace tranzport {

constexpr std::size_t ump_words(std::uint32_t first)
{
    // UMP length in 32-bit words, indexed by the message type nibble.
    constexpr std::size_t lengths[] = {1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4};
    return lengths[first >> 28];
}

struct Ump {
    std::uint32_t first;
    std::uint32_t second;
};

class UmpFeedback {
public:
    template <class Feedback>
    void consume(Ump message, Feedback &feedback)
    {
        const auto first = message.first;
        if ((first & 0x0f000000U) != 0)
            return; // The dedicated MIDI 1.0 connection uses group 0.
        if ((first >> 16) == 0x2090) {
            feedback.note((first >> 8) & 0xff, first & 0xff);
            return;
        }
        if ((first >> 28) != 3)
            return;

        const auto framing = (first >> 20) & 0xf;
        const auto count = (first >> 16) & 0xf;
        if (framing > 3 || count > 6) {
            size_ = 0;
            active_ = false;
            return;
        }
        if (framing < 2) {
            size_ = 0;
            active_ = true;
        }
        if (!active_)
            return;
        if (size_ + count > payload_.size()) {
            size_ = 0;
            active_ = false;
            return;
        }

        const auto byte = [](std::uint32_t value, unsigned shift) {
            return static_cast<unsigned char>(value >> shift);
        };
        const unsigned char bytes[] = {
            byte(first, 8), byte(first, 0), byte(message.second, 24),
            byte(message.second, 16), byte(message.second, 8), byte(message.second, 0),
        };
        for (unsigned i = 0; i < count; ++i)
            payload_[size_++] = bytes[i];

        if (framing == 0 || framing == 3) {
            feedback.lcd(payload_.data(), size_);
            active_ = false;
        }
    }

private:
    // Five header bytes, one offset byte, and at most 40 characters.
    std::array<unsigned char, 46> payload_{};
    std::size_t size_ = 0;
    bool active_ = false;
};

} // namespace tranzport
