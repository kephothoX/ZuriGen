id: zurigen-13-run-and-drive
title: ZuriGen Lab 13: Run and drive ZuriGen on QEMU
summary: Write the two pieces of zg-drive that decide whether the simulated robot moves: the MsgSend() exchange with zg-agent, and the one-use permit.
categories: Robotics & Medical, QNX OS
tags: intermediate
platforms: QEMU
published: 2026-12-14
featured: false
status: published
authors: Kephotho Solutions
feedback_link: https://github.com/kephothoX/ZuriGen/issues

# ZuriGen Lab 13: Run and drive ZuriGen on QEMU

## Overview
Duration: 3:00

**Goal:** write the two pieces of `zg-drive` that decide whether the simulated robot moves: the `MsgSend()` exchange with `zg-agent`, and the one-use permit.
**Level:** intermediate. **Time:** about 60 minutes. **Runs on:** the QNX 8.0 target (a QEMU VM). SIMULATION ONLY.
**What you will write:** two functions. `exchange_with_agent()` in `starter/agent_exchange.cpp` (TODO 1) and `permit_allows_move()` in `starter/permit_gate.cpp` (TODO 2).
**Files:** `starter/lab13_drive.cpp` (the check program, complete, do not edit), `starter/agent_exchange.cpp` and `starter/permit_gate.cpp` (you edit these), `solution/*.cpp` (peek only when stuck).

### Get the code

Every ZuriGen lab works on a copy of the ZuriGen repository:

```bash
git clone https://github.com/kephothoX/ZuriGen.git
cd ZuriGen
```

This lab's files are in [codelabs/13-run-and-drive](https://github.com/kephothoX/ZuriGen/tree/main/codelabs/13-run-and-drive). New to ZuriGen? Start with [Lab 00](https://github.com/kephothoX/ZuriGen/blob/main/codelabs/00-environment/README.md) and the [quick start](https://github.com/kephothoX/ZuriGen/blob/main/QUICK_START.md).

ZuriGen is a simulation: nothing in these labs controls a physical robot.

## Background: what zg-drive does
Duration: 14:00

`zg-drive` is a small program for the QNX target. It plays a mission in the ZuriGen hospital simulation: a robot that wants to roll from the dispatch point to the delivery station. With a several-robot scenario it plays one mission for each robot, all through the same agent. It never decides by itself whether the robot may move. Every 100 ms it:

1. builds a proposal ("move 0.5 m along the path"),
2. sends it to the running `zg-agent` with `MsgSend()` and waits for the reply,
3. moves the robot **only** if the reply is a PERMIT for that proposal.
   `zg-agent` answers with one of four verdicts: PERMIT, REJECT, STOP_REQUESTED, INDETERMINATE. Anything other than a fresh PERMIT keeps the robot where it is. A person standing in the path gives STOP_REQUESTED with the reason `PERSON_IN_PROTECTIVE_ENVELOPE`.
   Two details matter for step 2 and 3:

- **A refusal is an error, not a reply.** When a client that is not in the operator group asks the agent to clear the emergency-stop latch, the agent calls `MsgError(rcvid, EPERM)`. The client's `MsgSend()` then returns `-1` and the reason is in `errno`. So the exchange function must return `errno` to its caller instead of losing it.
- **One PERMIT, one move.** The permit is for the proposal that was just sent. A permit for another sequence number, or the same permit used a second time, must not move the robot.
- **One robot, one answer.** Every message carries the robot's ID, and the agent keeps separate state for each ID: its own latch, its own permit sequence numbers, its own watchdog. With two robots on one agent, each robot sends its own proposals and moves only on a PERMIT for its own proposal. A reply that names another robot, or says the agent refused the request (a `refusal`), is never a permit. `DriveSession` checks that before it calls your permit gate, so your two functions stay the same. What changes is that the exchange function is now called for several robots through one connection, so it must keep no state between calls.
- **The site-wide STOP stops everyone.** One message (`SITE_STOP_NOTIFY`, wire protocol 3, key `x` in `zg-drive`) names no robot. While it is set, every decision for every robot is STOP_REQUESTED with the reason `SITE_STOP_ACTIVE`, and every pong says `"site_stop":1`. Only an operator can clear it (`SITE_CLEAR_NOTIFY`, key `z`); anyone else gets `EPERM`, like a refused reset. Clearing it does not clear a robot's own e-stop latch, and resetting a robot does not lift it. Your gate needs nothing new: a STOP_REQUESTED is never a permit.
  The rest of `zg-drive` (the map, the keys, the scenarios) is finished code in `libs/drive`.

## Read the pieces
Duration: 4:00

- `libs/drive/include/zg/drive/agent_exchange.hpp`: the signature you implement, `AgentReply exchange_with_agent(int coid, const IpcMessage& request)`. `coid` is the connection id that `name_open("zg-agent")` returned.
- `libs/drive/include/zg/drive/agent_reply.hpp`: `AgentReply` (fields `ok`, `error`, `kind`, `verdict`, `seq`, `reasons`, `robot`, `refusal`) and `reply_from_frame()`, which turns the agent's reply frame into an `AgentReply`. It is fail-closed: what it cannot read becomes INDETERMINATE.
- `libs/drive/include/zg/drive/permit_gate.hpp`: `PermitGate` (`armed_sequence`, `spent`, `arm()`) and the signature of `permit_allows_move()`.
- `libs/drive/src/drive_session.cpp`, `DriveSession::step()`: the one place where the robot position changes, and it happens only under `if (permit_allows_move(...))`.
- `starter/lab13_drive.cpp`: the check program. It starts a mock agent (a thread that owns a channel made with `ChannelCreate()` and answers with the same decision logic as `zg-agent`), connects to it with `ConnectAttach()`, and runs the checks through your two functions, then drives two robots through the same mock agent. It needs no `zg-agent`, so it runs on any QNX VM.

## Run the checks, with a script or from Momentics
Duration: 7:00

You need a running QNX VM. Two ways to get one are described in [HOW_TO_RUN_ON_QEMU.md](https://github.com/kephothoX/ZuriGen/blob/main/HOW_TO_RUN_ON_QEMU.md): the lighter dev VM (`targets/qnx/momentics/start-vm.ps1`, build the image with `-SshIdent <your public key>` so the script can log in), or the QSTI guest under WSL Ubuntu. This lab is one program, so there is no server to start first.
**With the script, on the dev VM.** It builds with the Momentics CMake command, copies `lab13_drive` to the VM, runs it as root and reads the last line:

```powershell
# your own code (starter/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 13 -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
# the finished program (solution/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 13 -Solution -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
```

**With the script, on the QSTI guest.** The guest is only reachable from inside WSL, so `-Target Qsti` builds on Windows and does all ssh and scp work in WSL Ubuntu (it needs `sshpass` there; the defaults are `qnxuser@192.168.122.242` with password `qnxuser`, change them with `-QstiHost`, `-QstiUser`, `-QstiPassword`). `-DryRun` writes and prints the script it would run without connecting.

```powershell
pwsh codelabs/run-qnx-lab.ps1 -Lab 13 -Solution -Target Qsti
```

**With Momentics.** Import the run configurations once (see `codelabs/momentics/README.md`), build the project, then run `ZG_Lab13_Drive` from **Run > Run Configurations > C/C++ QNX Application**. For the finished version use `ZG_Lab13_Drive_Solution`.

## Make it fail, then fix it (TODO 1 and TODO 2)
Duration: 15:00

Both stubs are deliberately wrong. The exchange returns "not written" without sending anything, and the gate says yes to every reply. On the test VM the starter printed:

```
== TODO 1: the MsgSend exchange
[PASS] mock agent channel and ConnectAttach
[FAIL] MsgSend reaches the agent: clear corridor -> PERMIT  -- ok=0 verdict=INDETERMINATE seq=-1
[FAIL] a failed MsgSend reports errno (EPERM from the agent)  -- ok=0 error=89
[FAIL] a reply with a bad CRC is refused (error EBADMSG)  -- ok=0 error=89
== TODO 2: the permit gate
[FAIL] a PERMIT moves the robot once  -- first=move second=move
[FAIL] a reply for another sequence is refused
[FAIL] STOP_REQUESTED, REJECT, INDETERMINATE and a failed exchange never move the robot
[FAIL] a SITE_STOP_ACTIVE decision (site-wide STOP) is never a permit
== Both together: drive a scenario through the mock agent
[FAIL] person-in-path: the robot stops before the person  -- x=17.500000 verdict=NO_REPLY
[FAIL] clear-corridor: the robot reaches the delivery station  -- moves=31 verdict=NO_REPLY
== Several robots through one agent: each robot is judged on its own
[FAIL] robot-01 is not affected by the person in robot-02's lane: it arrives  -- verdict=NO_REPLY
[FAIL] robot-02 stops for the person, on its own proposals  -- verdict=NO_REPLY
== The site-wide STOP: one message, every robot stops
[FAIL] site-wide STOP: no robot moves after it, each gets SITE_STOP_ACTIVE  -- moves=62 at_stop=-1
ZG-LAB13 FAIL (12 failed check(s))
```

The last check drives the `site-stop` scenario: a site-wide STOP before step 6, after which every robot must hold with `SITE_STOP_ACTIVE`. The two checks before it use two robots (`robot-01` and `robot-02`, with a person in robot-02's lane) behind one `MsgSend()` connection. They pass only when your exchange returns each robot's own answer. Look at the person-in-path line: with a gate that always says yes, the robot drove to x=17.5 and straight through the person. That is the point of TODO 2.
**TODO 1, `exchange_with_agent()`.** Zero a reply `IpcMessage`, then call `MsgSend(coid, &request, sizeof(request), &reply, sizeof(reply))`.

- If it returns `-1`, return an `AgentReply` with `ok = false` and `error = errno`. This is how the agent's `EPERM` reaches the caller.
- If `zg::transport::is_frame_valid(reply)` is false (bad magic or CRC), return `ok = false` with `error = EBADMSG`. Never read the contents of a frame you could not verify.
- Otherwise return `reply_from_frame(reply)`.
- Optional: take `clock_gettime(CLOCK_MONOTONIC, ...)` before and after the call and store the difference in `rtt_ns`.
  **TODO 2, `permit_allows_move()`.** Return `true` only when all of these hold:
- `reply.ok` is true and `reply.kind` is `DECISION_REPLY`,
- `reply.verdict` is exactly `"PERMIT"`,
- `reply.seq` equals `gate.armed_sequence` (the proposal that was just sent),
- `gate.spent` is still false.
  When you return true, set `gate.spent = true` first. In every other case return false. The function must never throw.
  Run the check again after each change. The finished program prints `ZG-LAB13 PASS (0 failed check(s))`.

## Drive the real agent with your code
Duration: 13:00

The checks used a mock agent. Now put your two files into the real program. `targets/qnx/drive/src/agent_exchange.cpp` and `libs/drive/src/permit_gate.cpp` are the product versions of the same two functions (and the solution files are copies of them). Replace them with your versions, or copy your code over them, and rebuild:

```powershell
cmake --build <your QNX build folder> --target zg-drive zg-agent
```

Then follow [HOW_TO_RUN_ON_QEMU.md](https://github.com/kephothoX/ZuriGen/blob/main/HOW_TO_RUN_ON_QEMU.md) to copy `zg-agent` and `zg-drive` to the target. On the target, in one terminal start the agent and in another drive it:

```
sudo ./zg-agent --evidence-dir /tmp --operator-gid 3000
sudo ./zg-drive --scenario person-in-path --operator-gid 3000
```

Press `p` to put a person 2 m ahead of the robot and watch the verdict change to STOP_REQUESTED with `PERSON_IN_PROTECTIVE_ENVELOPE`. `e` sends an emergency stop for this robot only, `c` asks the agent to clear it, `x` sends the site-wide STOP for every robot, `z` asks the agent to clear the site-wide STOP (operators only), `q` quits. In a batch run the same thing looks like this (the first `c` clears the latch the previous run left behind):

```
./zg-drive --scenario person-in-path --keys 0:c --steps 60 --plain --fast --operator-gid 3000
...
STEP 005 pos=(4.5,7.5) zone=public-corridor verdict=STOP_REQUESTED moved=0 reasons=PERSON_IN_PROTECTIVE_ENVELOPE seq=9
...
ZG-DRIVE RESULT: MAX_STEPS steps=60 moved=5 last_verdict=STOP_REQUESTED reason=PERSON_IN_PROTECTIVE_ENVELOPE
```

The same scenario is the one the dashboard's Labs mode loads for this lab, so you can watch the robot stop in the browser too.

Now run two robots through the agent, with your code:

```
./zg-drive --scenario robot-estop --keys 0:c@robot-01,0:c@robot-02 --steps 80 --plain --fast --operator-gid 3000 | grep ZG-DRIVE
ZG-DRIVE ROBOT robot-01 arrived=1 moved=31 last_verdict=PERMIT reason=-
ZG-DRIVE ROBOT robot-02 arrived=0 moved=6 last_verdict=STOP_REQUESTED reason=EMERGENCY_LATCHED
ZG-DRIVE RESULT: MAX_STEPS steps=80 moved=37 robots=2 arrived=1 last_verdict=STOP_REQUESTED reason=EMERGENCY_LATCHED
```

The emergency stop was sent for robot-02 only. robot-01 never noticed. Then run `cat /dev/zg/status`: it ends with one `robot id=...` line per robot, and only robot-02 shows `latched=1`.

To see the other kind of stop, run five robots of which three are obstructed, set the site-wide STOP at step 30 and clear it at step 50:

```
./zg-drive --scenario five-robots-three-stopped --keys "0:z,30:x,50:z" --steps 80 --plain --fast --operator-gid 3000 | grep -E "EVENT|ZG-DRIVE"
```

Before step 30 only the three obstructed robots are stopped. After `x` every robot answers STOP_REQUESTED with `SITE_STOP_ACTIVE`. After `z` the two clear robots move again, and the obstructed ones stay stopped because the person and the obstacle are still there.

## Think about it
Duration: 7:00

- Why does the exchange return `ok = false` for a frame with a bad CRC, instead of trying to read the verdict anyway? What would a corrupted PERMIT do to the robot?
- Run `zg-drive` without `--operator-gid` and press `e`, then `c`. Which line tells you the reset was refused, and where in your code did the `EPERM` come from?
- `DriveSession` pings the agent at the start, naming its robot. The agent latches that robot 500 ms after its last message. What does that mean for the robot when `zg-drive` crashes, and for a second robot that is still being driven?
- The site-wide STOP does not name a robot. What does `z` do to a robot whose own e-stop is latched, and why? What does `c` do to the site-wide STOP?
- In `head-on`, each robot sees the other as an obstacle and both stop. Nothing makes one of them give way. Why is that the supervisor's correct behaviour, and where would a rule like "robot-01 goes first" belong?
- The gate is its own file so that this lab can replace it. What would break if the check "`reply.seq == gate.armed_sequence`" were missing and a late reply arrived for an older proposal?

## Done when
Duration: 2:00

`run-qnx-lab.ps1 -Lab 13` (or the Momentics configuration `ZG_Lab13_Drive`) prints `ZG-LAB13 PASS` for your starter code, and you have seen `zg-drive` stop for a person on a running agent.
