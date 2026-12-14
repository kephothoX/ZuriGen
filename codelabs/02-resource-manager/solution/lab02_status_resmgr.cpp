// ---------------------------------------------------------------------------
// Lab 02 -- lab02_status_resmgr: a read-only QNX resource manager.
//
// A resource manager is an ordinary process that owns part of the path
// space.  When any program opens /dev/zglab/status, the QNX process manager
// routes the open, read and close messages to this process, and we answer
// them.  `cat /dev/zglab/status` works with no special client library.
//
// The QNX resource-manager library does most of the work:
//   dispatch_create()   a channel + dispatch structure for incoming messages
//   iofunc_func_init()  default handlers for every POSIX I/O message
//   resmgr_attach()     claim the path /dev/zglab/status
//   dispatch_block() / dispatch_handler()   the receive-and-dispatch loop
// We override only two handlers:
//   open  -> refuse write access (read-only, even for root)
//   read  -> return the current status text
//
// Run it on the QNX target:   lab02_status_resmgr &
// ---------------------------------------------------------------------------

// Our handlers take typed pointers; these must be defined before the headers.
#define RESMGR_OCB_T    struct _iofunc_ocb
#define RESMGR_HANDLE_T struct _iofunc_attr

#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/stat.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

namespace {

constexpr const char* kPath = "/dev/zglab/status";

// What we report.  A real supervisor would expose its policy version, last
// verdict and request sequence; the agent's /dev/zg/status does exactly that.
struct Status {
    unsigned long reads{0};
    timespec      started{};
} g_status;

std::string render_status() {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    const long uptime_ms = (now.tv_sec - g_status.started.tv_sec) * 1000 +
                           (now.tv_nsec - g_status.started.tv_nsec) / 1'000'000;
    char text[160];
    std::snprintf(text, sizeof(text),
                  "lab02 status\nuptime_ms=%ld\nreads=%lu\nwritable=no\n",
                  uptime_ms, g_status.reads);
    return text;
}

/// open(): allow reading only.  Mode bits (0444) alone do not stop root,
/// so the request's access flags are checked explicitly.
int on_open(resmgr_context_t* ctp, io_open_t* msg, iofunc_attr_t* attr, void* extra) {
    if (msg->connect.ioflag & _IO_FLAG_WR) {
        return EROFS;   // open() in the client fails with errno EROFS
    }
    return iofunc_open_default(ctp, msg, attr, extra);
}

/// read(): copy the part of the status text the client asked for.
int on_read(resmgr_context_t* ctp, io_read_t* msg, iofunc_ocb_t* ocb) {
    // Standard checks: the file is open for reading, no unsupported xtype.
    const int status = iofunc_read_verify(ctp, msg, ocb, nullptr);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;

    // Take the snapshot when a client starts reading (offset 0) and serve
    // later chunks from it, so small reads assemble one consistent text.
    // (One snapshot is shared: fine for this single-threaded lab server.)
    static std::string snapshot;
    if (ocb->offset == 0) {
        ++g_status.reads;
        snapshot = render_status();
    }
    const std::string& text = snapshot;

    // ocb->offset is this client's position in the "file".
    const auto offset = static_cast<std::size_t>(ocb->offset);
    std::size_t nbytes = 0;
    if (offset < text.size()) {
        nbytes = std::min<std::size_t>(msg->i.nbytes, text.size() - offset);
        resmgr_msgwrite(ctp, text.data() + offset, nbytes, 0);   // copy into the client's buffer
        ocb->offset += static_cast<off64_t>(nbytes);
    }
    _IO_SET_READ_NBYTES(ctp, static_cast<int>(nbytes));   // 0 bytes = end of file
    return _RESMGR_NPARTS(0);                             // data already written
}

}  // namespace

int main() {
    clock_gettime(CLOCK_MONOTONIC, &g_status.started);

    dispatch_t* dpp = dispatch_create();
    if (dpp == nullptr) {
        std::perror("lab02: dispatch_create");
        return 1;
    }

    // Start from the library's default handlers, then replace open and read.
    resmgr_connect_funcs_t connect_funcs;
    resmgr_io_funcs_t      io_funcs;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &io_funcs);
    connect_funcs.open = on_open;
    io_funcs.read      = on_read;

    // The attribute structure describes the "file": a read-only character device.
    static iofunc_attr_t attr;
    iofunc_attr_init(&attr, S_IFCHR | 0444, nullptr, nullptr);

    resmgr_attr_t resmgr_attr;
    std::memset(&resmgr_attr, 0, sizeof(resmgr_attr));
    resmgr_attr.nparts_max   = 1;
    resmgr_attr.msg_max_size = 2048;   // bounded message size

    if (resmgr_attach(dpp, &resmgr_attr, kPath, _FTYPE_ANY, 0,
                      &connect_funcs, &io_funcs, &attr) == -1) {
        std::perror("lab02: resmgr_attach");
        return 1;
    }
    std::printf("lab02_status_resmgr: serving %s\n", kPath);
    std::fflush(stdout);

    // Receive-and-dispatch loop: the library calls our handlers.
    dispatch_context_t* ctp = dispatch_context_alloc(dpp);
    for (;;) {
        ctp = dispatch_block(ctp);
        if (ctp == nullptr) {
            if (errno == EINTR) continue;
            std::perror("lab02: dispatch_block");
            return 1;
        }
        dispatch_handler(ctp);
    }
}
