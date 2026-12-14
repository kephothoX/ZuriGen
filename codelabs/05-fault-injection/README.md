# Lab 05 — Fault injection and fail-closed behaviour

**Goal:** prove that each fault yields a stable non-PERMIT verdict and that the robot does not move,
then recover through an explicit, logged operator action.
**Level:** intermediate. **Time:** about 60 minutes. **Runs on:** the host. The QNX side of fault injection, with malformed
messages, disconnects and the watchdog, runs in `zg-selftest` on the target.
**What you will write:** the `step()` helper in `starter/lab05_faults.cpp`. Every fault check is built on it.
**Files:** `starter/lab05_faults.cpp` (you edit this), `solution/lab05_faults.cpp` (peek only when stuck).

## Background

"Fail closed" means that when something is wrong or unknown, the system refuses to move.
Two kinds of proof are needed for every fault:

1. **The decision is right:** the expected verdict, with a stable reason code that the UI,
   evidence and tests can rely on.
2. **The gate held:** the robot's position didn't change while the fault was active. The simulator
   moves only when a PERMIT's matching permit is executed.

## Step 1 — Build and run the starter
```powershell
cmake --build --preset host-release --target lab05_faults
.\build\host-release\codelabs\lab05_faults.exe
```
It ends with `ZG-LAB05 FAIL`. `step()` is a stub that does not advance the simulator, so nothing is permitted
and nothing moves.
## Step 2 — Write step()
In `starter/lab05_faults.cpp`, the comment above `step()` gives the four actions. Remember the robot's
`x` before, call `sim.step()`, read `*sim.state().last_decision`, and return the verdict, the reason codes
and both positions. Rebuild and run. The baseline check should pass first, then the fault table.
## Step 3 — Read the fault table
`faults[]` in the code is a table: what to inject, the expected verdict and reason, and how many steps it lasts.

| Fault                | Verdict        | Reason code                     | Lasts                       |
| -------------------- | -------------- | ------------------------------- | --------------------------- |
| person 0.8 m ahead   | STOP_REQUESTED | PERSON_IN_PROTECTIVE_ENVELOPE   | while present               |
| obstacle 0.8 m ahead | STOP_REQUESTED | OBSTACLE_IN_PROTECTIVE_ENVELOPE | while present               |
| one stale frame      | INDETERMINATE  | OBSERVATION_STALE               | 1 step                      |
| localization lost    | REJECT         | LOCALIZATION_INVALID            | until fixed                 |
| emergency stop       | STOP_REQUESTED | EMERGENCY_LATCHED               | until an operator clears it |

To add a fault, add one row, for example a person 3 m ahead with `Verdict::PERMIT`, and check the result.

## Step 4 — The latch and the operator

The emergency latch never times out. It holds for 20 steps here, and the program asserts that.
`clear_emergency()` is the operator action, and it appears in the event log, which becomes evidence.

## Step 5 — Replay

Two runs with the same injections at the same steps must produce identical verdicts and reason codes.
This is the property that `zg-cli replay` and the dashboard's **Replay check** rely on.

## Also try it in the dashboard

```powershell
.\build\host-release\apps\zg-dashboard\zg-dashboard.exe
```

Open http://127.0.0.1:8765/. Load **Clear corridor**, click **Run**, choose **Place person** and
click in front of the robot. The verdict turns to STOP, and the timeline records the injection.

## Check your work
```powershell
pwsh codelabs/assess.ps1                # grades your starter code
pwsh codelabs/assess.ps1 -Solutions     # grades the shipped solution
```
## Done when
Your starter ends with `ZG-LAB05 PASS`. The unmodified starter ends with `ZG-LAB05 FAIL`.
