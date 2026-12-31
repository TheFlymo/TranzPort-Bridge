#include <chrono>
#include <cstdio>
#include <cstring>
#include <poll.h>
#include <thread>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc != 3 || std::strcmp(argv[1], "--run") || std::strcmp(argv[2], "--managed"))
        return 2;

    std::fputs("fixture diagnostic\n", stderr);
    std::fputs("bridge\trunning\nreceiver\tconnected\nhandheld\toff", stdout);
    std::fflush(stdout);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    std::puts("line");
    std::fflush(stdout);
    std::this_thread::sleep_for(std::chrono::milliseconds(160));
    std::puts("handheld\tonline");
    std::fflush(stdout);
    pollfd parent{STDIN_FILENO, POLLIN, 0};
    return poll(&parent, 1, 5000) > 0 && (parent.revents & POLLHUP) ? 0 : 1;
}
