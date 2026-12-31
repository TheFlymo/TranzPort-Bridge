#include <libusb.h>

#include "tranzport_input.hpp"

#include <charconv>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

namespace {
constexpr int interface_number = 0;
constexpr unsigned char endpoint = 0x81;
constexpr int packet_size = tranzport::report_size;
constexpr unsigned timeout_ms = 200;
volatile std::sig_atomic_t stop_requested = 0;

struct Button {
    std::uint32_t mask;
    const char *name;
};

// USB wire values documented in docs/usb-input.md.
constexpr Button buttons[] = {
    {0x08000000, "Shift"},
    {0x01000000, "Rewind"},
    {0x10000000, "Fast Forward"},
    {0x00010000, "Stop"},
    {0x00100000, "Play"},
    {0x00000100, "Record (transport)"},
    {0x04000000, "Track Left"},
    {0x40000000, "Track Right"},
    {0x00040000, "Track Record Arm"},
    {0x00400000, "Track Mute"},
    {0x00000400, "Track Solo"},
    {0x80000000, "Undo"},
    {0x02000000, "In"},
    {0x20000000, "Out"},
    {0x00800000, "Punch"},
    {0x00080000, "Loop"},
    {0x00020000, "Previous Marker"},
    {0x00200000, "Add Marker"},
    {0x00000200, "Next Marker"},
    {0x00004000, "Battery"},
    {0x00008000, "Backlight"},
    {0x00001000, "Footswitch"},
};

void request_stop(int)
{
    stop_requested = 1;
}

int fail(const char *operation, int code)
{
    std::fprintf(stderr, "%s: %s (%d)\n", operation, libusb_error_name(code), code);
    return 1;
}

void print_buttons(std::uint32_t mask)
{
    const char *separator = "";
    for (const auto &button : buttons) {
        if (mask & button.mask) {
            std::printf("%s%s", separator, button.name);
            separator = " + ";
            mask &= ~button.mask;
        }
    }
    if (mask)
        std::printf("%sUnknown(0x%08X)", separator, static_cast<unsigned>(mask));
    else if (!*separator)
        std::fputs("(none)", stdout);
}

void print_raw(double elapsed, const unsigned char *bytes, int size)
{
    std::printf("+%.3f ms  len=%d", elapsed, size);
    for (int i = 0; i < size; ++i)
        std::printf(" %02X", static_cast<unsigned>(bytes[i]));
    std::putchar('\n');
    std::fflush(stdout);
}

void print_decoded(double elapsed, const unsigned char *bytes, int size,
                   tranzport::Decoder &decoder)
{
    const auto event = decoder.consume(bytes, size);
    using tranzport::Kind;
    if (event.kind == Kind::input && !event.pressed && !event.released && !event.jog)
        return;

    std::printf("+%.3f ms", elapsed);
    switch (event.kind) {
    case Kind::input:
        if (event.pressed) {
            std::fputs("  PRESS ", stdout);
            print_buttons(event.pressed);
        }
        if (event.released) {
            std::fputs("  RELEASE ", stdout);
            print_buttons(event.released);
        }
        std::fputs("  HELD ", stdout);
        print_buttons(event.held);
        if (event.jog)
            std::printf("  JOG %+d", event.jog);
        break;
    case Kind::online:
        std::fputs("  STATUS ONLINE", stdout);
        break;
    case Kind::offline:
        std::fputs("  STATUS OFFLINE (held state cleared)", stdout);
        break;
    case Kind::unknown_status:
        std::printf("  UNKNOWN STATUS 0x%02X", event.status);
        break;
    case Kind::malformed:
        std::printf("  IGNORED REPORT len=%d (expected %d)", size, packet_size);
        break;
    }
    std::putchar('\n');
    std::fflush(stdout);
}

int replay(const char *path)
{
    std::ifstream capture(path);
    if (!capture) {
        std::fprintf(stderr, "Could not open capture: %s\n", path);
        return 1;
    }

    tranzport::Decoder decoder;
    std::string line;
    std::size_t number = 0;
    while (std::getline(capture, line)) {
        ++number;
        std::istringstream fields(line);
        if ((fields >> std::ws).eof())
            continue;

        auto bad_line = [&] {
            std::fprintf(stderr, "Invalid raw capture line %zu in %s\n", number, path);
            return 1;
        };
        double elapsed = 0;
        std::string unit, length, token;
        if (fields.get() != '+' || !(fields >> elapsed >> unit >> length) ||
            !std::isfinite(elapsed) || elapsed < 0 || unit != "ms" ||
            length.size() != 5 || length.compare(0, 4, "len=") != 0 ||
            length[4] < '0' || length[4] > '0' + packet_size)
            return bad_line();

        const int size = length[4] - '0';
        unsigned char bytes[packet_size] = {};
        for (int i = 0; i < size; ++i) {
            if (!(fields >> token) || token.size() != 2)
                return bad_line();
            unsigned value = 0;
            const char *end = token.data() + token.size();
            const auto parsed = std::from_chars(token.data(), end, value, 16);
            if (parsed.ec != std::errc{} || parsed.ptr != end)
                return bad_line();
            bytes[i] = static_cast<unsigned char>(value);
        }
        if (fields >> token)
            return bad_line();
        print_decoded(elapsed, bytes, size, decoder);
    }
    if (!capture.eof() || capture.bad()) {
        std::fprintf(stderr, "Error reading capture: %s\n", path);
        return 1;
    }
    return 0;
}

bool has_expected_endpoint(const libusb_config_descriptor &config)
{
    if (config.bConfigurationValue != 1)
        return false;

    for (unsigned i = 0; i < config.bNumInterfaces; ++i) {
        const auto &interface = config.interface[i];
        for (int j = 0; j < interface.num_altsetting; ++j) {
            const auto &alt = interface.altsetting[j];
            if (alt.bInterfaceNumber != interface_number || alt.bAlternateSetting != 0)
                continue;
            for (unsigned k = 0; k < alt.bNumEndpoints; ++k) {
                const auto &ep = alt.endpoint[k];
                if (ep.bEndpointAddress == endpoint &&
                    (ep.bmAttributes & LIBUSB_TRANSFER_TYPE_MASK) == LIBUSB_TRANSFER_TYPE_INTERRUPT &&
                    (ep.wMaxPacketSize & 0x07ffU) == packet_size)
                    return true;
            }
        }
    }
    return false;
}

int read_reports(libusb_device_handle *handle, bool decoded)
{
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    std::fprintf(stderr, "Ready: reading TranzBridge interrupt IN 0x81 (%s). "
                         "Press Ctrl-C to stop.\n", decoded ? "decoded" : "raw");

    tranzport::Decoder decoder;
    unsigned long long reports = 0;
    while (!stop_requested) {
        unsigned char bytes[packet_size];
        int received = 0;
        const int rc = libusb_interrupt_transfer(handle, endpoint, bytes, sizeof bytes,
                                                 &received, timeout_ms);
        const auto completed = clock::now();
        if (rc == LIBUSB_ERROR_INTERRUPTED)
            continue;
        if (rc != LIBUSB_SUCCESS && rc != LIBUSB_ERROR_TIMEOUT)
            return fail("libusb_interrupt_transfer(0x81)", rc);
        if (rc == LIBUSB_ERROR_TIMEOUT && received == 0)
            continue;
        if (received < 0 || received > packet_size) {
            std::fprintf(stderr, "Unexpected USB report length: %d\n", received);
            return 1;
        }

        const auto elapsed = std::chrono::duration<double, std::milli>(completed - start);
        if (decoded)
            print_decoded(elapsed.count(), bytes, received, decoder);
        else
            print_raw(elapsed.count(), bytes, received);
        ++reports;
    }
    std::fprintf(stderr, "Stopped: %llu report(s) received.\n", reports);
    return 0;
}

int monitor(libusb_device *device, bool decoded)
{
    libusb_config_descriptor *config = nullptr;
    const int config_rc = libusb_get_active_config_descriptor(device, &config);
    if (config_rc != LIBUSB_SUCCESS)
        return fail("libusb_get_active_config_descriptor", config_rc);
    const bool expected = has_expected_endpoint(*config);
    libusb_free_config_descriptor(config);
    if (!expected) {
        std::fputs("Expected interrupt IN 0x81 (8 bytes) on config 1, interface 0, alt 0.\n",
                   stderr);
        return 1;
    }

    libusb_device_handle *handle = nullptr;
    const int open_rc = libusb_open(device, &handle);
    if (open_rc != LIBUSB_SUCCESS)
        return fail("libusb_open", open_rc);
    const int claim_rc = libusb_claim_interface(handle, interface_number);
    if (claim_rc != LIBUSB_SUCCESS) {
        libusb_close(handle);
        return fail("libusb_claim_interface(0)", claim_rc);
    }

    const int result = read_reports(handle, decoded);
    const int release_rc = libusb_release_interface(handle, interface_number);
    libusb_close(handle);
    if (release_rc != LIBUSB_SUCCESS)
        return fail("libusb_release_interface(0)", release_rc);
    return result;
}
} // namespace

int main(int argc, char **argv)
{
    constexpr auto usage = "Usage: tranzbridge_usb_monitor [--decoded | --replay FILE]\n"
                           "Without an option, display raw hex from the connected receiver.\n";
    bool decoded = false;
    if (argc == 2 && std::string_view(argv[1]) == "--decoded")
        decoded = true;
    else if (argc == 3 && std::string_view(argv[1]) == "--replay")
        return replay(argv[2]);
    else if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::fputs(usage, stdout);
        return 0;
    } else if (argc != 1) {
        std::fputs(usage, stderr);
        return 2;
    }

    if (std::signal(SIGINT, request_stop) == SIG_ERR ||
        std::signal(SIGTERM, request_stop) == SIG_ERR) {
        std::fputs("Could not register stop signal handlers.\n", stderr);
        return 1;
    }

    libusb_context *context = nullptr;
    const int init = libusb_init(&context);
    if (init != LIBUSB_SUCCESS)
        return fail("libusb_init", init);

    libusb_device **devices = nullptr;
    const auto count = libusb_get_device_list(context, &devices);
    if (count < 0) {
        libusb_exit(context);
        return fail("libusb_get_device_list", static_cast<int>(count));
    }

    libusb_device *receiver = nullptr;
    for (ssize_t i = 0; i < count; ++i) {
        libusb_device_descriptor descriptor{};
        if (libusb_get_device_descriptor(devices[i], &descriptor) == LIBUSB_SUCCESS &&
            descriptor.idVendor == 0x165b && descriptor.idProduct == 0x8101) {
            receiver = devices[i];
            break;
        }
    }
    if (!receiver)
        std::fputs("TranzBridge 165b:8101 not found.\n", stderr);
    const int result = receiver ? monitor(receiver, decoded) : 1;
    libusb_free_device_list(devices, 1);
    libusb_exit(context);
    return result;
}
