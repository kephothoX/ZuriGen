id: zurigen-12-capstone
title: ZuriGen Lab 12: Capstone: add a safety rule end to end
summary: Read the whole ZuriGen codebase from the domain types up to the dashboard, then add one new safety rule yourself and follow it through every layer it touches.
categories: Robotics & Medical
tags: advanced
platforms: Windows, Linux
published: 2026-12-14
featured: false
status: published
authors: Kephotho Solutions
feedback_link: https://github.com/kephothoX/ZuriGen/issues

# ZuriGen Lab 12: Capstone: add a safety rule end to end

## Overview
Duration: 3:00

**Goal:** read the whole ZuriGen codebase from the domain types up to the dashboard, then add one new
safety rule yourself and follow it through every layer it touches.
**Level:** capstone. **Time:** about 3 hours (the tour is 90 minutes, the rule is 90). **Runs on:** the host.
The same policy code runs inside `zg-agent` on QNX, so the rule you write here is a rule the QNX agent would enforce too.
**What you will write:** the function `violates_zone_speed()` in `starter/lab12_capstone.cpp`. Later, optionally, the
same rule inside a *copy* of `libs/policy`.
**Files:** `starter/lab12_capstone.cpp` (you edit this), `solution/lab12_capstone.cpp` (peek only when stuck).
**Before you start:** finish labs 03 to 06. This lab assumes you already know the evaluator, fault injection and the evidence chain.
Everything here is **simulation only**. Nothing in this lab drives hardware.

### Get the code

Every ZuriGen lab works on a copy of the ZuriGen repository:

```bash
git clone https://github.com/kephothoX/ZuriGen.git
cd ZuriGen
```

This lab's files are in [codelabs/12-capstone](https://github.com/kephothoX/ZuriGen/tree/main/codelabs/12-capstone). New to ZuriGen? Start with [Lab 00](https://github.com/kephothoX/ZuriGen/blob/main/codelabs/00-environment/README.md) and the [quick start](https://github.com/kephothoX/ZuriGen/blob/main/QUICK_START.md).

ZuriGen is a simulation: nothing in these labs controls a physical robot.

## Background
Duration: 17:00

The shipped policy has one speed limit for the whole map (0.6 m/s, `max_linear_speed_mps` in
`libs/policy/include/zg/policy/policy_config.hpp`). Real sites often want a lower limit in some places:
at a ward entrance, near a lift, in a narrow corridor. The new rule in this lab is exactly that:
> **Ward entrance rule.** Inside the zone "ward-entrance" (an 8 m to 12 m square on the lab's 20 m map) the robot may not
> ask for more than 0.3 m/s. If the proposed segment touches the zone and asks for more, the verdict is `REJECT`
> with the new reason `ZONE_SPEED_LIMIT_EXCEEDED`.
I checked that the rule is new: `PolicyEvaluator::check_speed` in `libs/policy/src/evaluator.cpp` compares the requested speed with
the single `ctx.config->max_linear_speed_mps` and nothing else, and `ZoneDefinition` has no speed field.
The shipped code stays as it is. The graded lab program implements the rule in the lab file, around the real evaluator.
Step 13 shows how to make the real change on a copy of the repository.

## Build the picture
Duration: 10:00

Open these in your editor, in this order. You are not reading every line, only looking for the answers to the questions in each step.
```
libs/domain  ->  libs/geometry  ->  libs/policy  ->  libs/simulator  ->  libs/evidence
libs/transport  ->  targets/qnx/agent  ->  apps/zg-dashboard
```
Data flows left to right: a proposed movement is judged by the policy, the decision is recorded as evidence,
and the same decision is shown on the dashboard. The policy is the only place that decides.
Write down one sentence for each layer as you go. You will compare them with the end of the lab.

## Domain: the vocabulary
Duration: 8:00

Files: `libs/domain/include/zg/domain/enums.hpp`, `libs/domain/include/zg/domain/types.hpp`, `libs/domain/src/enums.cpp`.
Look for:
1. The four verdicts in `Verdict`. Which one is the default value of `Decision::verdict`? Why would a safety system choose that default?
2. The comment above `ReasonCode` says the spelling is part of the evidence format. Where is each code turned into text? (`to_string(ReasonCode)` in `enums.cpp`.)
3. `SITE_STOP_ACTIVE` is the last entry of `ReasonCode`. Why are new codes appended and never inserted?
4. Which fields does a `Permit` carry, and which `Decision` field holds it?

## Geometry: touching counts
Duration: 5:00

Files: `libs/geometry/include/zg/geometry/point.hpp`, `polygon.hpp`, `segment.hpp`.
Look for:
1. `point_in_polygon`: what happens to a point exactly on the boundary?
2. `segment_intersects_polygon`: which two cases return true?
3. Every function documents boundary contact as intersection (the requirement is labelled FR-004 in the comments). Remember that: your rule uses the same convention.

## Policy: the pure function
Duration: 10:00

Files: `libs/policy/include/zg/policy/evaluator.hpp`, `evaluation_context.hpp`, `policy_config.hpp`, `demo_policy.hpp`, and `libs/policy/src/evaluator.cpp`.
Look for:
1. At the end of `evaluator.cpp`, `PolicyEvaluator::evaluate` runs the checks in a fixed order and the first failing check wins. Write the order down. Where would a zone speed rule fit?
2. `check_speed` is the last check before the permit. What does it compare, and is the comparison `>` or `>=`?
3. `make_rejection` fills in every decision field the same way. Which function builds a permit (`issue_permit`)?
4. `evaluation_context.hpp`: where does the evaluator get "now" from? (It never reads a clock; the caller supplies it.)

## Simulator: the world and the single permit gate
Duration: 7:00

Files: `libs/simulator/include/zg/simulator/simulator.hpp`, `libs/simulator/src/simulator.cpp`, `demo_setup.hpp`, `hospital_map.hpp`.
Look for:
1. `Simulator::step()` builds an `EvaluationContext`, calls `PolicyEvaluator`, and only a matching permit moves the robot.
2. `inject_person`, `inject_obstacle` and the other fault injectors. These are how lab 05 and the dashboard create situations.
3. `make_demo_policy_for` in `demo_setup.hpp` builds the policy the dashboard uses from the map's zones.
4. `kRequestSpeedMps` in `simulator.cpp`: what speed does the simulated robot always ask for?

## Evidence: the hash chain
Duration: 7:00

Files: `libs/evidence/include/zg/evidence/event.hpp`, `writer.hpp`, `verifier.hpp`, `replay.hpp`, and `libs/evidence/src/verifier.cpp`.
Look for:
1. `previous_event_hash` and `event_hash` in `EvidenceEvent`: which two things does each event commit to?
2. `EvidenceWriter::append` sets both hashes. Why can nobody edit the middle of a file without being noticed?
3. In `verifier.cpp`, `parse_reason_code` turns the text of a reason code back into the enum. The comment above it says unknown codes are skipped. Keep this in mind for Step 14.

## Transport: frames and CRC
Duration: 9:00

Files: `libs/transport/include/zg/transport/message.hpp`, `proposal_codec.hpp`, `context_builder.hpp`, `operator_auth.hpp`.
Look for:
1. The frame layout comment at the top of `message.hpp`: magic, version, kind, flags, payload and a CRC-32. What is the maximum payload?
2. `is_valid` style helpers reject a bad magic, a bad version, an oversize payload and a bad CRC. This is why a corrupted frame cannot become a movement.
3. `decode_proposal` rejects rather than repairs. Which kinds of input does its comment say it rejects?
4. `context_builder.hpp` converts a request into an `EvaluationContext`. Which field of the request becomes `requested_speed_mps`?

## The QNX agent
Duration: 12:00

File: `targets/qnx/agent/src/main.cpp`.
Look for:
1. The `name_attach` call: this is how clients find `zg-agent` (you met it in lab 01).
2. The `MsgReceive` loop: each message is checked (framing, CRC), decoded, turned into a context and handed to `PolicyEvaluator evaluator`.
3. The fixed-priority channel, the watchdog and the operator authorization from labs 07 to 09. Find the part of the file that implements each. The latch, the permit sequence and the watchdog clock are kept for each robot ID in `RobotSupervisor` (`libs/transport/include/zg/transport/robot_supervisor.hpp`), the same code the host tests run.
4. The agent calls the very same `evaluate` function the host tests call. That is why host tests can prove the behaviour of the QNX binary.

## The dashboard
Duration: 10:00

Files: `apps/zg-dashboard/src/dashboard_app.cpp`, `apps/zg-dashboard/web/view.js`, `apps/zg-dashboard/tests/view.test.js`.
Look for:
1. `scenario_presets()` in `dashboard_app.cpp`: the situations you can load. Which ones would exercise a speed rule? (Hint: none of them changes the robot's speed.) Some presets have a `robots` list: those run several robots, each judged on its own.
2. `REASON_TEXT` in `view.js`: the plain-English sentence for each reason code. A reason code with no sentence shows "Unrecognised reason code."
3. `verdictInfo` in `view.js`: `INDETERMINATE` is shown as UNKNOWN, and every colour has a text label.
Now compare your nine one-line summaries with what you expected in Step 1.

## Run the starter and read the checks
Duration: 8:00

```powershell
cmake --build --preset host-release --target lab12_capstone
.\build\host-release\codelabs\lab12_capstone.exe
```
It ends with `ZG-LAB12 FAIL`. The starter's `baseline()` is the context you built in lab 03, so the first checks pass.
The failing checks are the ones that expect `ZONE_SPEED_LIMIT_EXCEEDED`, because `violates_zone_speed()` always returns `false`.
Read `evaluate_with_zone_limit()` in the starter. It runs the real evaluator first. Only when the real evaluator would
`PERMIT` does the new rule get a say. This places your rule after every existing rule, next to the global speed check.

## Write the rule
Duration: 6:00

In `starter/lab12_capstone.cpp`, complete `violates_zone_speed(ctx, zone)`:
1. Build a `zg::geometry::Segment` from `ctx.proposed_action` (`start_x_m`, `start_y_m` to `end_x_m`, `end_y_m`).
2. Ask `zg::geometry::segment_intersects_polygon(segment, zone.boundary)`.
3. Return true when it intersects **and** `requested_speed_mps` is greater than `zone.max_speed_mps`.
Rebuild and run. Read the `PASS` and `FAIL` lines: a speed exactly equal to 0.3 m/s must be allowed, and a segment that only touches the zone edge must be refused.

## Rule order
Duration: 11:00

Two checks at the end of the program prove that the existing rules still win:
- Inside the zone at 0.9 m/s the reported reason is `SPEED_LIMIT_EXCEEDED` (the global rule), not the zone rule.
- Inside the zone with a person within 1.2 m the verdict is `STOP_REQUESTED` for the person, not `REJECT` for the speed.
Both follow from placing the rule last. Write one sentence explaining why a new rule that is *less* severe than an existing one must come after it.
Then try the opposite experiment: move the zone check before the real evaluator in `evaluate_with_zone_limit()`
and run again. Which check fails? Put it back afterwards.

## Make the real change on a copy
Duration: 26:00

Do this on a **copy** of the repository (for example `Copy-Item` the folder without `build\`), never on the shipped tree. These are the edits.
1. `libs/domain/include/zg/domain/enums.hpp`: append `ZONE_SPEED_LIMIT_EXCEEDED` as the last `ReasonCode` (after `SITE_STOP_ACTIVE`).
2. `libs/domain/src/enums.cpp`: add `case ReasonCode::ZONE_SPEED_LIMIT_EXCEEDED: return "ZONE_SPEED_LIMIT_EXCEEDED";`.
3. `libs/policy/include/zg/policy/policy_config.hpp`: add `double max_speed_mps{0.0};` to the end of `ZoneDefinition` (0 means the zone has no limit of its own). Because it is last and has a default, the existing `{zone_id, kind, boundary, {...}}` initialisers still compile.
4. `libs/policy/src/policy_config.cpp`: in `is_valid()`, reject a zone whose `max_speed_mps` is not finite or is negative.
5. `libs/policy/include/zg/policy/evaluator.hpp` and `libs/policy/src/evaluator.cpp`: declare and write `check_zone_speed`. It loops over `ctx.config->zones`, skips zones with `max_speed_mps <= 0`, tests `segment_intersects_polygon(action_segment(ctx), zone.boundary)` and returns `make_rejection(ctx, Verdict::REJECT, {ReasonCode::ZONE_SPEED_LIMIT_EXCEEDED}, "...")` when the requested speed is greater than the zone's limit.
6. In `PolicyEvaluator::evaluate`, add `if (auto d = check_zone_speed(ctx)) return *d;` directly after the `check_speed` line.
7. `libs/policy/tests/test_evaluator.cpp`: add a `TEST` that puts a zone with `max_speed_mps = 0.2` into a copy of the test config and checks three cases: outside the zone gives `PERMIT`, inside at 0.3 m/s gives `REJECT` with the new reason, inside at exactly 0.2 m/s gives `PERMIT`.
Then build the copy and run its tests. These edits were applied to a copy of this repository to check them: the build had no warnings, and the whole test suite passed, including the new zone test and the lab 12 solution. You can confirm the same on your copy with `ctest --test-dir <your build folder> -R PolicyEvaluator`.

## Follow the change outward
Duration: 27:00

A new reason code touches more than the policy. On your copy, go through each place and decide what is needed:
1. **Evidence replay.** `parse_reason_code` in `libs/evidence/src/verifier.cpp` has one line per code. Add `ZONE_SPEED_LIMIT_EXCEEDED`. Without it, a recorded decision that used the new code would be read back without that code, because the comment above the function says unknown codes are skipped.
2. **Dashboard text.** Add the code to `REASON_TEXT` in `apps/zg-dashboard/web/view.js` with a plain sentence such as "The requested speed is above this zone's limit." `apps/zg-dashboard/tests/view.test.js` checks that every reason code has text, so add the new code to the list it loops over. Run `node apps/zg-dashboard/tests/view.test.js`.
3. **Simulator and a preset (optional, changes what you see).** The simulated robot always requests `kRequestSpeedMps` (0.4 m/s) in `libs/simulator/src/simulator.cpp`. Before you try anything, predict: if `make_demo_policy_for` gave the "public-corridor" zone a limit of 0.3 m/s, what would the robot do when it reaches that zone? Then try it on the copy and add a preset to `scenario_presets()` in `dashboard_app.cpp` if you want one that shows the rule.
4. **The QNX agent.** `zg-agent` links the same `zg-policy` library, so it picks up the rule when it is rebuilt. Nothing in `targets/qnx/agent/src/main.cpp` needs a change for the rule itself, and a new rule applies to every robot the agent serves.
5. **Curriculum.** If you add a lab check for the dashboard, add its checklist entry to `codelabs/curriculum.json` (see the entry for lab 12).
Item 3 is the one place where the rule changes what the dashboard shows, which is why it is a decision for you, not part of the graded program.

## Check your work
Duration: 3:00

```powershell
pwsh codelabs/assess.ps1                # grades your starter code
pwsh codelabs/assess.ps1 -Solutions     # grades the shipped solution
ctest --test-dir build/host-release -R codelab.lab12 --output-on-failure   # solution under ctest
```

## Done when
Duration: 4:00

Your starter ends with `ZG-LAB12 PASS`. The unmodified starter ends with `ZG-LAB12 FAIL`.
For the full capstone, your copy of the repository also builds with the rule applied and its policy tests pass, and you can say in one sentence what each layer does.
