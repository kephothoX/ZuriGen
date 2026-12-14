#pragma once
// ---------------------------------------------------------------------------
// zg/transport/loopback_transport.hpp
//
// Host-side loopback transport — bypasses real IPC and calls the policy
// evaluator directly in the same process.  Used by host builds and tests;
// the QNX build substitutes native message-passing.
// ---------------------------------------------------------------------------

#include "zg/transport/message.hpp"
#include <functional>
#include <optional>

namespace zg::transport {

// ---------------------------------------------------------------------------
// ITransport — minimal synchronous transport interface
// ---------------------------------------------------------------------------
class ITransport {
public:
    virtual ~ITransport() = default;

    /// Send a request and receive a reply.
    /// Returns nullopt on framing error, timeout, or CRC mismatch.
    [[nodiscard]] virtual std::optional<IpcMessage> send_receive(
        const IpcMessage& request) = 0;

    /// True when the transport is usable (open connection / valid channel).
    [[nodiscard]] virtual bool is_connected() const noexcept = 0;
};

// ---------------------------------------------------------------------------
// LoopbackTransport — synchronous in-process loopback
// ---------------------------------------------------------------------------

/// Handler type: given a validated request, produce a reply IpcMessage.
using RequestHandler = std::function<IpcMessage(const IpcMessage&)>;

class LoopbackTransport : public ITransport {
public:
    /// Construct with a handler that processes incoming requests and returns
    /// the reply.  The handler is called synchronously in send_receive().
    explicit LoopbackTransport(RequestHandler handler);

    [[nodiscard]] std::optional<IpcMessage> send_receive(
        const IpcMessage& request) override;

    [[nodiscard]] bool is_connected() const noexcept override;

    /// Replace the handler (useful for testing).
    void set_handler(RequestHandler handler);

private:
    RequestHandler handler_;
};

} // namespace zg::transport
