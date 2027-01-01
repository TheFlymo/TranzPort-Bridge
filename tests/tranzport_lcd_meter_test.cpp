#include "tranzport_midi_output.hpp"
#include "tranzport_ump.hpp"

#include <cstdio>

namespace {
using namespace tranzport;

bool check(bool ok, const char *description)
{
    if (!ok)
        std::fprintf(stderr, "LCD meter regression: %s\n", description);
    return ok;
}

bool expect_packet(Feedback &feedback, const OutputReport &expected, const char *description)
{
    OutputReport packet{};
    if (!check(feedback.next(packet) && packet == expected, description))
        return false;
    feedback.sent(packet);
    return true;
}

bool empty(const Feedback &feedback, const char *description)
{
    OutputReport packet{};
    return check(!feedback.next(packet), description);
}
} // namespace

int main()
{
    Feedback feedback;
    UmpFeedback ump;

    // At offset 19: 'A', all eight glyphs including NUL, then 'Z', '~', '|'.
    // The span crosses the row boundary and the embedded NUL is not a terminator.
    ump.consume({0x30160001, 0x40100013}, feedback);
    ump.consume({0x30264100, 0x01020304}, feedback);
    if (!empty(feedback, "unfinished fragmented SysEx must not update the screen"))
        return 1;
    ump.consume({0x30360506, 0x075a7e7c}, feedback);
    if (!expect_packet(feedback, {0, 1, 4, ' ', ' ', ' ', 'A', 0}, "printable text before glyphs") ||
        !expect_packet(feedback, {0, 1, 5, 0, 1, 2, 3, 0}, "glyphs 00–03 survive in USB cell 5") ||
        !expect_packet(feedback, {0, 1, 6, 4, 5, 6, 7, 0}, "glyphs 04–07 survive in USB cell 6") ||
        !expect_packet(feedback, {0, 1, 7, 'Z', '~', '|', ' ', 0}, "printable text after embedded NUL") ||
        !empty(feedback, "no extra LCD cells for the initial span"))
        return 1;

    // Meter-only change at offset 21. The other positions in the cell stay unchanged.
    ump.consume({0x30160001, 0x40100015}, feedback);
    ump.consume({0x30310600, 0}, feedback);
    if (!expect_packet(feedback, {0, 1, 5, 0, 6, 2, 3, 0}, "meter-only change emits a USB write") ||
        !empty(feedback, "meter-only change touches just one cell"))
        return 1;
    ump.consume({0x30160001, 0x40100015}, feedback);
    ump.consume({0x30310600, 0}, feedback);
    if (!empty(feedback, "identical meter-only update is deduplicated"))
        return 1;

    // A two-character meter change spanning USB cells, including a new zero.
    ump.consume({0x30160001, 0x40100017}, feedback);
    ump.consume({0x30320700, 0}, feedback);
    if (!expect_packet(feedback, {0, 1, 5, 0, 6, 2, 7, 0}, "first cell in partial cross-cell patch") ||
        !expect_packet(feedback, {0, 1, 6, 0, 5, 6, 7, 0}, "second cell preserves adjacent glyphs") ||
        !empty(feedback, "partial meter update does not rewrite neighboring text"))
        return 1;

    // Normal text is unchanged; unrelated low controls are still replaced with spaces.
    const unsigned char text[] = {0, 1, 0x40, 0x10, 0, 28, 'T', 0x08, 'x'};
    if (!check(feedback.lcd(text, sizeof text), "ordinary text payload is accepted") ||
        !expect_packet(feedback, {0, 1, 7, 'T', ' ', 'x', ' ', 0}, "filter controls outside glyph range"))
        return 1;
    const unsigned char non_midi[] = {0, 1, 0x40, 0x10, 0, 28, 'X', 0x80};
    return check(!feedback.lcd(non_midi, sizeof non_midi), "reject high-bit bytes") &&
        empty(feedback, "invalid update must not modify valid LCD contents") ? 0 : 1;
}
