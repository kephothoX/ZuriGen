# Lab 03 — The deterministic policy supervisor

**Goal:** see why the safety policy is a pure function, and watch every rule fire.
**Level:** beginner. **Time:** about 45 minutes. **Runs on:** the host (the same code runs inside `zg-agent` on QNX).
**What you will write:** the test fixture in `starter/lab03_policy.cpp`, namely `baseline()` (a healthy
evaluation context) and `add_person()`. The checks that follow are already there and fail until you finish.
**Files:** `starter/lab03_policy.cpp` (you edit this), `solution/lab03_policy.cpp` (peek only when stuck).

## Background

```
Decision = PolicyEvaluator::evaluate(EvaluationContext)
```

`EvaluationContext` holds everything the policy may look at: robot state, mission, the proposed
0.5 m segment, observations **with ages already computed**, "now", the emergency latch and the policy
limits. The evaluator never reads a clock, a file or a sensor. As a result:

- the same input always gives the same verdict and reason codes, on any machine;
- every decision can be replayed from evidence;
- the host tests prove the behaviour of the QNX binary.

Rules run in a fixed order, and the **first** failing rule decides:
request validity → robot state → emergency/fault → mission → observations → map bounds →
restricted zones → protective envelope → speed → PERMIT.

## Step 1 — Build and run the starter
```powershell
cmake --build --preset host-release --target lab03_policy
.\build\host-release\codelabs\lab03_policy.exe
```
It ends with `ZG-LAB03 FAIL`. That is expected: `baseline()` returns an almost empty context, so
the policy refuses everything. `pwsh codelabs/assess.ps1` grades your starter from the command line.
This lab runs on the host, so it does not need Momentics or QNX.
## Step 2 — Write baseline()
Open `starter/lab03_policy.cpp`. The comment above `baseline()` lists what to fill in, field by field.
You are building a robot at (2, 10) that asks to drive 0.5 m east at 0.4 m/s with one fresh,
confident observation. When you are done, the first check, "clear corridor", must say `PASS`.
Rebuild and run after each group of fields. The explanation line printed under each check
(`why: ...`) tells you which rule refused your context, which is the fastest way to find a missing field.
## Step 3 — Write add_person()
Add a PERSON detection to observation 0 at the map position given. Give it confidence 0.9. The
"person inside the protective envelope" check should now pass.
## Step 4 — Read the output against the code
Each block after the baseline changes one thing and shows which rule catches it, with the evaluator's own explanation:
```
[PASS] person inside the protective envelope  -- STOP_REQUESTED PERSON_IN_PROTECTIVE_ENVELOPE
       why: Person detection 'det-person' is within protective radius 1.200000 m of proposed segment ...
[PASS] segment touching the restricted zone boundary  -- REJECT RESTRICTED_ZONE_INTERSECTION
[PASS] stale observation  -- INDETERMINATE OBSERVATION_STALE
```
Notice three things:
1. **Touching is intersecting.** A segment that ends exactly on the restricted zone's edge is rejected.
2. **Unknown is not clear.** No observation gives `INDETERMINATE`, never PERMIT.
3. **Order matters.** With an emergency, a person and excess speed all present, only `EMERGENCY_LATCHED`
   is reported, because the emergency rule comes first.
A PERMIT is bound to one action ID, robot, sequence number and policy hash. The simulator executes
only a matching, unexpired permit. That is the single permit gate.
## Step 5 — Experiment
Move the person in "person outside the envelope" to `(2.6, 11.1)`. That point is 1.1 m from the
segment, inside the 1.2 m radius. Re-run and see the check fail. Restore the value afterwards.
Optional: open the dashboard, load the **Person in path** scenario and compare its verdict with the
check you just made pass.
## Check your work
```powershell
pwsh codelabs/assess.ps1                # grades your starter code
pwsh codelabs/assess.ps1 -Solutions     # grades the shipped solution
ctest --test-dir build/host-release -R codelab.lab03 --output-on-failure   # solution under ctest
```
## Done when

Your starter ends with `ZG-LAB03 PASS`. The unmodified starter ends with `ZG-LAB03 FAIL`.
