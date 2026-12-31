#include "tranzport_output.hpp"

#include <cstdio>
#include <string_view>

int main()
{
    using tranzport::OutputReport;
    const auto on = tranzport::led_reports(true);
    const auto off = tranzport::led_reports(false);
    for (unsigned char id = 0; id < 7; ++id) {
        if (on[id] != OutputReport{0, 0, id, 1, 0, 0, 0, 0} ||
            off[id] != OutputReport{0, 0, id, 0, 0, 0, 0, 0}) {
            std::fprintf(stderr, "Unexpected LED packet for ID %u\n", static_cast<unsigned>(id));
            return 1;
        }
    }

    constexpr std::string_view display = "TranzPort USB test  "
                                         "LED/LCD diagnostic  ";
    static_assert(display.size() == 40);
    const auto lcd = tranzport::lcd_test_reports();
    for (std::size_t cell = 0; cell < lcd.size(); ++cell) {
        const auto &packet = lcd[cell];
        if (packet[0] != 0 || packet[1] != 1 || packet[2] != cell || packet[7] != 0 ||
            display.substr(4 * cell, 4) !=
                std::string_view(reinterpret_cast<const char *>(packet.data() + 3), 4)) {
            std::fprintf(stderr, "Unexpected LCD packet for cell %zu\n", cell);
            return 1;
        }
    }
}
