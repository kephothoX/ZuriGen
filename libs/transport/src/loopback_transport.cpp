// ---------------------------------------------------------------------------
// libs/transport/src/loopback_transport.cpp
// ---------------------------------------------------------------------------

#include "zg/transport/loopback_transport.hpp"
#include <utility>

namespace zg::transport {

LoopbackTransport::LoopbackTransport(RequestHandler handler)
    : handler_(std::move(handler))
{}

std::optional<IpcMessage> LoopbackTransport::send_receive(const IpcMessage& request) {
    // Validate the outgoing request header before dispatching
    if (!is_header_valid(request)) {
        return std::nullopt;
    }
    if (!handler_) {
        return std::nullopt;
    }
    return handler_(request);
}

bool LoopbackTransport::is_connected() const noexcept {
    return static_cast<bool>(handler_);
}

void LoopbackTransport::set_handler(RequestHandler handler) {
    handler_ = std::move(handler);
}

} // namespace zg::transport
