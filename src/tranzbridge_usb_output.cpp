#include <libusb.h>

#include "tranzport_output.hpp"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <string_view>
#include <thread>

namespace {
using namespace std::chrono_literals;
using tranzport::OutputReport;
constexpr unsigned char output_endpoint = 0x02;
constexpr unsigned char input_endpoint = 0x81;
constexpr int interface_number = 0;
constexpr unsigned input_timeout_ms = 200;
constexpr unsigned output_timeout_ms = 1000;
constexpr auto led_off = tranzport::led_reports(false);
constexpr auto led_on = tranzport::led_reports(true);
constexpr auto lcd = tranzport::lcd_test_reports();
static_assert((output_endpoint & LIBUSB_ENDPOINT_DIR_MASK) == LIBUSB_ENDPOINT_OUT);
volatile std::sig_atomic_t stop_signal = 0;

void request_stop(int signal)
{
    stop_signal = signal;
}

int usb_error(const char *operation, int code)
{
    std::fprintf(stderr, "%s: %s (%d)\n", operation, libusb_error_name(code), code);
    return 1;
}

void pause(libusb_device_handle *handle, std::chrono::milliseconds duration)
{
    while (handle && !stop_signal && duration > 0ms) {
        const auto step = std::min(duration, 25ms);
        std::this_thread::sleep_for(step);
        duration -= step;
    }
}

// A null handle is a dry run: print exactly the same sequence without USB.
bool emit(libusb_device_handle *handle, OutputReport bytes, const char *action,
          std::size_t address, std::string_view name = {})
{
    std::printf("%s %zu", action, address);
    if (!name.empty())
        std::printf(" (%.*s)", static_cast<int>(name.size()), name.data());
    std::putchar(':');
    for (const auto byte : bytes)
        std::printf(" %02X", static_cast<unsigned>(byte));
    std::putchar('\n');
    std::fflush(stdout);
    if (!handle)
        return true;

    int transferred = 0;
    const int rc = libusb_interrupt_transfer(handle, output_endpoint, bytes.data(),
                                             bytes.size(), &transferred, output_timeout_ms);
    if (rc != LIBUSB_SUCCESS) {
        usb_error("libusb_interrupt_transfer(0x02)", rc);
        std::fprintf(stderr, "USB OUT transferred %d of %zu bytes before the error.\n",
                     transferred, bytes.size());
        return false;
    }
    if (transferred != static_cast<int>(bytes.size())) {
        std::fprintf(stderr, "Short USB OUT transfer: %d of %zu bytes\n", transferred, bytes.size());
        return false;
    }
    return true;
}

bool run_sequence(libusb_device_handle *handle)
{
    for (std::size_t id = 0; id < led_off.size(); ++id) {
        if (stop_signal || !emit(handle, led_off[id], "Baseline LED off", id, tranzport::led_names[id]))
            return false;
        pause(handle, 50ms);
    }

    for (std::size_t id = 0; id < led_on.size(); ++id) {
        if (stop_signal)
            return false;
        const auto name = tranzport::led_names[id];
        const bool on = emit(handle, led_on[id], "LED on", id, name);
        if (on)
            pause(handle, 700ms);
        // Always attempt the matching off, including after an interrupted
        // delay or a failed on transfer that might already have reached USB.
        const bool off = emit(handle, led_off[id], "LED off", id, name);
        if (!on || !off || stop_signal)
            return false;
        pause(handle, 250ms);
    }

    for (std::size_t cell = 0; cell < lcd.size(); ++cell) {
        if (stop_signal || !emit(handle, lcd[cell], "LCD cell", cell))
            return false;
        pause(handle, 50ms);
    }
    return !stop_signal;
}

bool expected_endpoints(const libusb_config_descriptor &config)
{
    if (config.bConfigurationValue != 1)
        return false;

    for (unsigned i = 0; i < config.bNumInterfaces; ++i) {
        const auto &iface = config.interface[i];
        for (int j = 0; j < iface.num_altsetting; ++j) {
            const auto &alt = iface.altsetting[j];
            if (alt.bInterfaceNumber != interface_number || alt.bAlternateSetting != 0)
                continue;
            bool input = false;
            bool output = false;
            for (unsigned k = 0; k < alt.bNumEndpoints; ++k) {
                const auto &ep = alt.endpoint[k];
                if ((ep.bmAttributes & LIBUSB_TRANSFER_TYPE_MASK) != LIBUSB_TRANSFER_TYPE_INTERRUPT ||
                    (ep.wMaxPacketSize & 0x07ffU) != OutputReport{}.size())
                    continue;
                input |= ep.bEndpointAddress == input_endpoint;
                output |= ep.bEndpointAddress == output_endpoint;
            }
            if (input && output)
                return true;
        }
    }
    return false;
}

bool wait_for_link(libusb_device_handle *handle)
{
    std::fputs("Waiting up to 10 seconds for the handheld. Press a button to wake it.\n", stderr);
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (!stop_signal && std::chrono::steady_clock::now() < deadline) {
        unsigned char input[8];
        int received = 0;
        const int rc = libusb_interrupt_transfer(handle, input_endpoint, input,
                                                 sizeof input, &received, input_timeout_ms);
        if (rc == LIBUSB_ERROR_TIMEOUT || rc == LIBUSB_ERROR_INTERRUPTED)
            continue;
        if (rc != LIBUSB_SUCCESS) {
            usb_error("libusb_interrupt_transfer(0x81)", rc);
            return false;
        }
        if (received == static_cast<int>(sizeof input) && (input[1] == 0x00 || input[1] == 0x01))
            return !stop_signal;
    }
    std::fputs("No ready report from the handheld; no output commands sent.\n", stderr);
    return false;
}

int exercise_receiver(libusb_device *receiver)
{
    libusb_config_descriptor *config = nullptr;
    const int config_rc = libusb_get_active_config_descriptor(receiver, &config);
    if (config_rc != LIBUSB_SUCCESS)
        return usb_error("libusb_get_active_config_descriptor", config_rc);
    const bool supported = expected_endpoints(*config);
    libusb_free_config_descriptor(config);
    if (!supported) {
        std::fputs("Expected interrupt IN 0x81 and OUT 0x02 (8 bytes) "
                   "on config 1, interface 0, alt 0.\n",
                   stderr);
        return 1;
    }

    libusb_device_handle *handle = nullptr;
    const int open_rc = libusb_open(receiver, &handle);
    if (open_rc != LIBUSB_SUCCESS)
        return usb_error("libusb_open", open_rc);
    const int claim_rc = libusb_claim_interface(handle, interface_number);
    if (claim_rc != LIBUSB_SUCCESS) {
        libusb_close(handle);
        return usb_error("libusb_claim_interface(0)", claim_rc);
    }

    const bool ready = wait_for_link(handle);
    if (ready)
        std::fputs("Testing seven LEDs and then the LCD via interrupt OUT 0x02.\n", stderr);
    const bool complete = ready && run_sequence(handle);
    const int release_rc = libusb_release_interface(handle, interface_number);
    libusb_close(handle);
    if (release_rc != LIBUSB_SUCCESS)
        usb_error("libusb_release_interface(0)", release_rc);
    if (stop_signal) {
        std::fputs(ready ? "Output test interrupted; the screen may be partially updated.\n"
                         : "Output test interrupted before the sequence.\n", stderr);
        return 128 + stop_signal;
    }
    if (!complete || release_rc != LIBUSB_SUCCESS)
        return 1;

    std::fprintf(stderr, "USB accepted all %zu reports. Verify the LEDs and LCD visually.\n",
                 3 * led_off.size() + lcd.size());
    return 0;
}

int live_test()
{
    if (std::signal(SIGINT, request_stop) == SIG_ERR ||
        std::signal(SIGTERM, request_stop) == SIG_ERR) {
        std::fputs("Could not register stop signal handlers.\n", stderr);
        return 1;
    }

    libusb_context *context = nullptr;
    const int init = libusb_init(&context);
    if (init != LIBUSB_SUCCESS)
        return usb_error("libusb_init", init);

    libusb_device **devices = nullptr;
    const auto count = libusb_get_device_list(context, &devices);
    if (count < 0) {
        libusb_exit(context);
        return usb_error("libusb_get_device_list", static_cast<int>(count));
    }

    libusb_device *receiver = nullptr;
    unsigned matches = 0;
    for (ssize_t i = 0; i < count; ++i) {
        libusb_device_descriptor descriptor{};
        if (libusb_get_device_descriptor(devices[i], &descriptor) == LIBUSB_SUCCESS &&
            descriptor.idVendor == 0x165b && descriptor.idProduct == 0x8101) {
            receiver = devices[i];
            ++matches;
        }
    }
    int result = 1;
    if (matches == 1)
        result = exercise_receiver(receiver);
    else if (matches == 0)
        std::fputs("TranzBridge 165b:8101 not found.\n", stderr);
    else
        std::fputs("Multiple TranzBridge receivers found; connect only the one to test.\n", stderr);

    libusb_free_device_list(devices, 1);
    libusb_exit(context);
    return result;
}
} // namespace

int main(int argc, char **argv)
{
    constexpr auto usage = "Usage: tranzbridge_usb_output [--dry-run | --run]\n"
                           "Default: print the LED and LCD packets without opening USB.\n"
                           "--run: send only the documented LED and LCD packets.\n";
    const std::string_view option = argc == 2 ? argv[1] : "";
    if (option == "--help") {
        std::fputs(usage, stdout);
        return 0;
    }
    if (option == "--run")
        return live_test();
    if (argc == 1 || option == "--dry-run") {
        std::fputs("Dry run: no USB traffic.\n", stderr);
        return run_sequence(nullptr) ? 0 : 1;
    }

    std::fputs(usage, stderr);
    return 2;
}
