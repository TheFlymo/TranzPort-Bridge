#pragma once

#include <chrono>

namespace tranzport {

class UsbRetry {
public:
    constexpr std::chrono::milliseconds failure()
    {
        constexpr int delays[] = {100, 250, 500, 1000};
        if (failures_ < 4)
            ++failures_;
        return std::chrono::milliseconds(delays[failures_ - 1]);
    }

    constexpr void reset() { failures_ = 0; }
    constexpr bool should_reopen() const { return failures_ >= 4; }

private:
    unsigned failures_ = 0;
};

} // namespace tranzport
