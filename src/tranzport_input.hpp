#pragma once

#include <cstddef>
#include <cstdint>

namespace tranzport {

// Raw 8-byte packets from the TranzBridge USB receiver.
inline constexpr std::size_t report_size = 8;

enum class Kind {
    malformed,
    input,
    online,
    offline,
    unknown_status
};

struct Event {
    Kind kind = Kind::malformed;
    std::uint32_t pressed = 0, released = 0, held = 0;
    int jog = 0;
    unsigned status = 0;
};

class Decoder {
public:
    Event consume(const unsigned char *bytes, std::size_t size);

private:
    std::uint32_t held_ = 0;
};

// Decode one 8-byte report into an Event. Non-8-byte packets are ignored with
// no state change. Byte 1 is the status, bytes 2..5 the button set, byte 6 the
// signed jog offset.
inline Event Decoder::consume(const unsigned char *bytes, std::size_t size)
{
    Event ev;
    if (size != report_size)
        return ev;

    ev.status = bytes[1];
    if (ev.status == 0x00) {
        const auto current = (static_cast<std::uint32_t>(bytes[2]) << 24) |
                             (static_cast<std::uint32_t>(bytes[3]) << 16) |
                             (static_cast<std::uint32_t>(bytes[4]) << 8) |
                              static_cast<std::uint32_t>(bytes[5]);
        ev.pressed = current & ~held_;
        ev.released = held_ & ~current;
        ev.held = current;
        ev.jog = static_cast<int>(bytes[6]) - (bytes[6] >= 128 ? 256 : 0);
        held_ = current;
        ev.kind = Kind::input;
    } else if (ev.status == 0x01) {
        ev.kind = Kind::online;
    } else if (ev.status == 0xFF) {
        held_ = 0;
        ev.kind = Kind::offline;
    } else {
        // Unknown status: no state change.
        ev.kind = Kind::unknown_status;
    }
    return ev;
}

} // namespace tranzport
