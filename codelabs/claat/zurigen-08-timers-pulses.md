id: zurigen-08-timers-pulses
title: ZuriGen Lab 08: Timers and pulses: a software watchdog
summary: Deliver a periodic timer as a pulse and use it to detect that a controller has gone quiet.
categories: Robotics & Medical, QNX OS
tags: intermediate
platforms: QEMU
published: 2026-12-14
featured: false
status: published
authors: Kephotho Solutions
feedback_link: https://github.com/kephothoX/ZuriGen/issues

# ZuriGen Lab 08: Timers and pulses: a software watchdog

## Overview
Duration: 3:00

**Goal:** deliver a periodic timer as a pulse and use it to detect that a controller has gone quiet.
**Level:** intermediate. **Time:** about 60 minutes. **Runs on:** the QNX 8.0 target (a QEMU VM).
**What you will write:** two things in `starter/lab08_watchdog.cpp`: arm the timer (TODO 1) and decide when the watchdog has expired (TODO 2).
**Files:** `starter/lab08_watchdog.cpp` (you edit this), `solution/lab08_watchdog.cpp` (peek only when stuck).

### Get the code

Every ZuriGen lab works on a copy of the ZuriGen repository:

```bash
git clone https://github.com/kephothoX/ZuriGen.git
cd ZuriGen
```

This lab's files are in [codelabs/08-timers-pulses](https://github.com/kephothoX/ZuriGen/tree/main/codelabs/08-timers-pulses). New to ZuriGen? Start with [Lab 00](https://github.com/kephothoX/ZuriGen/blob/main/codelabs/00-environment/README.md) and the [quick start](https://github.com/kephothoX/ZuriGen/blob/main/QUICK_START.md).

ZuriGen is a simulation: nothing in these labs controls a physical robot.

## Background: pulses and timers
Duration: 19:00

A **pulse** is the smallest QNX message: a code and one value. The sender does not wait and nobody replies. A POSIX timer can deliver a pulse to a channel (`SIGEV_PULSE_INIT` plus `timer_create`), so a server can handle clock ticks in the same `MsgReceive` loop as client messages. `zg-agent` does this: a periodic pulse drives its watchdog, which latches the emergency stop for a robot when that robot's controller stops sending. The agent keeps one watchdog clock per robot ID, so one silent robot is latched while the others carry on. The self-test checks it ("silent controller -> STOP_REQUESTED (watchdog)", and "silent robot-b tripped its own watchdog" for two robots at once).
The pieces in this lab:
| Call | Role |
| --- | --- |
| `timer_create(CLOCK_MONOTONIC, &ev, &timer)` | makes a timer whose expiry sends the pulse described by `ev` |
| `timer_settime(timer, 0, &its, nullptr)` | arms it: `it_value` is the first expiry, `it_interval` the period |
| `MsgSendPulse(coid, prio, code, value)` | sends a pulse by hand (the feeder uses it for the "I am alive" kicks) |
| `MsgReceive` returning 0 | means a pulse arrived; the code is in `pulse.code` |

## Read the program
Duration: 8:00

One process, three parts: a timer that should send a TICK pulse every 10 ms, a feeder thread that sends KICK pulses every 20 ms for about 300 ms and then stops, and the main loop. The main loop remembers the time of the last KICK. The watchdog must trip when more than 100 ms have passed since then, and not before. The loop wakes up every 50 ms even if nothing arrives and gives up after 2 seconds, so a broken timer can never hang the program.

## Run it, with a script or from Momentics
Duration: 11:00

You need a running QNX VM (`targets/qnx/momentics/start-vm.ps1`; build the image with `-SshIdent <your public key>` so the script can log in). This lab is one program, so there is no server to start first.
**With the script.** It builds with the Momentics CMake command, copies `lab08_watchdog` to the VM, runs it as root and reads the last line:
```powershell
# your own code (starter/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 08 -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
# the finished program (solution/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 08 -Solution -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
```
**With Momentics.** Import the run configurations once (see `codelabs/momentics/README.md`), build the project, then run `ZG_Lab08_Watchdog` from **Run > Run Configurations > C/C++ QNX Application**. For the finished version use the `_Solution` configuration.

## Make it fail, then fix it
Duration: 14:00

The unmodified starter never arms the timer and never trips. On the test VM it printed:
```
ticks=0  last kick at +295 ms  tripped at +-1 ms  silence=-1 ms
[FAIL] the timer delivered about one pulse per 10 ms (at least 20 ticks)  -- ticks=0
[FAIL] the watchdog tripped once the kicks stopped
ZG-LAB08 FAIL (3 failed check(s))
```
1. TODO 1: fill `its` and call `timer_settime`. Run again: ticks now arrive, but the watchdog still never trips.
2. TODO 2: return true from `watchdog_expired` when `now - last_kick` is greater than `limit_ms`.
The finished program printed, on three runs in a row, `ticks=40  last kick at +294 ms  tripped at +400 ms  silence=106 ms` (the last kick may differ by a millisecond) and `ZG-LAB08 PASS`. The silence is a little more than 100 ms because the watchdog is only looked at when a pulse arrives, so its resolution is the tick period.

## Think about it
Duration: 6:00

- Why does the check allow up to 300 ms of silence and not exactly 100 ms? A QEMU VM is a noisy machine; the margin keeps the lab from failing for reasons that have nothing to do with your code.
- What would happen if the controller sent its kick only at the very end of the limit? Try changing the feeder to `usleep(95 * 1000)`.

## Done when
Duration: 2:00

`run-qnx-lab.ps1 -Lab 08` (or the Momentics configuration) prints `ZG-LAB08 PASS` for your starter code.
