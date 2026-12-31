#pragma once

#include "tranzport_input.hpp"

namespace tranzport {

// On link recovery, a button already down belongs to the interrupted gesture.
// Suppress it until released; newly pressed buttons must still work.
class LinkInput {
public:
    void lost()
    {
        decoder_ = {};
        suppressed_ = 0;
        last_visible_ = 0;
        rearm_ = true;
    }

    Event consume(const unsigned char *bytes, std::size_t count)
    {
        auto event = decoder_.consume(bytes, count);
        if (event.kind == Kind::offline) {
            lost();
        } else if (event.kind == Kind::input) {
            if (rearm_) {
                suppressed_ = event.held;
                rearm_ = false;
            }
            suppressed_ &= event.held;
            if (suppressed_ & 0x08000000U) // Don't turn a held Shift+jog into ordinary seek.
                event.jog = 0;
            event.held &= ~suppressed_;
            event.pressed = event.held & ~last_visible_;
            event.released = last_visible_ & ~event.held;
            last_visible_ = event.held;
        }
        return event;
    }

private:
    Decoder decoder_;
    std::uint32_t suppressed_ = 0;
    std::uint32_t last_visible_ = 0;
    bool rearm_ = false;
};

} // namespace tranzport
