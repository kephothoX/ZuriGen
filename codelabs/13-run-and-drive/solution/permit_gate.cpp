// permit_gate.cpp -- when may the robot move?
#include "zg/drive/permit_gate.hpp"

namespace zg::drive {

bool permit_allows_move(PermitGate& gate, const AgentReply& reply) {
    const bool is_permit_for_this_proposal =
        reply.ok &&
        reply.kind == zg::transport::MessageKind::DECISION_REPLY &&
        reply.verdict == "PERMIT" &&
        reply.seq == gate.armed_sequence;

    if (!is_permit_for_this_proposal || gate.spent) return false;

    gate.spent = true;   // one PERMIT, one move
    return true;
}

}  // namespace zg::drive
