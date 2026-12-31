#include "tranzport_input.hpp"

#include <array>
#include <cstdio>

namespace {
using tranzport::Event;
using tranzport::Kind;
using Report = std::array<unsigned char, tranzport::report_size>;

bool expect(const char *label, Event actual, Event expected)
{
    if (actual.kind == expected.kind && actual.pressed == expected.pressed &&
        actual.released == expected.released && actual.held == expected.held &&
        actual.jog == expected.jog && actual.status == expected.status)
        return true;
    std::fprintf(stderr, "Unexpected decoded event: %s\n", label);
    return false;
}
} // namespace

int main()
{
    tranzport::Decoder decoder;
    constexpr std::uint32_t shift = 0x08000000;
    constexpr std::uint32_t play = 0x00100000;
    constexpr std::uint32_t undo = 0x80000000;
    bool good = true;
    const auto check = [&](const char *label, Report report, Event expected) {
        good = expect(label, decoder.consume(report.data(), report.size()), expected) && good;
    };
    check("press Shift and Play together", {0, 0, 0x08, 0x10},
          {Kind::input, shift | play, 0, shift | play});
    check("turn wheel while both are held", {0, 0, 0x08, 0x10, 0, 0, 0xff},
          {Kind::input, 0, 0, shift | play, -1});
    check("online notification does not release either key", {0, 0x01}, {Kind::online, 0, 0, 0, 0, 0x01});

    const unsigned char short_report[] = {0, 0};
    good = expect("ignore truncated report", decoder.consume(short_report, sizeof short_report),
                  {Kind::malformed}) && good;

    check("release Play, press Undo and jog positive", {0, 0, 0x88, 0, 0, 0, 1},
          {Kind::input, undo, play, shift | undo, +1});
    check("release both remaining buttons", {0},
          {Kind::input, 0, shift | undo});
    check("signed lower bound and unknown button bit", {0, 0, 0, 0, 0, 1, 0x80},
          {Kind::input, 1, 0, 1, -128});
    check("unknown status does not clear the state", {0, 0x7e},
          {Kind::unknown_status, 0, 0, 0, 0, 0x7e});
    check("unknown bit still held and signed upper bound", {0, 0, 0, 0, 0, 1, 0x7f},
          {Kind::input, 0, 0, 1, +127});
    check("offline resets without release", {0, 0xff}, {Kind::offline, 0, 0, 0, 0, 0xff});
    check("idle after offline does not release phantom button", {0}, {Kind::input});
    return good ? 0 : 1;
}
