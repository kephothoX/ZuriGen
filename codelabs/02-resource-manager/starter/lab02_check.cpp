// ---------------------------------------------------------------------------
// Lab 02 -- lab02_check: automated assessment for the status resource manager.
//
// Uses only ordinary POSIX calls (open/read/write/close).  That is the point
// of a resource manager: clients need nothing QNX-specific.
//
// Run it on the QNX target after starting lab02_status_resmgr.
// ---------------------------------------------------------------------------
#include "../../common/lab_check.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

constexpr const char* kPath = "/dev/zglab/status";

/// Read the whole status text, `chunk` bytes at a time.
std::string read_status(std::size_t chunk) {
    const int fd = open(kPath, O_RDONLY);
    if (fd == -1) return {};
    std::string text;
    char buf[256];
    ssize_t n;
    while ((n = read(fd, buf, std::min(chunk, sizeof(buf)))) > 0) text.append(buf, static_cast<std::size_t>(n));
    close(fd);
    return text;
}

long field(const std::string& text, const std::string& key) {
    const auto pos = text.find(key + "=");
    return pos == std::string::npos ? -1 : std::atol(text.c_str() + pos + key.size() + 1);
}

}  // namespace

int main() {
    lab::step("Reading works like any file");
    std::string first;
    for (int attempt = 0; attempt < 20 && first.empty(); ++attempt) {
        first = read_status(256);
        if (first.empty()) usleep(100'000);   // resource manager may still be starting
    }
    lab::check("open + read " + std::string(kPath), !first.empty());
    lab::check("status text has the expected fields",
               first.find("lab02 status") == 0 && field(first, "reads") >= 1 &&
               first.find("writable=no") != std::string::npos);

    lab::step("Each open gets a fresh snapshot");
    const std::string second = read_status(256);
    lab::check("read counter advanced", field(second, "reads") == field(first, "reads") + 1,
               "reads " + std::to_string(field(first, "reads")) + " -> " +
               std::to_string(field(second, "reads")));

    lab::step("Small reads assemble the same text (offset handling)");
    const std::string chunked = read_status(3);
    lab::check("3-byte reads return a complete status",
               chunked.find("writable=no\n") != std::string::npos &&
               field(chunked, "reads") == field(second, "reads") + 1);

    lab::step("Clients cannot change anything");
    errno = 0;
    const int wfd = open(kPath, O_WRONLY);
    lab::check("open for writing is refused", wfd == -1 && errno == EROFS,
               std::string("errno=") + std::strerror(errno));
    if (wfd != -1) close(wfd);
    errno = 0;
    const int rwfd = open(kPath, O_RDWR);
    lab::check("open for read+write is refused", rwfd == -1 && errno == EROFS);
    if (rwfd != -1) close(rwfd);

    const int rfd = open(kPath, O_RDONLY);
    errno = 0;
    const ssize_t written = rfd == -1 ? 0 : write(rfd, "x", 1);
    lab::check("write() on a read-only descriptor fails", rfd != -1 && written == -1,
               std::string("errno=") + std::strerror(errno));
    if (rfd != -1) close(rfd);

    return lab::finish("LAB02");
}
