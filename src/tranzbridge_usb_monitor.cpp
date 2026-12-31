#include <libusb.h>

#include <chrono>
#include <csignal>
#include <cstdio>

namespace {
constexpr int interface_number = 0;
constexpr unsigned char endpoint = 0x81;
constexpr int packet_size = 8;
constexpr unsigned timeout_ms = 200;
volatile std::sig_atomic_t stop_requested = 0;

void request_stop(int)
{
    stop_requested = 1;
}

int fail(const char *operation, int code)
{
    std::fprintf(stderr, "%s: %s (%d)\n", operation, libusb_error_name(code), code);
    return 1;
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

int read_reports(libusb_device_handle *handle)
{
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    std::fputs("Ready: reading TranzBridge interrupt IN 0x81. Press Ctrl-C to stop.\n", stderr);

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

        const auto elapsed = std::chrono::duration<double, std::milli>(completed - start);
        std::printf("+%.3f ms  len=%d", elapsed.count(), received);
        for (int i = 0; i < received; ++i)
            std::printf(" %02X", static_cast<unsigned>(bytes[i]));
        std::putchar('\n');
        std::fflush(stdout);
        ++reports;
    }
    std::fprintf(stderr, "Stopped: %llu report(s) received.\n", reports);
    return 0;
}

int monitor(libusb_device *device)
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

    const int result = read_reports(handle);
    const int release_rc = libusb_release_interface(handle, interface_number);
    libusb_close(handle);
    if (release_rc != LIBUSB_SUCCESS)
        return fail("libusb_release_interface(0)", release_rc);
    return result;
}
} // namespace

int main()
{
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
    const int result = receiver ? monitor(receiver) : 1;
    libusb_free_device_list(devices, 1);
    libusb_exit(context);
    return result;
}
