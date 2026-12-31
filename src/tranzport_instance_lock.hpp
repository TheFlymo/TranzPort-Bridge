#pragma once

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace tranzport {

class InstanceLock {
public:
    InstanceLock() = default;
    InstanceLock(const InstanceLock &) = delete;
    InstanceLock &operator=(const InstanceLock &) = delete;
    ~InstanceLock() { if (fd_ >= 0) close(fd_); }

    bool acquire(const char *filename = "com.tranzport.bridge.lock")
    {
        if (fd_ >= 0)
            return true;
        char directory[1024];
        const auto size = confstr(_CS_DARWIN_USER_TEMP_DIR, directory, sizeof directory);
        if (!size || size > sizeof directory || directory[0] != '/') {
            std::fputs("TranzPort: cannot find the private user temporary directory.\n", stderr);
            return false;
        }
        const std::string path = std::string(directory) + "/" + filename;
        const int fd = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) {
            std::fprintf(stderr, "TranzPort: cannot open instance lock: %s\n", std::strerror(errno));
            return false;
        }
        struct stat info{};
        if (fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_uid != getuid() ||
            (info.st_mode & (S_IWGRP | S_IWOTH))) {
            std::fputs("TranzPort: instance lock has unexpected ownership or permissions.\n", stderr);
            close(fd);
            return false;
        }
        if (flock(fd, LOCK_EX | LOCK_NB)) {
            if (errno == EWOULDBLOCK)
                std::fputs("TranzPort: another instance already holds the lock.\n", stderr);
            else
                std::fprintf(stderr, "TranzPort: cannot lock instance file: %s\n", std::strerror(errno));
            close(fd);
            return false;
        }
        fd_ = fd; // Never unlink this file: a waiter could still hold its inode.
        return true;
    }

private:
    int fd_ = -1;
};

} // namespace tranzport
