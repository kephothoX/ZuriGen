id: zurigen-05-fault-injection
title: ZuriGen Lab 05: Fault injection and fail-closed behaviour
summary: Prove that each fault yields a stable non-PERMIT verdict and that the robot does not move, then recover through an explicit, logged operator action.
categories: Robotics & Medical
tags: intermediate
platforms: Windows, Linux
published: 2026-12-14
featured: false
status: published
authors: Kephotho Solutions
feedback_link: https://github.com/kephothoX/ZuriGen/issues

# ZuriGen Lab 05: Fault injection and fail-closed behaviour

## Overview
Duration: 3:00

**Goal:** prove that each fault yields a stable non-PERMIT verdict and that the robot does not move,
then recover through an explicit, logged operator action.
**Level:** intermediate. **Time:** about 60 minutes. **Runs on:** the host. The QNX side of fault injection, with malformed
messages, disconnects and the watchdog, runs in `zg-selftest` on the target.
**What you will write:** the `step()` helper in `starter/lab05_faults.cpp`. Every fault check is built on it.
**Files:** `starter/lab05_faults.cpp` (you edit this), `solution/lab05_faults.cpp` (peek only when stuck).

### Get the code

Every ZuriGen lab works on a copy of the ZuriGen repository:

```bash
git clone https://github.com/kephothoX/ZuriGen.git
cd ZuriGen
```

This lab's files are in [codelabs/05-fault-injection](https://github.com/kephothoX/ZuriGen/tree/main/codelabs/05-fault-injection). New to ZuriGen? Start with [Lab 00](https://github.com/kephothoX/ZuriGen/blob/main/codelabs/00-environment/README.md) and the [quick start](https://github.com/kephothoX/ZuriGen/blob/main/QUICK_START.md).

ZuriGen is a simulation: nothing in these labs controls a physical robot.

## Background
Duration: 11:00

"Fail closed" means that when something is wrong or unknown, the system refuses to move.
Two kinds of proof are needed for every fault:

1. **The decision is right:** the expected verdict, with a stable reason code that the UI,
   evidence and tests can rely on.
2. **The gate held:** the robot's position didn't change while the fault was active. The simulator
   moves only when a PERMIT's matching permit is executed.

## Build and run the starter
Duration: 5:00

```powershell
cmake --build --preset host-release --target lab05_faults
.\build\host-release\codelabs\lab05_faults.exe
```
It ends with `ZG-LAB05 FAIL`. `step()` is a stub that does not advance the simulator, so nothing is permitted
and nothing moves.

## Write step()
Duration: 6:00

In `starter/lab05_faults.cpp`, the comment above `step()` gives the four actions. Remember the robot's
`x` before, call `sim.step()`, read `*sim.state().last_decision`, and return the verdict, the reason codes
and both positions. Rebuild and run. The baseline check should pass first, then the fault table.

## Read the fault table
Duration: 19:00

`faults[]` in the code is a table: what to inject, the expected verdict and reason, and how many steps it lasts.

| Fault                | Verdict        | Reason code                     | Lasts                       |
| -------------------- | -------------- | ------------------------------- | --------------------------- |
| person 0.8 m ahead   | STOP_REQUESTED | PERSON_IN_PROTECTIVE_ENVELOPE   | while present               |
| obstacle 0.8 m ahead | STOP_REQUESTED | OBSTACLE_IN_PROTECTIVE_ENVELOPE | while present               |
| one stale frame      | INDETERMINATE  | OBSERVATION_STALE               | 1 step                      |
| localization lost    | REJECT         | LOCALIZATION_INVALID            | until fixed                 |
| emergency stop       | STOP_REQUESTED | EMERGENCY_LATCHED               | until an operator clears it |

To add a fault, add one row, for example a person 3 m ahead with `Verdict::PERMIT`, and check the result.

## The latch and the operator
Duration: 5:00

The emergency latch never times out. It holds for 20 steps here, and the program asserts that.
`clear_emergency()` is the operator action, and it appears in the event log, which becomes evidence.

## Replay
Duration: 5:00

Two runs with the same injections at the same steps must produce identical verdicts and reason codes.
This is the property that `zg-cli replay` and the dashboard's **Replay check** rely on.

## Also try it in the dashboard
Duration: 5:00

```powershell
.\build\host-release\apps\zg-dashboard\zg-dashboard.exe
```

Open http://127.0.0.1:8765/. Load **Clear corridor**, click **Run**, choose **Place person** and
click in front of the robot. The verdict turns to STOP, and the timeline records the injection.

## Check your work
Duration: 3:00

```powershell
pwsh codelabs/assess.ps1                # grades your starter code
pwsh codelabs/assess.ps1 -Solutions     # grades the shipped solution
```

## Done when
Duration: 2:00

Your starter ends with `ZG-LAB05 PASS`. The unmodified starter ends with `ZG-LAB05 FAIL`.
