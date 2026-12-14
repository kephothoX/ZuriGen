#pragma once
// ---------------------------------------------------------------------------
// Lab 01 -- the message format shared by lab01_server and lab01_client.
//
// QNX message passing copies raw bytes from the client's buffer into the
// server's buffer.  Both sides therefore agree on fixed-size structs:
// no pointers, no std::string, nothing whose size can change.
// ---------------------------------------------------------------------------

#include <cstdint>

namespace lab01 {

/// Name the server registers with name_attach(); clients find it with name_open().
/// It appears in the file system as /dev/name/local/zg-lab01.
inline constexpr const char* kServiceName = "zg-lab01";

inline constexpr uint16_t kProtocolVersion = 1;

/// Our message types start at 0x2000.  Values below _IO_MAX belong to the
/// QNX I/O protocol (for example the _IO_CONNECT that name_open() sends),
/// so ours can never be confused with them.
enum MessageType : uint16_t {
    kSpeedCheck = 0x2001,   ///< "may I drive at this speed?"
    kShutdown   = 0x2002,   ///< ask the server to exit (used by the lab check)
};

/// The policy rule this server enforces (same limit as the real policy).
inline constexpr int32_t kMaxSpeedMmPerS = 600;

/// Client -> server.  Exactly 16 bytes; the server rejects any other size.
struct Request {
    uint16_t type;            ///< MessageType
    uint16_t version;         ///< kProtocolVersion
    uint32_t sequence;        ///< must increase with every request
    int32_t  speed_mm_per_s;  ///< requested speed
    uint32_t reserved;        ///< must be zero (room for future fields)
};
static_assert(sizeof(Request) == 16, "Request must stay 16 bytes");

enum Verdict : int32_t {
    kPermit            = 0,
    kRejectSpeed       = 1,   ///< above kMaxSpeedMmPerS or negative
    kRejectDuplicate   = 2,   ///< sequence not greater than the last one
};

/// Server -> client.
struct Reply {
    int32_t  verdict;    ///< Verdict
    uint32_t sequence;   ///< echoes the request, so the client can match it
};
static_assert(sizeof(Reply) == 8, "Reply must stay 8 bytes");

}  // namespace lab01
