// Exercise the production loop without USB hardware or registered MIDI ports.
#define main tranzport_bridge_main
#include "../src/tranzport_bridge.cpp"
#undef main

#include <Block.h>
#include <algorithm>
#include <vector>

struct libusb_context {};
struct libusb_device {};
struct libusb_device_handle {};

namespace mock {
libusb_context context;
libusb_device receiver;
libusb_device_handle handle;
libusb_device *devices[] = {&receiver, nullptr};
libusb_device *empty[] = {nullptr};
unsigned scans = 0, claims = 0, releases = 0, closes = 0, reads = 0;
unsigned midi_sources = 0, midi_destinations = 0, disposed_ports = 0;
bool context_exited = false;
bool test_timeouts = false;
unsigned writes = 0;
MIDIReceiveBlock receive = nullptr;
SInt32 endpoint_ids[4]{};
std::vector<UInt32> midi;
} // namespace mock

int libusb_init(libusb_context **context)
{
    *context = &mock::context;
    return 0;
}

void libusb_exit(libusb_context *) { mock::context_exited = true; }

ssize_t libusb_get_device_list(libusb_context *, libusb_device ***devices)
{
    const auto scan = ++mock::scans;
    const bool present = mock::test_timeouts || scan == 2 || scan >= 4;
    *devices = present ? mock::devices : mock::empty;
    return present ? 1 : 0;
}

void libusb_free_device_list(libusb_device **, int) {}

int libusb_get_device_descriptor(libusb_device *, libusb_device_descriptor *descriptor)
{
    descriptor->idVendor = 0x165b;
    descriptor->idProduct = 0x8101;
    return 0;
}

int libusb_get_active_config_descriptor(libusb_device *, libusb_config_descriptor **result)
{
    static const auto endpoints = [] {
        std::array<libusb_endpoint_descriptor, 2> value{};
        value[0].bEndpointAddress = 0x81;
        value[1].bEndpointAddress = 0x02;
        for (auto &endpoint : value) {
            endpoint.bmAttributes = LIBUSB_TRANSFER_TYPE_INTERRUPT;
            endpoint.wMaxPacketSize = 8;
        }
        return value;
    }();
    static const auto alt = [] {
        libusb_interface_descriptor value{};
        value.bNumEndpoints = endpoints.size();
        value.endpoint = endpoints.data();
        return value;
    }();
    static const libusb_interface iface{&alt, 1};
    static auto config = [] {
        libusb_config_descriptor value{};
        value.bConfigurationValue = 1;
        value.bNumInterfaces = 1;
        value.interface = &iface;
        return value;
    }();
    *result = &config;
    return 0;
}

void libusb_free_config_descriptor(libusb_config_descriptor *) {}

int libusb_open(libusb_device *, libusb_device_handle **handle)
{
    *handle = &mock::handle;
    return 0;
}

void libusb_close(libusb_device_handle *) { ++mock::closes; }
int libusb_claim_interface(libusb_device_handle *, int) { ++mock::claims; return 0; }
int libusb_release_interface(libusb_device_handle *, int)
{
    return ++mock::releases == 1 ? LIBUSB_ERROR_NO_DEVICE : LIBUSB_SUCCESS;
}

int libusb_interrupt_transfer(libusb_device_handle *, unsigned char endpoint, unsigned char *data,
                             int length, int *actual, unsigned)
{
    if (mock::test_timeouts && length == 8) {
        *actual = 0;
        if (endpoint == 0x02) {
            const tranzport::OutputReport expected{0, 0, 5, 1};
            if (!std::equal(expected.begin(), expected.end(), data))
                return LIBUSB_ERROR_INVALID_PARAM;
            if (++mock::writes <= 4)
                return LIBUSB_ERROR_TIMEOUT;
            *actual = length;
            std::raise(SIGTERM);
            return LIBUSB_SUCCESS;
        }
        if (endpoint == 0x81) {
            if (++mock::reads == 1) {
                MIDIEventList events{};
                const UInt32 word = 0x2090567f;
                MIDIEventListAdd(&events, sizeof events, MIDIEventListInit(&events, kMIDIProtocol_1_0),
                                 0, 1, &word);
                mock::receive(&events, nullptr);
            }
            std::this_thread::sleep_for(10ms);
            std::fill_n(data, length, 0);
            *actual = length;
            return LIBUSB_SUCCESS;
        }
    }
    if (endpoint != 0x81 || length != 8)
        return LIBUSB_ERROR_INVALID_PARAM;
    *actual = 0;
    switch (++mock::reads) {
    case 1:
    case 3:
    case 4:
        for (int i = 0; i < length; ++i)
            data[i] = 0;
        if (mock::reads == 1)
            data[2] = 0x08; // Shift held when the cable is removed.
        else if (mock::reads == 4)
            data[3] = 0x10; // Play held when the process receives SIGTERM.
        *actual = length;
        return LIBUSB_SUCCESS;
    case 2:
        return LIBUSB_ERROR_NO_DEVICE;
    default:
        std::raise(SIGTERM);
        return LIBUSB_ERROR_INTERRUPTED;
    }
}

ItemCount MIDIGetNumberOfSources() { return 0; }
ItemCount MIDIGetNumberOfDestinations() { return 0; }
OSStatus MIDIClientCreate(CFStringRef, MIDINotifyProc, void *, MIDIClientRef *client)
{
    *client = 1;
    return 0;
}
OSStatus MIDIClientDispose(MIDIClientRef) { return 0; }
OSStatus MIDIEndpointDispose(MIDIEndpointRef endpoint)
{
    if (endpoint == 3 && mock::receive)
        Block_release(mock::receive);
    ++mock::disposed_ports;
    return 0;
}
OSStatus MIDIObjectFindByUniqueID(MIDIUniqueID id, MIDIObjectRef *object, MIDIObjectType *type)
{
    for (unsigned i = 2; i <= 3; ++i) {
        if (mock::endpoint_ids[i] == id) {
            *object = i;
            *type = i == 2 ? kMIDIObjectType_Source : kMIDIObjectType_Destination;
            return 0;
        }
    }
    return kMIDIObjectNotFound;
}
OSStatus MIDIObjectSetIntegerProperty(MIDIObjectRef object, CFStringRef, SInt32 value)
{
    mock::endpoint_ids[object] = value;
    return 0;
}
OSStatus MIDIObjectGetIntegerProperty(MIDIObjectRef object, CFStringRef, SInt32 *value)
{
    *value = mock::endpoint_ids[object];
    return 0;
}
OSStatus MIDISourceCreateWithProtocol(MIDIClientRef, CFStringRef, MIDIProtocolID, MIDIEndpointRef *source)
{
    ++mock::midi_sources;
    *source = 2;
    return 0;
}
OSStatus MIDIDestinationCreateWithProtocol(MIDIClientRef, CFStringRef, MIDIProtocolID,
                                          MIDIEndpointRef *dest, MIDIReceiveBlock callback)
{
    ++mock::midi_destinations;
    *dest = 3;
    mock::receive = Block_copy(callback);
    return 0;
}
OSStatus MIDIReceivedEventList(MIDIEndpointRef, const MIDIEventList *events)
{
    const auto *packet = &events->packet[0];
    for (UInt32 i = 0; i < events->numPackets; ++i, packet = MIDIEventPacketNext(packet))
        for (UInt32 j = 0; j < packet->wordCount; ++j)
            mock::midi.push_back(packet->words[j]);
    return 0;
}

int main(int argc, char **)
{
    mock::test_timeouts = argc > 1;
    char name[] = "tranzport_bridge";
    char run[] = "--run";
    char *argv[] = {name, run, nullptr};
    const auto status = tranzport_bridge_main(2, argv);
    const std::vector<UInt32> expected = {0x2090797f, 0x20907900, 0x20905e7f, 0x20905e00};
    const bool transport = mock::test_timeouts
        ? mock::scans == 2 && mock::writes == 5 && mock::midi.empty()
        : mock::scans == 4 && mock::midi == expected;
    const bool pass = status == 0 && transport && mock::claims == 2 &&
                      mock::releases == 2 && mock::closes == 2 && mock::context_exited &&
                      mock::midi_sources == 1 && mock::midi_destinations == 1 &&
                      mock::endpoint_ids[2] == 0x54505A01 && mock::endpoint_ids[3] == 0x54505A02 &&
                      mock::disposed_ports == 2;
    if (!pass)
        std::fprintf(stderr, "Reconnect/shutdown mismatch: status=%d scans=%u claims=%u "
                     "releases=%u closes=%u MIDI messages=%zu\n",
                     status, mock::scans, mock::claims, mock::releases, mock::closes, mock::midi.size());
    return pass ? 0 : 1;
}
