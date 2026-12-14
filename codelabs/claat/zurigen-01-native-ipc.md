id: zurigen-01-native-ipc
title: ZuriGen Lab 01: QNX native message passing
summary: Write a small QNX service that answers "may the robot drive at this speed?". It must reject malformed, replayed and unknown requests without ever crashing.
categories: Robotics & Medical, QNX OS
tags: beginner
platforms: QEMU
published: 2026-12-14
featured: false
status: published
authors: Kephotho Solutions
feedback_link: https://github.com/kephothoX/ZuriGen/issues

# ZuriGen Lab 01: QNX native message passing

## Overview
Duration: 3:00

**Goal:** write a small QNX service that answers "may the robot drive at this speed?". It must
reject malformed, replayed and unknown requests without ever crashing.
**Level:** beginner. **Time:** about 60 minutes. **Runs on:** the QNX 8.0 target (a QEMU VM).
**What you will write:** three parts of the server loop in `starter/lab01_server.cpp`: the disconnect
pulse, the validation of every request, and the replies.
**Files:** `lab01_protocol.hpp` (shared message format), `starter/lab01_server.cpp` (you edit this),
`starter/lab01_client.cpp` (the check, complete), `solution/lab01_server.cpp` (peek only when stuck).

### Get the code

Every ZuriGen lab works on a copy of the ZuriGen repository:

```bash
git clone https://github.com/kephothoX/ZuriGen.git
cd ZuriGen
```

This lab's files are in [codelabs/01-native-ipc](https://github.com/kephothoX/ZuriGen/tree/main/codelabs/01-native-ipc). New to ZuriGen? Start with [Lab 00](https://github.com/kephothoX/ZuriGen/blob/main/codelabs/00-environment/README.md) and the [quick start](https://github.com/kephothoX/ZuriGen/blob/main/QUICK_START.md).

ZuriGen is a simulation: nothing in these labs controls a physical robot.

## Background: how QNX message passing works
Duration: 11:00

QNX is a microkernel. Services such as drivers, file systems and our supervisor are ordinary
processes, and they talk through **synchronous message passing**:

```
client                                   server
  MsgSend(coid, req, reply) ───────►  MsgReceive(chid, buf)   ← server wakes up
  (client is now REPLY-blocked)          ... validate, decide ...
                            ◄────────  MsgReply(rcvid, reply)  or  MsgError(rcvid, errno)
  MsgSend returns
```

- The kernel copies the bytes directly from the client's buffer to the server's buffer.
  There is no queue in between, so the server works at the client's priority and nothing piles up.
- `rcvid` identifies the blocked client. The server must answer each `rcvid` exactly once.
- `MsgError(rcvid, EBADMSG)` makes the client's `MsgSend()` return `-1` with `errno == EBADMSG`.
  This is how a server says "no" without inventing an error format.
- **Pulses** are tiny, non-blocking notifications, for example "a client disconnected".
  `MsgReceive` returns `rcvid == 0` for them.
- `name_attach("zg-lab01")` creates a channel and publishes it at `/dev/name/local/zg-lab01`.
  `name_open("zg-lab01")` finds it. `name_open` first sends a QNX `_IO_CONNECT` message,
  which the server must accept.

## Read the protocol (`lab01_protocol.hpp`)
Duration: 3:00

Requests and replies are fixed-size structs: 16 bytes and 8 bytes, checked with `static_assert`.
They contain no pointers and no strings, because raw bytes cross the process boundary.
Our message types start at `0x2000`, so they can never be mistaken for QNX's own `_IO_*` messages.

## Read the starter server (`starter/lab01_server.cpp`)
Duration: 11:00

The loop handles messages in a fixed order, and each step is commented in the code:
1. `MsgReceive` into a union large enough for a request, a pulse or an I/O header.
2. `rcvid == 0`: a pulse. On `_PULSE_CODE_DISCONNECT`, free the connection. **(TODO 1)**
3. QNX I/O messages: accept `_IO_CONNECT` (sent by `name_open`) and refuse the rest. This part is done for you.
4. **Validate before trusting any field.** `info.srcmsglen`, the number of bytes the client sent,
   must be exactly `sizeof(Request)`. Then the version and the reserved field must be correct. **(TODO 2)**
5. Decide and reply. Reject speed above 600 mm/s, and reject any sequence number that isn't greater
   than the last one. **(TODO 3)**

Until you finish the TODOs the starter answers every request with `MsgError(rcvid, ENOSYS)`, so the
client fails quickly instead of waiting forever. Ask yourself what would happen if TODO 2 checked
`info.msglen` (bytes received) instead of `info.srcmsglen` (bytes sent). The answer is at the end of this README.

## Write the three TODOs
Duration: 2:00

Edit `starter/lab01_server.cpp`. The comments at each TODO list exactly what to call and which errno to use.
Build it once to catch typing mistakes (the commands in Step 4 do this for you).

## Run it, with a script or from Momentics
Duration: 19:00

You need a running QNX VM. `targets/qnx/momentics/start-vm.ps1` starts one; to let the script below log in,
build the image with `-SshIdent <your public key>`.

**With the script.** It builds with the same CMake command Momentics uses, copies the programs to the VM,
starts the server, runs the client and always stops the server again:

```powershell
# your own code (starter/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 01 -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
# the finished server (solution/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 01 -Solution -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
```

Use the SSH port your VM was started with. The script exits with 0 and prints `RESULT lab 01 (...): PASS`
only when the client printed `ZG-LAB01 PASS`.

**With Momentics.** Import the shared run configurations once (see `codelabs/momentics/README.md`), then:
1. Build the project.
2. **Run > Run Configurations > C/C++ QNX Application**, choose `ZG_Lab01_Server` and click Run. The server keeps running.
3. Run `ZG_Lab01_Client`. Its console shows the checks and ends with `ZG-LAB01 PASS` or `ZG-LAB01 FAIL`.
4. For the finished server use `ZG_Lab01_Server_Solution` followed by `ZG_Lab01_Client_Solution`.

The client is the assessment. With the solution you should see:
```
== Normal requests
[PASS] 0.40 m/s is permitted  -- verdict=0
[PASS] 0.90 m/s is rejected  -- verdict=1
== Replay protection
[PASS] re-sending sequence 4 is rejected  -- verdict=2
== Malformed messages fail closed (and do not crash the server)
[PASS] short message (8 of 16 bytes)  -- errno=Bad message
[PASS] unknown protocol version  -- errno=Protocol error
[PASS] server still answers after bad input  -- verdict=0
...
ZG-LAB01 PASS (0 failed check(s))
```
Before you write anything, the starter prints `ZG-LAB01 FAIL (15 failed check(s))`.

The boot image used by `pwsh targets/qnx/run-on-target.ps1` contains the solution programs, so
`Select-String -Path evidence/qnx-run/console.log -Pattern 'LAB01'` shows the solution's result there.

## QNX notes
Duration: 5:00

- **Fixed names.** `name_attach("zg-lab01")` claims one name. Only one server can own it at a time, so
  a second copy fails with `name_attach: File exists`. If a run is interrupted, stop the old server first (`slay lab01_server` on the target).
- **`/dev/name/local`.** Names registered with `name_attach` show up as files under `/dev/name/local/`.
  On the target, `ls /dev/name/local` lists `zg-lab01` while the server runs, and the name is gone once the server has stopped.
  `name_open` looks the name up there.

## Experiment
Duration: 4:00

Change `kMaxSpeedMmPerS` or remove the `srcmsglen` check, re-run the lab, and watch which checks fail.
Restore the file afterwards. The real supervisor (`targets/qnx/agent/src/main.cpp`) uses the same
structure, with four additions: a CRC, a periodic watchdog pulse, SCHED_FIFO priorities, and a robot ID in
every request, so that it can keep separate state (latch, permit sequence, watchdog) for each robot it serves.

## Done when
Duration: 3:00

`pwsh codelabs/run-qnx-lab.ps1 -Lab 01 ...` prints `ZG-LAB01 PASS` for your starter code, or the
Momentics client console does.
_Answer:_ `msglen` is capped at the receive-buffer size, so a 64-byte message would look like 16 valid
bytes and its extra data would be silently ignored. `srcmsglen` reveals the oversized message.
