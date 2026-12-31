#include <CoreMIDI/CoreMIDI.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <thread>
#include <unistd.h>

namespace {
static_assert(std::atomic<bool>::is_always_lock_free);
std::atomic<bool> play_requested{false};
std::atomic<bool> stop_requested{false};
std::atomic<bool> quit_requested{false};

void handle_signal(int signal)
{
    if (signal == SIGUSR1)
        play_requested.store(true);
    else if (signal == SIGUSR2)
        stop_requested.store(true);
    else
        quit_requested.store(true);
}

void print_midi_feedback(const MIDIEventList *events)
{
    // Keep each packet on one line even when a transport command is logged.
    flockfile(stdout);
    const auto *packet = &events->packet[0];
    for (UInt32 i = 0; i < events->numPackets; ++i, packet = MIDIEventPacketNext(packet)) {
        std::printf("Feedback %llu:", static_cast<unsigned long long>(packet->timeStamp));
        for (UInt32 j = 0; j < packet->wordCount; ++j)
            std::printf(" %08X", static_cast<unsigned>(packet->words[j]));
        std::putchar('\n');
    }
    std::fflush(stdout);
    funlockfile(stdout);
}

bool check(const char *operation, OSStatus status)
{
    if (status)
        std::fprintf(stderr, "%s failed: OSStatus %d\n", operation, static_cast<int>(status));
    return status == 0;
}

struct CoreMIDI {
    MIDIClientRef client = 0;
    MIDIEndpointRef source = 0;
    MIDIEndpointRef destination = 0;

    ~CoreMIDI()
    {
        if (destination)
            MIDIEndpointDispose(destination);
        if (source)
            MIDIEndpointDispose(source);
        if (client)
            MIDIClientDispose(client);
    }

    bool start()
    {
        return check("MIDIClientCreate", MIDIClientCreate(CFSTR("TranzPort REAPER Probe"),
                                                           nullptr, nullptr, &client)) &&
               check("MIDISourceCreateWithProtocol",
                     MIDISourceCreateWithProtocol(client, CFSTR("TranzPort to REAPER"),
                                                  kMIDIProtocol_1_0, &source)) &&
               check("MIDIDestinationCreateWithProtocol",
                     MIDIDestinationCreateWithProtocol(client, CFSTR("REAPER to TranzPort"),
                         kMIDIProtocol_1_0, &destination,
                         ^(const MIDIEventList *events, void *) { print_midi_feedback(events); }));
    }

    bool send_transport(bool play) const
    {
        const UInt8 note = play ? 0x5e : 0x5d;
        const UInt32 words[] = {
            MIDI1UPNoteOn(0, 0, note, 0x7f),
            MIDI1UPNoteOn(0, 0, note, 0x00),
        };
        MIDIEventList events{};
        auto *packet = MIDIEventListInit(&events, kMIDIProtocol_1_0);
        if (!MIDIEventListAdd(&events, sizeof events, packet, 0, 2, words)) {
            std::fputs("Could not prepare transport event list.\n", stderr);
            return false;
        }
        if (!check("MIDIReceivedEventList", MIDIReceivedEventList(source, &events)))
            return false;
        std::printf("Sent %s: 90 %02X 7F / 90 %02X 00\n", play ? "Play" : "Stop",
                    static_cast<unsigned>(note), static_cast<unsigned>(note));
        return true;
    }
};
} // namespace

int main()
{
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    if (std::signal(SIGUSR1, handle_signal) == SIG_ERR ||
        std::signal(SIGUSR2, handle_signal) == SIG_ERR ||
        std::signal(SIGINT, handle_signal) == SIG_ERR ||
        std::signal(SIGTERM, handle_signal) == SIG_ERR) {
        std::fputs("Could not register probe signal handlers.\n", stderr);
        return 1;
    }

    CoreMIDI midi;
    if (!midi.start())
        return 1;

    const long pid = getpid();
    std::printf("Ready (PID %ld). REAPER input: TranzPort to REAPER\n", pid);
    std::puts("REAPER output: REAPER to TranzPort");
    std::printf("Play: kill -USR1 %ld | Stop: kill -USR2 %ld | Quit: kill -TERM %ld\n",
                pid, pid, pid);
    std::puts("MIDI only. No USB access.");

    while (!quit_requested.load()) {
        if (play_requested.exchange(false) && !midi.send_transport(true))
            return 1;
        if (stop_requested.exchange(false) && !midi.send_transport(false))
            return 1;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return 0;
}
