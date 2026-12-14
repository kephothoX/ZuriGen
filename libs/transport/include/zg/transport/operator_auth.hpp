#pragma once
// ---------------------------------------------------------------------------
// zg/transport/operator_auth.hpp
//
// Who may clear the emergency latch?
//
// Decision (release 1.2): an OPERATOR is a client process that belongs to the
// configured operator group: its effective GID, or one of its supplementary
// groups, equals `operator_gid`.  On QNX the agent obtains these credentials
// from the kernel (ConnectClientInfo on the message's scoid), so a client
// cannot claim them in the message itself.
//
//   * RESET (clear the latch)   operators only
//   * E-STOP (assert the latch) anyone: stopping is always the safe direction
//   * proposals, health pings   any connected controller
//
// Fail-closed defaults:
//   * no operator group configured  -> every reset is refused
//   * credentials unavailable       -> refused
//   * root (uid 0) is NOT implicitly an operator; it must be in the group
//     like everyone else, so operator rights stay an explicit grant.
//
// Portable (no QNX headers) so the rule is unit-tested on every host.
// ---------------------------------------------------------------------------

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace zg::transport {

/// Credentials of the process that sent a message, as reported by the OS.
struct ClientCredentials {
    uint32_t              pid{0};
    uint32_t              euid{0};
    uint32_t              egid{0};
    std::vector<uint32_t> supplementary_groups;
};

enum class ResetDecision {
    ALLOWED,
    REFUSED_NOT_CONFIGURED,   ///< agent started without an operator group
    REFUSED_NO_CREDENTIALS,   ///< the OS could not tell us who the client is
    REFUSED_NOT_OPERATOR,     ///< client is not in the operator group
};

[[nodiscard]] inline ResetDecision authorize_reset(
    const std::optional<ClientCredentials>& client,
    std::optional<uint32_t>                 operator_gid)
{
    if (!operator_gid)  return ResetDecision::REFUSED_NOT_CONFIGURED;
    if (!client)        return ResetDecision::REFUSED_NO_CREDENTIALS;
    if (client->egid == *operator_gid) return ResetDecision::ALLOWED;
    const auto& groups = client->supplementary_groups;
    if (std::find(groups.begin(), groups.end(), *operator_gid) != groups.end()) {
        return ResetDecision::ALLOWED;
    }
    return ResetDecision::REFUSED_NOT_OPERATOR;
}

[[nodiscard]] inline std::string_view to_string(ResetDecision d) {
    switch (d) {
        case ResetDecision::ALLOWED:                return "allowed";
        case ResetDecision::REFUSED_NOT_CONFIGURED: return "refused_no_operator_group_configured";
        case ResetDecision::REFUSED_NO_CREDENTIALS: return "refused_no_client_credentials";
        case ResetDecision::REFUSED_NOT_OPERATOR:   return "refused_not_operator";
    }
    return "refused_unknown";
}

}  // namespace zg::transport
