#pragma once
// ---------------------------------------------------------------------------
// zg/transport/message.hpp
//
// Bounded, versioned IPC message frame used between the host client and the
// QNX native supervisory agent (or the host loopback transport).
//
// Wire layout (all fields little-endian fixed-width; no dynamic allocation):
//
//   [magic:4][version:1][kind:1][flags:1][reserved:1]   -- header (8 bytes)
//   [sequence:8]                                         -- 8 bytes
//   [payload_len:4]                                      -- 4 bytes
//   [payload:kMaxPayloadBytes]                           -- 4096 bytes max
//   [crc32:4]                                            -- 4 bytes
//
// Total on-wire size: 4+1+1+1+1+8+4+4096+4 = 4120 bytes.
//
// The CRC-32/ISO-HDLC covers everything from magic through the last payload
// byte (i.e. excludes the crc32 field itself).
// ---------------------------------------------------------------------------

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>

namespace zg::transport {

// ---------------------------------------------------------------------------
// Constants
// ---------------------------------------------------------------------------

static constexpr uint32_t kMagic            = 0x5A47'4950u;  // "ZGIP"
static constexpr uint8_t  kProtocolVersion  = 3;  // v3: site-wide STOP / CLEAR kinds (v2: robot lists in PING/ESTOP/RESET)
static constexpr size_t   kMaxPayloadBytes  = 4096;

// ---------------------------------------------------------------------------
// MessageKind — identifies the semantic type of the message
// ---------------------------------------------------------------------------
enum class MessageKind : uint8_t {
    INVALID          = 0x00,
    PROPOSAL_REQUEST = 0x01,  // host → agent: ProposedAction
    DECISION_REPLY   = 0x02,  // agent → host: Decision
    HEALTH_PING      = 0x03,  // host → agent: liveness; "robots=a,b\n" registers and arms those robots
    HEALTH_PONG      = 0x04,  // agent → host: liveness reply
    RESET_NOTIFY     = 0x05,  // host → agent: operator reset of the NAMED robots ("robots=a,b\n")
    ESTOP_NOTIFY     = 0x06,  // host → agent: latch the emergency stop of the NAMED robots
    SITE_STOP_NOTIFY  = 0x07,  // host → agent: site-wide STOP (empty payload); any client may send it
    SITE_CLEAR_NOTIFY = 0x08,  // host → agent: lift the site-wide STOP (empty payload); operators only
};

// ---------------------------------------------------------------------------
// MessageFlags — bit-field packed into the flags byte
// ---------------------------------------------------------------------------
struct MessageFlags {
    static constexpr uint8_t SIMULATION_ONLY = 0x01u;
    static constexpr uint8_t FAULT_INJECTED  = 0x02u;
    static constexpr uint8_t LAST_IN_BATCH   = 0x80u;
};

// ---------------------------------------------------------------------------
// IpcMessageHeader — 8-byte fixed prefix
// ---------------------------------------------------------------------------
#pragma pack(push, 1)
struct IpcMessageHeader {
    uint32_t magic{kMagic};
    uint8_t  version{kProtocolVersion};
    uint8_t  kind{static_cast<uint8_t>(MessageKind::INVALID)};
    uint8_t  flags{0};
    uint8_t  reserved{0};
};

// ---------------------------------------------------------------------------
// IpcMessage — complete bounded message frame
// ---------------------------------------------------------------------------
struct IpcMessage {
    IpcMessageHeader header;
    int64_t  sequence{0};                      // monotonically increasing
    uint32_t payload_len{0};                   // bytes actually used in payload
    uint8_t  payload[kMaxPayloadBytes]{};      // zero-padded
    uint32_t crc32{0};                         // CRC-32 of [header..payload]
};
#pragma pack(pop)

static_assert(sizeof(IpcMessageHeader) == 8,  "IpcMessageHeader must be 8 bytes");
static_assert(sizeof(IpcMessage) == 4120,     "IpcMessage wire size mismatch");

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/// Write a null-terminated C-string into an IpcMessage payload.
/// Returns false if the string (including NUL) exceeds kMaxPayloadBytes.
inline bool set_payload_string(IpcMessage& msg, const std::string& s) {
    if (s.size() + 1 > kMaxPayloadBytes) return false;
    std::memcpy(msg.payload, s.data(), s.size());
    msg.payload[s.size()] = '\0';
    msg.payload_len = static_cast<uint32_t>(s.size() + 1);
    return true;
}

/// Extract a null-terminated string from the payload.
inline std::string get_payload_string(const IpcMessage& msg) {
    if (msg.payload_len == 0) return {};
    const size_t len = std::min(
        static_cast<size_t>(msg.payload_len),
        kMaxPayloadBytes);
    // Find NUL or end
    const auto* p = reinterpret_cast<const char*>(msg.payload);
    return std::string(p, std::find(p, p + len, '\0'));
}

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

/// Returns true when the fixed header fields are acceptable.
/// Does NOT verify the CRC (that is the transport layer's responsibility).
inline bool is_header_valid(const IpcMessage& msg) noexcept {
    if (msg.header.magic   != kMagic)           return false;
    if (msg.header.version != kProtocolVersion) return false;
    if (msg.header.kind    == static_cast<uint8_t>(MessageKind::INVALID)) return false;
    if (msg.payload_len    >  kMaxPayloadBytes) return false;
    return true;
}

// ---------------------------------------------------------------------------
// CRC-32/ISO-HDLC (poly 0xEDB88320 reflected, init/xorout 0xFFFFFFFF)
// ---------------------------------------------------------------------------

/// Bitwise CRC-32 (no lookup table; messages are small and this keeps the
/// header free of static state).
inline uint32_t crc32_update(uint32_t crc, const uint8_t* data, size_t len) noexcept {
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

/// CRC over header, sequence, payload_len and the *used* payload bytes.
/// Returns 0 when payload_len is out of range (callers must treat that as
/// invalid through is_header_valid()).
inline uint32_t compute_crc32(const IpcMessage& msg) noexcept {
    constexpr size_t kFixed = sizeof(IpcMessageHeader) + sizeof(int64_t) + sizeof(uint32_t);
    if (msg.payload_len > kMaxPayloadBytes) return 0;
    const auto* base = reinterpret_cast<const uint8_t*>(&msg);
    uint32_t crc = crc32_update(0, base, kFixed);
    return crc32_update(crc, msg.payload, msg.payload_len);
}

/// Fill in msg.crc32.  Call after the last mutation of the message.
inline void seal(IpcMessage& msg) noexcept { msg.crc32 = compute_crc32(msg); }

/// True when the stored CRC matches the contents.
inline bool is_crc_valid(const IpcMessage& msg) noexcept {
    return msg.payload_len <= kMaxPayloadBytes && msg.crc32 == compute_crc32(msg);
}

/// Header AND CRC both acceptable.
inline bool is_frame_valid(const IpcMessage& msg) noexcept {
    return is_header_valid(msg) && is_crc_valid(msg);
}

} // namespace zg::transport
