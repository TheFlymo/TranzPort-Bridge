#pragma once

#include <chrono>

namespace tranzport {

class LogGate {
public:
    bool allow(std::chrono::steady_clock::time_point now)
    {
        if (used_ && now - last_ < std::chrono::seconds(10))
            return false;
        used_ = true;
        last_ = now;
        return true;
    }

private:
    bool used_ = false;
    std::chrono::steady_clock::time_point last_{};
};

} // namespace tranzport
