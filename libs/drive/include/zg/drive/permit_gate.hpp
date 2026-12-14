#pragma once
// ---------------------------------------------------------------------------
// zg/drive/permit_gate.hpp
//
// The permit gate of zg-drive.  One PERMIT authorizes exactly one move: the
// move for the proposal that was just sent.  The rule itself,
// permit_allows_move(), is in permit_gate.cpp (codelab 13, TODO 2).
// ---------------------------------------------------------------------------
#include "zg/drive/agent_reply.hpp"

#include <cstdint>

namespace zg::drive {

struct PermitGate {
    int64_t armed_sequence{-1};   ///< sequence of the proposal sent last
    bool    spent{true};          ///< true once its permit was used (or none is armed)

    /// Call right before a proposal with this sequence is sent.
    void arm(int64_t sequence) {
        armed_sequence = sequence;
        spent          = false;
    }
};

/// True only when `reply` is a PERMIT for the armed proposal that has not been
/// used yet.  Uses the permit up.  Anything else returns false.
[[nodiscard]] bool permit_allows_move(PermitGate& gate, const AgentReply& reply);

}  // namespace zg::drive
