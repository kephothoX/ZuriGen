// test_loopback.cpp — LoopbackTransport unit tests

#include <gtest/gtest.h>
#include "zg/transport/loopback_transport.hpp"
#include "zg/transport/message.hpp"
#include <optional>

using namespace zg::transport;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static IpcMessage make_request(MessageKind kind, int64_t seq = 1) {
    IpcMessage msg{};
    msg.header.kind = static_cast<uint8_t>(kind);
    msg.sequence    = seq;
    return msg;
}

// ---------------------------------------------------------------------------
// is_connected
// ---------------------------------------------------------------------------

TEST(LoopbackTransport, IsConnectedWithHandler) {
    LoopbackTransport t([](const IpcMessage& req) { return req; });
    EXPECT_TRUE(t.is_connected());
}

TEST(LoopbackTransport, IsConnectedNullHandler) {
    LoopbackTransport t(nullptr);
    EXPECT_FALSE(t.is_connected());
}

// ---------------------------------------------------------------------------
// send_receive — basic loopback
// ---------------------------------------------------------------------------

TEST(LoopbackTransport, SendReceiveReturnsHandlerReply) {
    bool handler_called = false;
    LoopbackTransport t([&handler_called](const IpcMessage& req) {
        handler_called = true;
        IpcMessage reply{};
        reply.header.kind = static_cast<uint8_t>(MessageKind::DECISION_REPLY);
        reply.sequence    = req.sequence;
        return reply;
    });

    auto req = make_request(MessageKind::PROPOSAL_REQUEST, 42);
    auto result = t.send_receive(req);

    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(handler_called);
    EXPECT_EQ(result->header.kind,
              static_cast<uint8_t>(MessageKind::DECISION_REPLY));
    EXPECT_EQ(result->sequence, 42LL);
}

// ---------------------------------------------------------------------------
// send_receive — invalid header returns nullopt
// ---------------------------------------------------------------------------

TEST(LoopbackTransport, InvalidHeaderReturnsNullopt) {
    LoopbackTransport t([](const IpcMessage& req) { return req; });

    // Craft a message with wrong magic
    IpcMessage bad{};
    bad.header.magic = 0xDEADBEEFu;
    bad.header.kind  = static_cast<uint8_t>(MessageKind::PROPOSAL_REQUEST);

    auto result = t.send_receive(bad);
    EXPECT_FALSE(result.has_value());
}

// ---------------------------------------------------------------------------
// send_receive — INVALID kind returns nullopt (rejected by is_header_valid)
// ---------------------------------------------------------------------------

TEST(LoopbackTransport, InvalidKindReturnsNullopt) {
    bool handler_called = false;
    LoopbackTransport t([&handler_called](const IpcMessage& req) {
        handler_called = true;
        return req;
    });

    IpcMessage bad{};
    bad.header.kind = static_cast<uint8_t>(MessageKind::INVALID);

    auto result = t.send_receive(bad);
    EXPECT_FALSE(result.has_value());
    EXPECT_FALSE(handler_called);  // handler should not have been called
}

// ---------------------------------------------------------------------------
// send_receive — no handler returns nullopt
// ---------------------------------------------------------------------------

TEST(LoopbackTransport, NullHandlerReturnsNullopt) {
    LoopbackTransport t(nullptr);
    auto req    = make_request(MessageKind::HEALTH_PING);
    auto result = t.send_receive(req);
    EXPECT_FALSE(result.has_value());
}

// ---------------------------------------------------------------------------
// set_handler — replaces the handler
// ---------------------------------------------------------------------------

TEST(LoopbackTransport, SetHandlerReplaces) {
    int call_count = 0;

    LoopbackTransport t([&call_count](const IpcMessage& req) {
        ++call_count;
        return req;
    });

    auto req = make_request(MessageKind::HEALTH_PING, 1);
    EXPECT_TRUE(t.send_receive(req).has_value());
    EXPECT_EQ(call_count, 1);

    // Replace with a different handler
    int second_count = 0;
    t.set_handler([&second_count](const IpcMessage& req) {
        ++second_count;
        IpcMessage reply{};
        reply.header.kind = static_cast<uint8_t>(MessageKind::HEALTH_PONG);
        reply.sequence    = req.sequence;
        return reply;
    });

    auto result = t.send_receive(req);
    EXPECT_EQ(call_count, 1);       // first handler not called again
    EXPECT_EQ(second_count, 1);     // second handler called
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->header.kind,
              static_cast<uint8_t>(MessageKind::HEALTH_PONG));
}

// ---------------------------------------------------------------------------
// Payload round-trip through loopback
// ---------------------------------------------------------------------------

TEST(LoopbackTransport, PayloadRoundTrip) {
    const std::string expected = "{\"verdict\":\"PERMIT\"}";

    LoopbackTransport t([&expected](const IpcMessage& req) {
        // Echo the request with DECISION_REPLY kind
        IpcMessage reply{};
        reply.header.kind = static_cast<uint8_t>(MessageKind::DECISION_REPLY);
        reply.sequence    = req.sequence;
        set_payload_string(reply, expected);
        return reply;
    });

    auto req = make_request(MessageKind::PROPOSAL_REQUEST, 7);
    set_payload_string(req, "{\"action_id\":\"act-1\"}");

    auto result = t.send_receive(req);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(get_payload_string(*result), expected);
}

// ---------------------------------------------------------------------------
// Sequence number propagation
// ---------------------------------------------------------------------------

TEST(LoopbackTransport, SequenceNumberPropagated) {
    LoopbackTransport t([](const IpcMessage& req) {
        IpcMessage reply{};
        reply.header.kind = static_cast<uint8_t>(MessageKind::DECISION_REPLY);
        reply.sequence    = req.sequence;  // echo sequence
        return reply;
    });

    for (int64_t seq = 1; seq <= 5; ++seq) {
        auto req    = make_request(MessageKind::HEALTH_PING, seq);
        auto result = t.send_receive(req);
        ASSERT_TRUE(result.has_value());
        EXPECT_EQ(result->sequence, seq);
    }
}
