#include <libusb.h>

#include <bitset>
#include <cstdio>

namespace {
constexpr unsigned vendor_id = 0x165b;
constexpr unsigned product_id = 0x8101;

void report_error(const char *operation, int code)
{
    std::fprintf(stderr, "%s: %s (%d)\n", operation, libusb_error_name(code), code);
}

const char *transfer_type(unsigned attributes)
{
    switch (attributes & LIBUSB_TRANSFER_TYPE_MASK) {
    case LIBUSB_TRANSFER_TYPE_CONTROL:     return "control";
    case LIBUSB_TRANSFER_TYPE_ISOCHRONOUS: return "isochronous";
    case LIBUSB_TRANSFER_TYPE_BULK:        return "bulk";
    case LIBUSB_TRANSFER_TYPE_INTERRUPT:   return "interrupt";
    default:                               return "unknown";
    }
}

bool print_configurations(libusb_device *device, unsigned count)
{
    bool ok = true;
    for (unsigned i = 0; i < count; ++i) {
        libusb_config_descriptor *config = nullptr;
        const int rc = libusb_get_config_descriptor(device, i, &config);
        if (rc != LIBUSB_SUCCESS) {
            std::fprintf(stderr, "Configuration index %u: ", i);
            report_error("libusb_get_config_descriptor", rc);
            ok = false;
            continue;
        }
        std::printf("Configuration %u: %u interface(s), attributes 0x%02x\n",
                    config->bConfigurationValue, config->bNumInterfaces, config->bmAttributes);
        for (unsigned j = 0; j < config->bNumInterfaces; ++j) {
            const auto &interface = config->interface[j];
            for (int k = 0; k < interface.num_altsetting; ++k) {
                const auto &alt = interface.altsetting[k];
                std::printf("  Interface %u, alt %u: class/subclass/protocol %02x/%02x/%02x\n",
                            alt.bInterfaceNumber, alt.bAlternateSetting, alt.bInterfaceClass,
                            alt.bInterfaceSubClass, alt.bInterfaceProtocol);
                for (unsigned n = 0; n < alt.bNumEndpoints; ++n) {
                    const auto &ep = alt.endpoint[n];
                    std::printf("    Endpoint 0x%02x %s %s: max packet %u bytes, interval %u\n",
                                ep.bEndpointAddress,
                                (ep.bEndpointAddress & LIBUSB_ENDPOINT_DIR_MASK) ? "IN" : "OUT",
                                transfer_type(ep.bmAttributes),
                                ep.wMaxPacketSize & 0x07ffU, ep.bInterval);
                }
            }
        }
        libusb_free_config_descriptor(config);
    }
    return ok;
}

bool probe_interfaces(libusb_device *device)
{
    libusb_device_handle *handle = nullptr;
    int rc = libusb_open(device, &handle);
    if (rc != LIBUSB_SUCCESS) {
        report_error("libusb_open", rc);
        return false;
    }
    std::puts("libusb_open: SUCCESS (0)");

    libusb_config_descriptor *active = nullptr;
    rc = libusb_get_active_config_descriptor(device, &active);
    if (rc != LIBUSB_SUCCESS) {
        report_error("libusb_get_active_config_descriptor", rc);
        libusb_close(handle);
        return false;
    }
    std::printf("Active configuration: %u\n", active->bConfigurationValue);

    std::bitset<256> attempted;
    bool ok = true;
    for (unsigned i = 0; i < active->bNumInterfaces; ++i) {
        const auto &interface = active->interface[i];
        for (int j = 0; j < interface.num_altsetting; ++j) {
            const unsigned number = interface.altsetting[j].bInterfaceNumber;
            if (attempted.test(number))
                continue;
            attempted.set(number);

            rc = libusb_claim_interface(handle, number);
            std::printf("libusb_claim_interface(%u): %s (%d)\n", number, libusb_error_name(rc), rc);
            if (rc != LIBUSB_SUCCESS) {
                ok = false;
                continue;
            }

            rc = libusb_release_interface(handle, number);
            std::printf("libusb_release_interface(%u): %s (%d)\n", number, libusb_error_name(rc), rc);
            ok = (rc == LIBUSB_SUCCESS) && ok;
        }
    }
    if (attempted.none())
        std::fputs("Active configuration has no interfaces to claim.\n", stderr);

    libusb_free_config_descriptor(active);
    libusb_close(handle);
    return ok && attempted.any();
}
} // namespace

int main()
{
    libusb_context *context = nullptr;
    const int init = libusb_init(&context);
    if (init != LIBUSB_SUCCESS) {
        report_error("libusb_init", init);
        return 2;
    }

    libusb_device **devices = nullptr;
    const auto count = libusb_get_device_list(context, &devices);
    if (count < 0) {
        report_error("libusb_get_device_list", static_cast<int>(count));
        libusb_exit(context);
        return 2;
    }

    bool found = false;
    bool ok = true;
    for (ssize_t i = 0; i < count; ++i) {
        auto *device = devices[i];
        libusb_device_descriptor descriptor{};
        if (libusb_get_device_descriptor(device, &descriptor) != LIBUSB_SUCCESS ||
            descriptor.idVendor != vendor_id || descriptor.idProduct != product_id)
            continue;

        found = true;
        std::printf("TranzBridge %04x:%04x: bus %u, address %u\n", vendor_id, product_id,
                    libusb_get_bus_number(device), libusb_get_device_address(device));
        const bool described = print_configurations(device, descriptor.bNumConfigurations);
        const bool claimed = probe_interfaces(device);
        ok = ok && described && claimed;
    }
    if (!found)
        std::fputs("TranzBridge 165b:8101 not found.\n", stderr);

    libusb_free_device_list(devices, 1);
    libusb_exit(context);
    return found && ok ? 0 : 1;
}
