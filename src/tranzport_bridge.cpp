#include "tranzport_instance_lock.hpp"
#include "tranzport_link_input.hpp"
#include "tranzport_log_gate.hpp"
#include "tranzport_meter_trace.hpp"
#include "tranzport_midi_identity.hpp"
#include "tranzport_midi_input.hpp"
#include "tranzport_midi_output.hpp"
#include "tranzport_ump.hpp"
#include "tranzport_usb_retry.hpp"

#include <CoreMIDI/CoreMIDI.h>
#include <libusb.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <csignal>
#include <cstdio>
#include <poll.h>
#include <string_view>
#include <thread>

namespace tranzport { int reaper_pid(); }

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
constexpr unsigned char usb_in = 0x81;
constexpr unsigned char usb_out = 0x02;
constexpr int usb_interface = 0;
volatile std::sig_atomic_t stopped = 0;

void stop(int) { stopped = 1; }

struct ManagedRun {
    bool enabled;

    void status(const char *key, const char *value) const
    {
        if (!enabled)
            return;
        std::printf("%s\t%s\n", key, value);
        std::fflush(stdout);
    }

    bool stopping() const
    {
        if (stopped)
            return true;
        if (!enabled)
            return false;
        pollfd parent{STDIN_FILENO, POLLIN, 0};
        return poll(&parent, 1, 0) > 0 && (parent.revents & (POLLHUP | POLLERR | POLLNVAL));
    }
};

bool usb_ok(int result, const char *operation)
{
    if (result != LIBUSB_SUCCESS)
        std::fprintf(stderr, "%s: %s (%d)\n", operation, libusb_error_name(result), result);
    return result == LIBUSB_SUCCESS;
}

bool recoverable_transport_error(int rc)
{
    return rc == LIBUSB_ERROR_NO_DEVICE || rc == LIBUSB_ERROR_IO ||
        rc == LIBUSB_ERROR_PIPE || rc == LIBUSB_ERROR_OVERFLOW;
}

bool supported(const libusb_config_descriptor &config)
{
    if (config.bConfigurationValue != 1)
        return false;
    for (unsigned i = 0; i < config.bNumInterfaces; ++i) {
        const auto &iface = config.interface[i];
        for (int j = 0; j < iface.num_altsetting; ++j) {
            const auto &alt = iface.altsetting[j];
            if (alt.bInterfaceNumber != usb_interface || alt.bAlternateSetting != 0)
                continue;
            bool in = false, out = false;
            for (unsigned k = 0; k < alt.bNumEndpoints; ++k) {
                const auto &ep = alt.endpoint[k];
                if ((ep.bmAttributes & LIBUSB_TRANSFER_TYPE_MASK) != LIBUSB_TRANSFER_TYPE_INTERRUPT ||
                    (ep.wMaxPacketSize & 0x7ffU) != tranzport::report_size)
                    continue;
                in |= ep.bEndpointAddress == usb_in;
                out |= ep.bEndpointAddress == usb_out;
            }
            if (in && out)
                return true;
        }
    }
    return false;
}

struct Usb {
    libusb_context *context = nullptr;
    libusb_device_handle *handle = nullptr;
    bool claimed = false;
    tranzport::LogGate attach_warning;

    ~Usb()
    {
        detach();
        if (context)
            libusb_exit(context);
    }

    void detach()
    {
        if (claimed) {
            const int rc = libusb_release_interface(handle, usb_interface);
            if (rc != LIBUSB_ERROR_NO_DEVICE)
                usb_ok(rc, "Release TranzBridge");
            claimed = false;
        }
        if (handle) {
            libusb_close(handle);
            handle = nullptr;
        }
    }

    bool open_receiver(libusb_device *device)
    {
        libusb_config_descriptor *config = nullptr;
        const int config_rc = libusb_get_active_config_descriptor(device, &config);
        if (config_rc != LIBUSB_SUCCESS)
            return attach_error(config_rc, "Read USB configuration");
        const bool matches = supported(*config);
        libusb_free_config_descriptor(config);
        if (!matches) {
            if (attach_warning.allow(Clock::now()))
                std::fputs("Unexpected TranzBridge USB configuration or endpoints.\n", stderr);
            return false;
        }
        const int open_rc = libusb_open(device, &handle);
        if (open_rc != LIBUSB_SUCCESS)
            return attach_error(open_rc, "Open TranzBridge");
        const int claim_rc = libusb_claim_interface(handle, usb_interface);
        if (claim_rc != LIBUSB_SUCCESS) {
            detach();
            return attach_error(claim_rc, "Claim interface 0");
        }
        claimed = true;
        return true;
    }

    bool attach_error(int rc, const char *operation)
    {
        if (attach_warning.allow(Clock::now()))
            usb_ok(rc, operation);
        return false;
    }

    bool start()
    {
        return usb_ok(libusb_init(&context), "libusb_init");
    }

    bool attach()
    {
        libusb_device **devices = nullptr;
        const auto count = libusb_get_device_list(context, &devices);
        if (count < 0)
            return attach_error(static_cast<int>(count), "List USB devices");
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
        if (matches > 1 && attach_warning.allow(Clock::now()))
            std::fprintf(stderr, "Connect only one TranzBridge 165b:8101; found %u.\n", matches);
        const bool ready = matches == 1 && open_receiver(receiver);
        libusb_free_device_list(devices, 1);
        return ready;
    }
};

// CoreMIDI receive blocks do not do USB I/O, logging, allocation or waiting.
class Inbox {
public:
    void receive(const MIDIEventList &events)
    {
        if (events.protocol != kMIDIProtocol_1_0)
            return;
        if (producer_.test_and_set(std::memory_order_acquire)) {
            overflow.store(true);
            return;
        }
        auto *packet = &events.packet[0];
        for (UInt32 i = 0; i < events.numPackets; ++i, packet = MIDIEventPacketNext(packet)) {
            // Apple's list packs variable-length packets contiguously.
            const auto *words = reinterpret_cast<const UInt32 *>(
                reinterpret_cast<const unsigned char *>(packet) + offsetof(MIDIEventPacket, words));
            for (std::size_t j = 0; j < packet->wordCount;) {
                const auto first = words[j];
                const auto count = tranzport::ump_words(first);
                if (count > packet->wordCount - j)
                    break;
                const auto type = first >> 28;
                if ((type == 2 || type == 3) &&
                    !push({first, type == 3 ? words[j + 1] : 0})) {
                    overflow.store(true);
                    producer_.clear(std::memory_order_release);
                    return;
                }
                j += count;
            }
        }
        producer_.clear(std::memory_order_release);
    }

    bool pop(tranzport::Ump &message)
    {
        const auto at = read_.load(std::memory_order_relaxed);
        if (at == write_.load(std::memory_order_acquire))
            return false;
        message = messages_[at];
        read_.store((at + 1) % messages_.size(), std::memory_order_release);
        return true;
    }

    std::atomic<bool> overflow{false};

private:
    bool push(tranzport::Ump message)
    {
        const auto at = write_.load(std::memory_order_relaxed);
        const auto next = (at + 1) % messages_.size();
        if (next == read_.load(std::memory_order_acquire))
            return false;
        messages_[at] = message;
        write_.store(next, std::memory_order_release);
        return true;
    }

    static_assert(std::atomic<std::size_t>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);
    std::array<tranzport::Ump, 1024> messages_{};
    std::atomic<std::size_t> read_{0}, write_{0};
    std::atomic_flag producer_ = ATOMIC_FLAG_INIT;
};

bool midi_ok(OSStatus result, const char *operation)
{
    if (result)
        std::fprintf(stderr, "%s: OSStatus %d\n", operation, static_cast<int>(result));
    return result == 0;
}

bool endpoint_exists(bool source, CFStringRef name)
{
    const auto count = source ? MIDIGetNumberOfSources() : MIDIGetNumberOfDestinations();
    for (ItemCount i = 0; i < count; ++i) {
        const auto endpoint = source ? MIDIGetSource(i) : MIDIGetDestination(i);
        CFStringRef existing = nullptr;
        if (MIDIObjectGetStringProperty(endpoint, kMIDIPropertyName, &existing) == 0 && existing) {
            const bool match = CFEqual(existing, name);
            CFRelease(existing);
            if (match)
                return true;
        }
    }
    return false;
}

struct Midi {
    MIDIClientRef client = 0;
    MIDIEndpointRef source = 0, dest = 0;

    ~Midi()
    {
        if (dest)
            MIDIEndpointDispose(dest);
        if (source)
            MIDIEndpointDispose(source);
        if (client)
            MIDIClientDispose(client);
    }

    bool start(Inbox *inbox)
    {
        const auto from_surface = CFSTR("TranzPort to REAPER");
        const auto to_surface = CFSTR("REAPER to TranzPort");
        if (endpoint_exists(true, from_surface) || endpoint_exists(false, to_surface)) {
            std::fputs("A TranzPort MIDI port is already running; stop the probe or other bridge.\n", stderr);
            return false;
        }
        return midi_ok(MIDIClientCreate(CFSTR("TranzPort USB Bridge"), nullptr, nullptr, &client),
                       "Create CoreMIDI client") &&
               midi_ok(MIDISourceCreateWithProtocol(client, from_surface, kMIDIProtocol_1_0, &source),
                       "Create TranzPort MIDI source") &&
               midi_ok(tranzport::assign_port_id(source, tranzport::to_reaper_id),
                       "Assign TranzPort MIDI source ID") &&
               midi_ok(MIDIDestinationCreateWithProtocol(client, to_surface, kMIDIProtocol_1_0, &dest,
                           ^(const MIDIEventList *events, void *) { inbox->receive(*events); }),
                       "Create TranzPort MIDI destination") &&
               midi_ok(tranzport::assign_port_id(dest, tranzport::from_reaper_id),
                       "Assign TranzPort MIDI destination ID");
    }

    bool send(const tranzport::Event &event, std::uint32_t &held, bool reverse_jog, bool trace)
    {
        MIDIEventList list{};
        auto *packet = MIDIEventListInit(&list, kMIDIProtocol_1_0);
        auto updated = held;
        tranzport::input_to_midi(event, updated, reverse_jog, [&](tranzport::ShortMidi msg) {
            const UInt32 word = 0x20000000U | (static_cast<UInt32>(msg.status) << 16) |
                (static_cast<UInt32>(msg.data1) << 8) | msg.data2;
            if (packet)
                packet = MIDIEventListAdd(&list, sizeof list, packet, 0, 1, &word);
            if (trace)
                std::fprintf(stderr, "USB input -> MIDI %02X %02X %02X\n",
                             unsigned(msg.status), unsigned(msg.data1), unsigned(msg.data2));
        });
        if (!packet) {
            std::fputs("Could not build MIDI event list.\n", stderr);
            return false;
        }
        if (list.numPackets &&
            !midi_ok(MIDIReceivedEventList(source, &list), "Publish TranzPort MIDI input")) {
            // Preserve releases for the shutdown path even if the send failed.
            held |= updated;
            return false;
        }
        held = updated;
        return true;
    }
};

int bridge(Usb &usb, Midi &midi, Inbox &inbox, bool reverse, bool trace, bool trace_meter,
           ManagedRun managed)
{
    tranzport::LinkInput decoder;
    tranzport::UmpFeedback assembler;
    tranzport::Feedback feedback;
    tranzport::MeterTrace meter(feedback, trace_meter);
    std::uint32_t held = 0;
    bool online = false;
    bool offline_reported = false;
    tranzport::UsbRetry output_retry;
    tranzport::LogGate usb_reopen_log, usb_connected_log, usb_waiting_log;
    tranzport::LogGate radio_online_log, radio_offline_log, write_warning;
    auto next_write = Clock::now();
    auto retry_after = Clock::now();
    auto next_scan = Clock::now();
    auto next_peer_check = Clock::now() + 250ms;
    int peer = tranzport::reaper_pid();
    bool waiting = false;
    int result = 0;

    managed.status("receiver", "waiting");
    managed.status("handheld", "unavailable");
    if (!peer) {
        feedback.clear();
        std::fputs("Waiting for REAPER; MIDI ports are available.\n", stderr);
    }

    const auto disconnected = [&](const char *reason, bool removed = false) {
        const bool released = midi.send({tranzport::Kind::offline}, held, reverse, trace);
        online = false;
        offline_reported = false;
        decoder.lost();
        feedback.invalidate();
        meter.reset_usb();
        output_retry.reset();
        next_write = retry_after = Clock::now();
        next_scan = Clock::now() + 500ms;
        usb.detach();
        managed.status("receiver", "waiting");
        managed.status("handheld", "unavailable");
        if (removed) {
            usb_connected_log = {};
            radio_online_log = {};
        }
        if (removed || trace || usb_reopen_log.allow(Clock::now()))
            std::fprintf(stderr, "Reopening TranzBridge: %s.\n", reason);
        return released;
    };

    while (!managed.stopping()) {
        if (inbox.overflow.load()) {
            std::fputs("MIDI feedback queue overrun; stopping rather than using incomplete feedback.\n",
                       stderr);
            result = 1;
            break;
        }
        tranzport::Ump message{};
        if (Clock::now() >= next_peer_check) {
            next_peer_check = Clock::now() + 250ms;
            const int current = tranzport::reaper_pid();
            if (current != peer) {
                if (peer) {
                    if (!midi.send({tranzport::Kind::offline}, held, reverse, trace)) {
                        result = 1;
                        break;
                    }
                    assembler = {};
                    feedback.clear();
                    meter.reset_midi();
                    if (!current) {
                        // Discard already queued traffic from the closing peer.
                        for (unsigned i = 0; i < 1024 && inbox.pop(message); ++i) {}
                        std::fputs("REAPER closed; clearing feedback and keeping MIDI ports.\n", stderr);
                    }
                }
                decoder.lost();
                if (current)
                    std::fputs("REAPER available; accepting fresh input and feedback.\n", stderr);
                peer = current;
            }
        }
        if (peer)
            for (unsigned i = 0; i < 1024 && inbox.pop(message); ++i)
                assembler.consume(message, meter);

        if (!usb.handle && Clock::now() >= next_scan) {
            next_scan = Clock::now() + 1s;
            if (usb.attach()) {
                managed.status("receiver", "connected");
                managed.status("handheld", "waiting");
                if (trace || usb_connected_log.allow(Clock::now()))
                    std::fputs("TranzBridge connected; waiting for the handheld.\n", stderr);
                waiting = false;
            }
        }
        if (!usb.handle) {
            if (!waiting) {
                if (trace || usb_waiting_log.allow(Clock::now()))
                    std::fputs("Waiting for a TranzBridge receiver.\n", stderr);
                waiting = true;
            }
            std::this_thread::sleep_for(80ms);
            continue;
        }

        // An interrupt read still completes immediately for a hardware event.
        // When idle, avoid waking up every USB poll interval just to re-submit it.
        constexpr auto idle_wait = 80ms;
        tranzport::OutputReport output{};
        auto wait = idle_wait;
        if (online && feedback.next(output)) {
            const auto until_write = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::max(next_write, retry_after) - Clock::now());
            wait = std::clamp(until_write, 5ms, idle_wait);
        }
        unsigned char input[tranzport::report_size];
        int received = 0;
        const int read = libusb_interrupt_transfer(usb.handle, usb_in, input,
                                                    sizeof input, &received,
                                                    static_cast<unsigned>(wait.count()));
        if (managed.stopping())
            break;
        if (recoverable_transport_error(read)) {
            if (disconnected(libusb_error_name(read), read == LIBUSB_ERROR_NO_DEVICE))
                continue;
            result = 1;
            break;
        }
        if (read != LIBUSB_SUCCESS && read != LIBUSB_ERROR_TIMEOUT && read != LIBUSB_ERROR_INTERRUPTED) {
            usb_ok(read, "Read TranzBridge 0x81");
            result = 1;
            break;
        }
        if ((read == LIBUSB_SUCCESS || read == LIBUSB_ERROR_TIMEOUT) &&
            received == static_cast<int>(sizeof input)) {
            const auto event = decoder.consume(input, sizeof input);
            if ((event.kind == tranzport::Kind::input || event.kind == tranzport::Kind::online) && !online) {
                online = true;
                offline_reported = false;
                managed.status("handheld", "online");
                if (trace || radio_online_log.allow(Clock::now()))
                    std::fputs("Handheld online.\n", stderr);
            } else if (event.kind == tranzport::Kind::offline) {
                if (!offline_reported) {
                    managed.status("handheld", "offline");
                    offline_reported = true;
                }
                if (online) {
                    online = false;
                    feedback.invalidate();
                    meter.reset_usb();
                    retry_after = Clock::now();
                    output_retry.reset();
                    if (trace || radio_offline_log.allow(Clock::now()))
                        std::fputs("Handheld offline; pausing USB output.\n", stderr);
                }
            }
            if (peer && !midi.send(event, held, reverse, trace)) {
                result = 1;
                break;
            }
        }

        const auto now = Clock::now();
        if (!managed.stopping() && online && now >= next_write && now >= retry_after && feedback.next(output)) {
            int written = 0;
            const int rc = libusb_interrupt_transfer(usb.handle, usb_out, output.data(),
                                                     output.size(), &written, 100);
            next_write = Clock::now() + 20ms;
            if (rc == LIBUSB_SUCCESS && written == static_cast<int>(output.size())) {
                feedback.sent(output);
                meter.usb_sent(output);
                output_retry.reset();
                if (trace) {
                    std::fputs("MIDI feedback -> USB", stderr);
                    for (const auto byte : output)
                        std::fprintf(stderr, " %02X", unsigned(byte));
                    std::fputc('\n', stderr);
                }
            } else if (recoverable_transport_error(rc)) {
                if (disconnected(libusb_error_name(rc), rc == LIBUSB_ERROR_NO_DEVICE))
                    continue;
                result = 1;
                break;
            } else if (rc == LIBUSB_ERROR_TIMEOUT || rc == LIBUSB_SUCCESS) {
                const auto delay = output_retry.failure();
                if (output_retry.should_reopen()) {
                    if (disconnected("repeated incomplete feedback transfers"))
                        continue;
                    result = 1;
                    break;
                }
                if (trace || write_warning.allow(Clock::now()))
                    std::fprintf(stderr, "USB feedback incomplete (%s; %d of %zu bytes); retrying.\n",
                                 libusb_error_name(rc), written, output.size());
                retry_after = Clock::now() + delay;
            } else if (rc != LIBUSB_ERROR_INTERRUPTED) {
                usb_ok(rc, "Write TranzBridge 0x02");
                result = 1;
                break;
            }
        }
    }

    if (!midi.send({tranzport::Kind::offline}, held, reverse, trace))
        result = 1;
    return result;
}
} // namespace

int main(int argc, char **argv)
{
    constexpr auto usage = "Usage: tranzport_bridge --run [--reverse-jog] [--trace] [--trace-meter]\n"
                           "Bridges the physical TranzBridge and the native REAPER surface.\n";
    const auto arg = [&](int i) { return std::string_view(argv[i]); };
    if (argc == 2 && arg(1) == "--help") {
        std::fputs(usage, stdout);
        return 0;
    }
    if (argc < 2 || arg(1) != "--run") {
        std::fputs(usage, stderr);
        return 2;
    }
    bool reverse = false, trace = false, trace_meter = false, managed = false;
    for (int i = 2; i < argc; ++i) {
        if (arg(i) == "--reverse-jog" && !reverse)
            reverse = true;
        else if (arg(i) == "--trace" && !trace)
            trace = true;
        else if (arg(i) == "--trace-meter" && !trace_meter)
            trace_meter = true;
        else if (arg(i) == "--managed" && !managed)
            managed = true;
        else {
            std::fputs(usage, stderr);
            return 2;
        }
    }
    if (std::signal(SIGINT, stop) == SIG_ERR || std::signal(SIGTERM, stop) == SIG_ERR)
        return 1;
    if (managed && std::signal(SIGPIPE, SIG_IGN) == SIG_ERR)
        return 1;
#ifndef TRANZPORT_FAKE_BRIDGE
    tranzport::InstanceLock instance;
    if (!instance.acquire())
        return 1;
#endif
    Usb usb;
    static Inbox inbox; // Outlives CoreMIDI callbacks during shutdown.
    Midi midi;
    if (!usb.start() || !midi.start(&inbox))
        return 1;

    std::fputs("Bridge ready. REAPER input: TranzPort to REAPER; output: REAPER to TranzPort.\n",
               stderr);
    ManagedRun communication{managed};
    communication.status("bridge", "running");
    return bridge(usb, midi, inbox, reverse, trace, trace_meter, communication);
}
