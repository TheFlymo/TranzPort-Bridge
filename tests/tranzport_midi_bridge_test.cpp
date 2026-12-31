#include "tranzport_link_input.hpp"
#include "tranzport_log_gate.hpp"
#include "tranzport_midi_input.hpp"
#include "tranzport_midi_output.hpp"
#include "tranzport_ump.hpp"

#include <cstdio>
#include <initializer_list>
#include <vector>

namespace {
using namespace tranzport;

bool expect(bool condition, const char *label)
{
    if (!condition)
        std::fprintf(stderr, "Failed: %s\n", label);
    return condition;
}

bool log_gate_test()
{
    using namespace std::chrono_literals;
    const auto epoch = std::chrono::steady_clock::time_point{};
    LogGate gate;
    return expect(gate.allow(epoch) && !gate.allow(epoch + 1ms) &&
                   !gate.allow(epoch + 9999ms) && gate.allow(epoch + 10s) &&
                   !gate.allow(epoch + 11s) && gate.allow(epoch + 20s),
                   "diagnostic logs are rate limited across repeated failures");
}

bool input_test()
{
    std::uint32_t held = 0;
    std::vector<unsigned> midi;
    const auto emit = [&](ShortMidi event) {
        midi.push_back((unsigned(event.status) << 16) | (unsigned(event.data1) << 8) | event.data2);
    };
    const auto is = [&](std::initializer_list<unsigned> expected) {
        return midi == std::vector<unsigned>(expected);
    };
    // Shift, Play and unsupported Punch pressed together with a large jog delta.
    input_to_midi({Kind::input, 0, 0, 0x08900000, -128}, held, false, emit);
    if (!expect(is({0x90797f, 0x905e7f, 0xb03c7f}), "shift, play and one shifted jog message"))
        return false;
    midi.clear();
    input_to_midi({Kind::offline}, held, false, emit);
    if (!expect(is({0x907900, 0x905e00}) && held == 0, "offline emits releases once"))
        return false;
    midi.clear();
    input_to_midi({Kind::input, 0, 0, 0, -128}, held, true, emit);
    if (!expect(is({0xb03c3f, 0xb03c3f, 0xb03c02}), "reversed nonshifted jog is split"))
        return false;
    midi.clear();
    input_to_midi({Kind::online}, held, false, emit);
    return expect(midi.empty(), "online does not invent an input edge");
}

bool link_test()
{
    LinkInput link;
    const auto decode = [&](unsigned char status, unsigned char hi, unsigned char mid, unsigned char jog) {
        const unsigned char bytes[] = {0, status, hi, mid, 0, 0, jog, 0};
        return link.consume(bytes, sizeof bytes);
    };
    constexpr std::uint32_t shift = 0x08000000;
    constexpr std::uint32_t play = 0x00100000;
    if (!expect(decode(0, 0x08, 0, 0).pressed == shift, "first connected gesture works"))
        return false;
    if (!expect(decode(0xff, 0, 0, 0).kind == Kind::offline &&
                decode(1, 0, 0, 0).kind == Kind::online, "radio notifications preserved"))
        return false;
    auto event = decode(0, 0x08, 0, 1);
    if (!expect(event.held == 0 && event.jog == 0, "held Shift and jog quarantined after reconnect"))
        return false;
    event = decode(0, 0x08, 0x10, 0);
    if (!expect(event.pressed == play && event.held == play, "new press works while old button stays down"))
        return false;
    event = decode(0, 0, 0x10, 0);
    if (!expect(event.released == 0 && event.held == play, "suppressed release emits no phantom edge"))
        return false;
    event = decode(0, 0x08, 0x10, 0);
    return expect(event.pressed == shift && event.held == (shift | play),
                  "released button is immediately rearmed");
}

bool output_test()
{
    UmpFeedback parser;
    Feedback feedback;
    OutputReport packet{};
    const auto next = [&](OutputReport expected) {
        if (!feedback.next(packet) || packet != expected)
            return false;
        feedback.sent(packet);
        return true;
    };

    parser.consume({0x2190567f, 0}, feedback); // Group 1.
    parser.consume({0x20907e7f, 0}, feedback); // Unknown note.
    parser.consume({0x20905640, 0}, feedback); // Unknown velocity.
    if (!expect(!feedback.next(packet), "ignore unrelated MIDI"))
        return false;

    parser.consume({0x2090567f, 0}, feedback);
    if (!expect(next({0, 0, 5, 1}), "Loop LED on"))
        return false;
    parser.consume({0x2090567f, 0}, feedback);
    if (!expect(!feedback.next(packet), "unchanged LED not retransmitted"))
        return false;

    // LCD offset 19: 'A' ends row 1; 'B' starts row 2.
    parser.consume({0x30160001, 0x40100013}, feedback);
    if (!expect(!feedback.next(packet), "partial SysEx is not applied"))
        return false;
    parser.consume({0x30324142, 0}, feedback);
    if (!expect(next({0, 1, 4, ' ', ' ', ' ', 'A'}) &&
                next({0, 1, 5, 'B', ' ', ' ', ' '}) && !feedback.next(packet),
                "cross-row LCD update touches exactly two cells"))
        return false;

    // Offset 39 plus two bytes is outside the display.
    parser.consume({0x30160001, 0x40100027}, feedback);
    parser.consume({0x30324142, 0}, feedback);
    if (!expect(!feedback.next(packet), "reject out-of-bounds LCD update"))
        return false;

    // Replace only one character in known cell 5, retaining 'B'.
    parser.consume({0x30160001, 0x40100015}, feedback);
    parser.consume({0x30315800, 0}, feedback);
    if (!expect(next({0, 1, 5, 'B', 'X', ' ', ' '}) && !feedback.next(packet),
                "partial LCD patch preserves adjacent cells"))
        return false;
    parser.consume({0x30315900, 0}, feedback); // Stray continuation end.
    parser.consume({0x30160001, 0x40100015}, feedback);
    parser.consume({0x30378000, 0}, feedback); // Invalid SysEx7 count.
    if (!expect(!feedback.next(packet), "ignore incomplete or malformed SysEx framing"))
        return false;
    feedback.invalidate();
    if (!expect(next({0, 0, 5, 1}) &&
                      next({0, 1, 4, ' ', ' ', ' ', 'A'}) &&
                      next({0, 1, 5, 'B', 'X', ' ', ' '}) && !feedback.next(packet),
                  "replay known feedback only after reconnect"))
        return false;
    feedback.clear();
    for (unsigned char id = 0; id < 6; ++id)
        if (!expect(next({0, 0, id, 0}), "clear all supported LEDs on peer shutdown"))
            return false;
    for (unsigned char cell = 0; cell < 10; ++cell)
        if (!expect(next({0, 1, cell, ' ', ' ', ' ', ' '}), "blank every LCD cell on peer shutdown"))
            return false;
    return expect(!feedback.next(packet), "no stale output pending after clear");
}
} // namespace

int main()
{
    return input_test() && link_test() && output_test() && log_gate_test() ? 0 : 1;
}
