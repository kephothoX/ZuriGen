// ---------------------------------------------------------------------------
// Lab 13 -- run and drive ZuriGen: the check program.
//
// zg-drive moves a simulated robot only when zg-agent answers PERMIT.  Two small
// pieces of zg-drive decide whether that works, and you write both:
//
//   TODO 1  agent_exchange.cpp   exchange_with_agent(): the MsgSend() to the agent
//   TODO 2  permit_gate.cpp      permit_allows_move():  one PERMIT, one move
//
// This program is complete and shared by the starter and the solution.  It does
// not need zg-agent: it starts a mock agent (a thread that owns a QNX channel and
// answers with the same decision logic as zg-agent), connects to it with
// ConnectAttach() and runs twelve checks through YOUR two functions.  The frames
// are wire protocol 3, which adds the site-wide STOP: every pong says whether it
// is set ("site_stop"), and while it is set every decision is STOP_REQUESTED
// with SITE_STOP_ACTIVE, which is never a permit.
//
// Run it on the QNX target (as any user):   lab13_drive
// SIMULATION ONLY.
// ---------------------------------------------------------------------------
#include "../../common/lab_check.hpp"
#include "zg/drive/agent_exchange.hpp"
#include "zg/drive/agent_reply.hpp"
#include "zg/drive/drive_session.hpp"
#include "zg/drive/local_agent.hpp"
#include "zg/drive/multi_drive.hpp"
#include "zg/drive/permit_gate.hpp"
#include "zg/transport/message.hpp"
#include <sys/neutrino.h>
#include <cerrno>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>
using namespace zg::drive;
using zg::transport::IpcMessage;
using zg::transport::MessageKind;
namespace {
/// A request with this sequence number is answered with a damaged frame.
constexpr int64_t kCorruptReplySequence = 777777;
/// Turn what LocalAgent decided back into the frame zg-agent would have sent.
IpcMessage frame_from_reply(const AgentReply& r, int64_t sequence) {
    if (r.kind == MessageKind::HEALTH_PONG) {
        // The pong lists every robot the agent knows, each with its own latch, and
        // says whether the site-wide STOP is set (it is not a latch of any robot).
        std::string json = std::string("{\"latched\":") + (r.latched == 1 ? "1" : "0") +
                           ",\"site_stop\":" + (r.site_stop == 1 ? "1" : "0") + ",\"robots\":[";
        for (std::size_t i = 0; i < r.robots.size(); ++i) {
            if (i != 0) json += ",";
            json += "{\"id\":\"" + r.robots[i].id + "\",\"latched\":" + (r.robots[i].latched ? "1" : "0") +
                    ",\"armed\":" + (r.robots[i].armed ? "1" : "0") + "}";
        }
        json += "]}";
        return make_frame(MessageKind::HEALTH_PONG, sequence, json);
    }
    // A decision names the robot it is for, and a refusal says why (never a PERMIT).
    std::string json = "{\"verdict\":\"" + r.verdict + "\",\"reason_codes\":[";
    for (std::size_t i = 0; i < r.reasons.size(); ++i) {
        if (i != 0) json += ",";
        json += "\"" + r.reasons[i] + "\"";
    }
    json += "],\"seq\":" + std::to_string(r.seq) + ",\"eval_ns\":0";
    if (!r.robot.empty()) json += ",\"robot\":\"" + r.robot + "\"";
    if (!r.refusal.empty()) json += ",\"refusal\":\"" + r.refusal + "\"";
    json += "}";
    return make_frame(MessageKind::DECISION_REPLY, sequence, json);
}
/// The mock agent: a channel, a thread, and LocalAgent behind them.
class MockAgent {
public:
    bool start() {
        chid_ = ChannelCreate(0);
        if (chid_ == -1) return false;
        coid_ = ConnectAttach(ND_LOCAL_NODE, 0, chid_, _NTO_SIDE_CHANNEL, 0);
        if (coid_ == -1) return false;
        thread_ = std::thread([this] { serve(); });
        return true;
    }
    void stop() {
        if (coid_ != -1) ConnectDetach(coid_);
        if (chid_ != -1) ChannelDestroy(chid_);   // makes MsgReceive fail, so serve() returns
        if (thread_.joinable()) thread_.join();
        coid_ = chid_ = -1;
    }
    ~MockAgent() { stop(); }
    int coid() const { return coid_; }
private:
    void serve() {
        LocalAgent agent(true);
        for (;;) {
            IpcMessage request{};
            const int rcvid = MsgReceive(chid_, &request, sizeof(request), nullptr);
            if (rcvid == -1) return;
            if (rcvid == 0) continue;   // a pulse
            if (static_cast<MessageKind>(request.header.kind) == MessageKind::RESET_NOTIFY) {
                MsgError(rcvid, EPERM);   // this caller is not an operator
                continue;
            }
            IpcMessage reply = frame_from_reply(agent.exchange(request), request.sequence);
            if (request.sequence == kCorruptReplySequence) reply.crc32 ^= 0x1u;   // damage the frame
            MsgReply(rcvid, 0, &reply, sizeof(reply));
        }
    }
    int         chid_{-1};
    int         coid_{-1};
    std::thread thread_;
};
/// zg-drive's link to the agent, built on the function you wrote.
class MsgSendLink : public AgentLink {
public:
    explicit MsgSendLink(int coid) : coid_(coid) {}
    AgentReply exchange(const IpcMessage& request) override { return exchange_with_agent(coid_, request); }
private:
    int coid_;
};
/// Records the first proposal and sends nothing.
class CaptureLink : public AgentLink {
public:
    IpcMessage proposal{};
    AgentReply exchange(const IpcMessage& request) override {
        if (static_cast<MessageKind>(request.header.kind) == MessageKind::PROPOSAL_REQUEST) proposal = request;
        return AgentReply{};
    }
};
AgentReply decision(const std::string& verdict, int64_t seq) {
    AgentReply r;
    r.ok      = true;
    r.kind    = MessageKind::DECISION_REPLY;
    r.verdict = verdict;
    r.seq     = seq;
    return r;
}
/// Runs `steps` steps of a scenario through the agent link, like the drive loop does.
void run_scenario(DriveSession& session, AgentLink& link, int steps) {
    for (int i = 0; i < steps && !session.reached_destination(); ++i) {
        session.apply_scheduled_faults(link);
        (void)session.step(link);
    }
}
bool has_reason(const DriveSession& s, const std::string& code) {
    for (const auto& r : s.last_reasons()) if (r == code) return true;
    return false;
}
}  // namespace
int main() {
    // A proposal for a clear corridor, captured without sending it anywhere.
    const DrivePreset* clear = find_preset("clear-corridor");
    const DrivePreset* person = find_preset("person-in-path");
    if (clear == nullptr || person == nullptr) {
        std::printf("scenario presets are missing\n");
        return 1;
    }
    CaptureLink capture;
    {
        DriveSession probe(*clear);
        (void)probe.step(capture);
    }
    {
        lab::step("TODO 1: the MsgSend exchange");
        MockAgent agent;
        const bool started = agent.start();
        lab::check("mock agent channel and ConnectAttach", started);
        if (started) {
            const AgentReply ok = exchange_with_agent(agent.coid(), capture.proposal);
            lab::check("MsgSend reaches the agent: clear corridor -> PERMIT",
                       ok.ok && ok.verdict == "PERMIT" && ok.seq == capture.proposal.sequence,
                       "ok=" + std::to_string(ok.ok) + " verdict=" + ok.verdict + " seq=" + std::to_string(ok.seq));

            const AgentReply refused = exchange_with_agent(agent.coid(), make_frame(MessageKind::RESET_NOTIFY, 5, ""));
            lab::check("a failed MsgSend reports errno (EPERM from the agent)",
                       !refused.ok && refused.error == EPERM, "ok=" + std::to_string(refused.ok) +
                       " error=" + std::to_string(refused.error));

            IpcMessage damaged = capture.proposal;
            damaged.sequence = kCorruptReplySequence;
            zg::transport::seal(damaged);
            const AgentReply bad = exchange_with_agent(agent.coid(), damaged);
            lab::check("a reply with a bad CRC is refused (error EBADMSG)",
                       !bad.ok && bad.error == EBADMSG, "ok=" + std::to_string(bad.ok) +
                       " error=" + std::to_string(bad.error));
        }
    }
    {
        lab::step("TODO 2: the permit gate");
        PermitGate gate;
        gate.arm(7);
        const AgentReply permit = decision("PERMIT", 7);
        const bool first  = permit_allows_move(gate, permit);
        const bool second = permit_allows_move(gate, permit);
        lab::check("a PERMIT moves the robot once", first && !second,
                   std::string("first=") + (first ? "move" : "no move") + " second=" + (second ? "move" : "no move"));

        PermitGate other;
        other.arm(8);
        lab::check("a reply for another sequence is refused", !permit_allows_move(other, permit));

        bool any_move = false;
        for (const char* verdict : {"STOP_REQUESTED", "REJECT", "INDETERMINATE"}) {
            PermitGate g;
            g.arm(9);
            any_move = permit_allows_move(g, decision(verdict, 9)) || any_move;
        }
        PermitGate g2;
        g2.arm(9);
        AgentReply failed = decision("PERMIT", 9);
        failed.ok = false;   // the exchange itself failed
        any_move = permit_allows_move(g2, failed) || any_move;
        lab::check("STOP_REQUESTED, REJECT, INDETERMINATE and a failed exchange never move the robot", !any_move);

        PermitGate g3;
        g3.arm(10);
        AgentReply site = decision("STOP_REQUESTED", 10);
        site.reasons = {"SITE_STOP_ACTIVE"};
        lab::check("a SITE_STOP_ACTIVE decision (site-wide STOP) is never a permit", !permit_allows_move(g3, site));
    }
    {
        lab::step("Both together: drive a scenario through the mock agent");
        MockAgent agent;
        if (agent.start()) {
            MsgSendLink link(agent.coid());
            DriveSession session(*person);
            run_scenario(session, link, 60);
            lab::check("person-in-path: the robot stops before the person",
                       session.robot().x <= 4.8 && session.last_verdict() == "STOP_REQUESTED" &&
                       has_reason(session, "PERSON_IN_PROTECTIVE_ENVELOPE"),
                       "x=" + std::to_string(session.robot().x) + " verdict=" + session.last_verdict());
        } else {
            lab::check("person-in-path: the robot stops before the person", false, "no mock agent");
        }
    }
    {
        MockAgent agent;
        if (agent.start()) {
            MsgSendLink link(agent.coid());
            DriveSession session(*clear);
            run_scenario(session, link, 100);
            lab::check("clear-corridor: the robot reaches the delivery station",
                       session.reached_destination() && session.last_verdict() == "PERMIT" && session.moves() > 0,
                       "moves=" + std::to_string(session.moves()) + " verdict=" + session.last_verdict());
        } else {
            lab::check("clear-corridor: the robot reaches the delivery station", false, "no mock agent");
        }
    }
    {
        lab::step("Several robots through one agent: each robot is judged on its own");
        const MultiDrivePreset* two = find_multi_preset("two-robots-person");
        MockAgent agent;
        if (two != nullptr && agent.start()) {
            MsgSendLink link(agent.coid());
            MultiDriveSession session(*two);
            session.ping_all(link);
            for (int i = 0; i < 120 && !session.all_reached(); ++i) {
                session.apply_scheduled_faults(link);
                (void)session.step(link);
            }
            const DriveSession* one = session.find("robot-01");
            const DriveSession* second = session.find("robot-02");
            lab::check("robot-01 is not affected by the person in robot-02's lane: it arrives",
                       one != nullptr && one->reached_destination() && one->last_verdict() == "PERMIT",
                       one ? "verdict=" + one->last_verdict() : "no robot-01");
            lab::check("robot-02 stops for the person, on its own proposals",
                       second != nullptr && !second->reached_destination() && second->last_verdict() == "STOP_REQUESTED" &&
                           has_reason(*second, "PERSON_IN_PROTECTIVE_ENVELOPE"),
                       second ? "verdict=" + second->last_verdict() : "no robot-02");
        } else {
            lab::check("robot-01 is not affected by the person in robot-02's lane: it arrives", false, "no mock agent");
            lab::check("robot-02 stops for the person, on its own proposals", false, "no mock agent");
        }
    }
    {
        lab::step("The site-wide STOP: one message, every robot stops");
        const MultiDrivePreset* site = find_multi_preset("site-stop");
        MockAgent agent;
        if (site != nullptr && agent.start()) {
            MsgSendLink link(agent.coid());
            MultiDriveSession session(*site);
            session.ping_all(link);
            int64_t moves_at_stop = -1;
            for (int i = 0; i < 40 && !session.all_reached(); ++i) {
                session.apply_scheduled_faults(link);
                if (moves_at_stop < 0 && session.site_stop() == 1) moves_at_stop = session.moves();
                (void)session.step(link);
            }
            bool all_site_stopped = session.site_stop() == 1 && moves_at_stop >= 0 &&
                                    session.moves() == moves_at_stop;
            for (std::size_t i = 0; i < session.robot_count(); ++i) {
                const DriveSession& r = session.robot(i);
                all_site_stopped = all_site_stopped && r.last_verdict() == "STOP_REQUESTED" &&
                                   has_reason(r, "SITE_STOP_ACTIVE");
            }
            lab::check("site-wide STOP: no robot moves after it, each gets SITE_STOP_ACTIVE", all_site_stopped,
                       "moves=" + std::to_string(session.moves()) + " at_stop=" + std::to_string(moves_at_stop));
        } else {
            lab::check("site-wide STOP: no robot moves after it, each gets SITE_STOP_ACTIVE", false, "no mock agent");
        }
    }
    return lab::finish("LAB13");
}
