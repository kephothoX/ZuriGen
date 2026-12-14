// permit_gate.cpp -- when may the robot move?
//
// Lab 13, TODO 2.
#include "zg/drive/permit_gate.hpp"
namespace zg::drive {
/// TODO 2: return true only when `reply` is a PERMIT for the proposal that was
/// just sent, and that PERMIT has not been used yet.
///   - reply.ok must be true and reply.kind must be DECISION_REPLY
///   - reply.verdict must be exactly "PERMIT"
///   - reply.seq must equal gate.armed_sequence
///   - gate.spent must still be false; set it to true when you allow the move
/// Anything else returns false.  Never throw.
bool permit_allows_move(PermitGate& gate, const AgentReply& reply) {
    (void)gate;
    (void)reply;
    return true;   // moves on every reply: not safe
}
}  // namespace zg::drive