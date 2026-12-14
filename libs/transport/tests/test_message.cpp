// test_message.cpp — IpcMessage framing and validation tests

#include <gtest/gtest.h>
#include "zg/transport/message.hpp"

using namespace zg::transport;

// ---------------------------------------------------------------------------
// Wire size
// ---------------------------------------------------------------------------

TEST(IpcMessage, WireSize) {
    static_assert(sizeof(IpcMessage) == 4120, "IpcMessage must be exactly 4120 bytes");
    EXPECT_EQ(sizeof(IpcMessage), 4120u);
}

TEST(IpcMessage, HeaderSize) {
    static_assert(sizeof(IpcMessageHeader) == 8, "header must be 8 bytes");
    EXPECT_EQ(sizeof(IpcMessageHeader), 8u);
}

// ---------------------------------------------------------------------------
// Default construction
// ---------------------------------------------------------------------------

TEST(IpcMessage, DefaultConstruction) {
    IpcMessage msg{};
    EXPECT_EQ(msg.header.magic,   kMagic);
    EXPECT_EQ(msg.header.version, kProtocolVersion);
    EXPECT_EQ(msg.header.kind,    static_cast<uint8_t>(MessageKind::INVALID));
    EXPECT_EQ(msg.payload_len,    0u);
    EXPECT_EQ(msg.sequence,       0LL);
}

// ---------------------------------------------------------------------------
// is_header_valid
// ---------------------------------------------------------------------------

TEST(IpcMessage, ValidHeaderProposalRequest) {
    IpcMessage msg{};
    msg.header.kind = static_cast<uint8_t>(MessageKind::PROPOSAL_REQUEST);
    EXPECT_TRUE(is_header_valid(msg));
}

TEST(IpcMessage, InvalidHeaderWrongMagic) {
    IpcMessage msg{};
    msg.header.magic = 0xDEADBEEFu;
    msg.header.kind  = static_cast<uint8_t>(MessageKind::PROPOSAL_REQUEST);
    EXPECT_FALSE(is_header_valid(msg));
}

TEST(IpcMessage, InvalidHeaderWrongVersion) {
    IpcMessage msg{};
    msg.header.version = 99;
    msg.header.kind    = static_cast<uint8_t>(MessageKind::PROPOSAL_REQUEST);
    EXPECT_FALSE(is_header_valid(msg));
}

TEST(IpcMessage, InvalidHeaderKindZero) {
    IpcMessage msg{};
    // kind == INVALID (0) is explicitly rejected
    msg.header.kind = static_cast<uint8_t>(MessageKind::INVALID);
    EXPECT_FALSE(is_header_valid(msg));
}

TEST(IpcMessage, InvalidHeaderPayloadTooLarge) {
    IpcMessage msg{};
    msg.header.kind  = static_cast<uint8_t>(MessageKind::PROPOSAL_REQUEST);
    msg.payload_len  = kMaxPayloadBytes + 1;
    EXPECT_FALSE(is_header_valid(msg));
}

// ---------------------------------------------------------------------------
// Payload helpers
// ---------------------------------------------------------------------------

TEST(IpcMessage, SetAndGetPayloadString_Short) {
    IpcMessage msg{};
    msg.header.kind = static_cast<uint8_t>(MessageKind::PROPOSAL_REQUEST);
    const std::string expected = "{\"action_id\":\"act-1\"}";
    EXPECT_TRUE(set_payload_string(msg, expected));
    EXPECT_EQ(msg.payload_len, expected.size() + 1u);
    EXPECT_EQ(get_payload_string(msg), expected);
}

TEST(IpcMessage, SetPayloadString_MaxSize) {
    IpcMessage msg{};
    msg.header.kind = static_cast<uint8_t>(MessageKind::HEALTH_PING);
    // Build a string of exactly kMaxPayloadBytes - 1 chars (to fit with NUL)
    const std::string big(kMaxPayloadBytes - 1, 'A');
    EXPECT_TRUE(set_payload_string(msg, big));
    EXPECT_EQ(get_payload_string(msg), big);
}

TEST(IpcMessage, SetPayloadString_TooLarge) {
    IpcMessage msg{};
    msg.header.kind = static_cast<uint8_t>(MessageKind::PROPOSAL_REQUEST);
    // Exactly kMaxPayloadBytes chars needs kMaxPayloadBytes + 1 bytes → reject
    const std::string too_big(kMaxPayloadBytes, 'Z');
    EXPECT_FALSE(set_payload_string(msg, too_big));
}

TEST(IpcMessage, GetPayloadStringEmpty) {
    IpcMessage msg{};
    msg.payload_len = 0;
    EXPECT_EQ(get_payload_string(msg), "");
}

// ---------------------------------------------------------------------------
// MessageKind roundtrip
// ---------------------------------------------------------------------------

TEST(IpcMessage, AllKindsExceptInvalid) {
    for (uint8_t k = 1; k <= 8; ++k) {
        IpcMessage msg{};
        msg.header.kind = k;
        EXPECT_TRUE(is_header_valid(msg))
            << "kind=" << static_cast<int>(k) << " should be valid";
    }
}

TEST(IpcMessage, ProtocolVersionIs3WithSiteWideStopKinds) {
    static_assert(kProtocolVersion == 3, "wire protocol v3: site-wide STOP and CLEAR kinds");
    EXPECT_EQ(static_cast<uint8_t>(MessageKind::SITE_STOP_NOTIFY), 0x07);
    EXPECT_EQ(static_cast<uint8_t>(MessageKind::SITE_CLEAR_NOTIFY), 0x08);
    EXPECT_EQ(static_cast<uint8_t>(MessageKind::RESET_NOTIFY), 0x05);
    EXPECT_EQ(static_cast<uint8_t>(MessageKind::ESTOP_NOTIFY), 0x06);
}

TEST(IpcMessage, ProtocolVersion2FramesAreRefused) {
    IpcMessage msg{};
    msg.header.version = 2;   // an old client: it has no site-wide STOP
    msg.header.kind    = static_cast<uint8_t>(MessageKind::SITE_STOP_NOTIFY);
    EXPECT_FALSE(is_header_valid(msg));
}
TEST(IpcMessage, ProtocolVersion1FramesAreRefused) {
    IpcMessage msg{};
    msg.header.version = 1;   // an old client: its E-STOP names no robot
    msg.header.kind    = static_cast<uint8_t>(MessageKind::ESTOP_NOTIFY);
    EXPECT_FALSE(is_header_valid(msg));
}

// ---------------------------------------------------------------------------
// MessageFlags
// ---------------------------------------------------------------------------

TEST(IpcMessage, FlagsSimulationOnly) {
    IpcMessage msg{};
    msg.header.kind  = static_cast<uint8_t>(MessageKind::PROPOSAL_REQUEST);
    msg.header.flags = MessageFlags::SIMULATION_ONLY;
    EXPECT_TRUE(msg.header.flags & MessageFlags::SIMULATION_ONLY);
    EXPECT_FALSE(msg.header.flags & MessageFlags::FAULT_INJECTED);
}

TEST(IpcMessage, FlagsCombined) {
    IpcMessage msg{};
    msg.header.flags = MessageFlags::SIMULATION_ONLY | MessageFlags::FAULT_INJECTED;
    EXPECT_TRUE(msg.header.flags & MessageFlags::SIMULATION_ONLY);
    EXPECT_TRUE(msg.header.flags & MessageFlags::FAULT_INJECTED);
}
