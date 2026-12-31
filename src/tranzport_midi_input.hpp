#pragma once

#include "tranzport_input.hpp"

#include <algorithm>

namespace tranzport {

struct ShortMidi {
    unsigned char status, data1, data2;
};

template <class Emit>
void input_to_midi(const Event &event, std::uint32_t &held, bool reverse_jog, Emit emit)
{
    struct Button { std::uint32_t mask; unsigned char note; };
    constexpr std::uint32_t shift = 0x08000000;
    // Native REAPER note mapping; no guesses for unsupported controls.
    constexpr Button buttons[] = {
        {shift, 0x79}, // Shift must be applied before dependent messages.
        {0x00040000, 0x00}, {0x00000400, 0x08}, {0x00400000, 0x10},
        {0x04000000, 0x30}, {0x40000000, 0x31}, {0x80000000, 0x4c},
        {0x00200000, 0x52}, {0x00020000, 0x54}, {0x00000200, 0x55},
        {0x00080000, 0x56}, {0x02000000, 0x57}, {0x20000000, 0x58},
        {0x01000000, 0x5b}, {0x10000000, 0x5c}, {0x00010000, 0x5d},
        {0x00100000, 0x5e}, {0x00000100, 0x5f},
    };

    if (event.kind != Kind::input && event.kind != Kind::offline)
        return;
    const auto next = event.kind == Kind::input ? event.held : 0;
    const auto changed = next ^ held;
    for (const auto &button : buttons) {
        if (changed & button.mask) {
            const auto velocity = static_cast<unsigned char>(next & button.mask ? 0x7f : 0);
            emit({0x90, button.note, velocity});
        }
    }
    held = next;

    if (event.kind != Kind::input)
        return;
    const bool negative = (event.jog < 0) != reverse_jog;
    unsigned remaining = event.jog < 0 ? 0U - static_cast<unsigned>(event.jog)
                                      : static_cast<unsigned>(event.jog);
    while (remaining) {
        const auto step = std::min(remaining, 63U);
        emit({0xb0, 0x3c, static_cast<unsigned char>(step | (negative ? 0x40U : 0))});
        if (next & shift)
            break; // REAPER changes modes once per shifted jog message.
        remaining -= step;
    }
}

} // namespace tranzport
