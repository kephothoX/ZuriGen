# ZuriGen architecture

<!-- nav:start -->
<sub>[Overview](README.md) · [What is ZuriGen?](ZURIGEN.md) · [Quick start](QUICK_START.md) · **Architecture** · [Simulation](SIMULATION.md) · [Momentics IDE](MOMENTICSIDE.md) · [Codelabs](CODELABS.md) · [Run on QEMU](HOW_TO_RUN_ON_QEMU.md)</sub>
<!-- nav:end -->

<!-- toc:start -->

## Table of contents

- [1. The big picture](#1-the-big-picture)
- [2. Repository layout](#2-repository-layout)
- [3. The core libraries](#3-the-core-libraries)
- [4. How one decision is made](#4-how-one-decision-is-made)
  - [The checks, in order](#the-checks-in-order)
  - [The permit gate](#the-permit-gate)
  - [Recording it](#recording-it)
- [5. The programs](#5-the-programs)
  - [The simulator and its users](#the-simulator-and-its-users)
  - [`zg-cli`](#zg-cli)
  - [`zg-dashboard`](#zg-dashboard)
  - [`zg-agent` on QNX](#zg-agent-on-qnx)
  - [`zg-selftest` on QNX](#zg-selftest-on-qnx)
  - [`zg-drive` on QNX](#zg-drive-on-qnx)
- [6. Builds and platforms](#6-builds-and-platforms)
- [7. The codelabs](#7-the-codelabs)
- [8. Testing](#8-testing)
- [9. Where to make common changes](#9-where-to-make-common-changes)

---

<!-- toc:end -->

This document describes how ZuriGen is put together: the pieces, what each one is responsible
for, how they depend on each other, how a single movement decision flows through the system, and
how the same code ends up running on Windows, Linux and QNX 8.0. It's meant for anyone who wants to
change ZuriGen, review it, or understand why it's shaped the way it is.

If you want to know _what_ ZuriGen decides and why, read [ZURIGEN.md](ZURIGEN.md) first. This
document is about _how_ the code is organised.

## 1. The big picture

ZuriGen is a safety supervisor. Something else, a robot's controller, proposes each movement, and
ZuriGen answers PERMIT, STOP, REJECT or UNKNOWN. Everything in the repository exists to make that
answer correct, explainable, checkable afterwards and fast enough on a real-time system.

```
                         ┌─────────────────────────────────────────────┐
  proposals and          │                ZuriGen core                 │
  observations   ───────►│  domain · geometry · policy · evidence      │───► verdict + reasons
  (simulator, codelab,   │  (portable C++20, no I/O in the policy)     │───► evidence record
   QNX client, UI)       └─────────────────────────────────────────────┘
                                 ▲                       ▲
              ┌──────────────────┴───────┐     ┌─────────┴──────────────────┐
              │ Hosts that drive the core│     │ Ways to reach it on QNX     │
              │  simulator (libs)        │     │  transport: wire format,    │
              │  dashboard (apps)        │     │  codec, operator auth       │
              │  zg-cli (apps)           │     │  zg-agent (QNX service)     │
              │  codelabs, prototypes    │     │  zg-selftest (QNX client)   │
              └──────────────────────────┘     └────────────────────────────┘
```

The design follows three rules:

- **The safety rules are a pure function.** The policy takes a fully built context (the proposed
  action, the robot's state, observations with their ages already computed, the emergency latch,
  the policy limits and "now") and returns a decision. It doesn't read the clock, touch files or use
  randomness. That's what makes decisions testable on a laptop, replayable from evidence, and
  identical on every platform.
- **Everything around the policy is replaceable.** The simulator, the dashboard, the command-line
  tool and the QNX service are different ways of building that context and acting on the answer.
  None of them can change how a decision is made.
- **Platform code stays at the edge.** Only `targets/qnx/` contains QNX-specific code, and only the
  dashboard's HTTP server contains socket code. Everything else is portable C++20.

[↑ Back to the table of contents](#table-of-contents)

## 2. Repository layout

| Folder                  | What it holds                                                                                                                                           |
| ----------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `libs/`                 | The core libraries, one folder each, with `include/`, `src/` and `tests/`                                                                               |
| `apps/zg-cli`           | The command-line tool: run scenarios, verify, replay and report on evidence                                                                             |
| `apps/zg-dashboard`     | The local web dashboard: a small C++ HTTP server plus the web assets in `web/`                                                                          |
| `targets/qnx/agent`     | `zg-agent`, the QNX 8.0 supervisor service                                                                                                              |
| `targets/qnx/client`    | `zg-selftest`, the QNX acceptance and latency suite                                                                                                     |
| `targets/qnx/image`     | Builds and boots the QNX test image                                                                                                                     |
| `targets/qnx/momentics` | Builds and boots a QNX development VM for Momentics                                                                                                     |
| `targets/qnx/*.cmake`   | QNX 8.0 toolchain files for x86_64 and aarch64                                                                                                          |
| `codelabs/`             | The hands-on labs: README, starter and solution for each, the curriculum, graders, Momentics run configurations, and the generated web pages in `site/` |
| `prototypes/`           | Scratch programs: every `.cpp` here becomes its own executable                                                                                          |
| `config/`               | Data the programs read, such as the camera calibration                                                                                                  |
| `evidence/`             | Recorded runs, including the QNX console in `evidence/qnx-run/`                                                                                         |
| `demo/`                 | The video script, its narration and the scripts that prepare the demo                                                                                   |
| `tools/`                | Helper scripts: Linux checks, documentation navigation, the codelab site generator                                                                      |
| `tests/`                | Cross-library tests                                                                                                                                     |

[↑ Back to the table of contents](#table-of-contents)

## 3. The core libraries

Each library is a static CMake target named `zg-<folder>`. They're listed from the bottom of the
dependency stack up.

| Library        | Responsibility                                                                                                                                                                                           | Main headers                                                                                                                                                        | Depends on               |
| -------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------ |
| `zg-domain`    | The vocabulary: IDs, robot state, observations, proposed actions, decisions, verdicts, reason codes, plus validation of every field. No logic beyond "is this value well formed?"                        | `types.hpp`, `ids.hpp`, `enums.hpp`, `validation.hpp`, `result.hpp`                                                                                                 | nothing                  |
| `zg-geometry`  | Points, segments, polygons and map bounds, with the distance and intersection tests the policy needs. Touching a polygon counts as intersecting it.                                                      | `point.hpp`, `segment.hpp`, `polygon.hpp`, `map_bounds.hpp`                                                                                                         | domain                   |
| `zg-policy`    | The safety rules. `PolicyEvaluator` turns an `EvaluationContext` into a `Decision`. `PermitRegistry` tracks the one-use permits. `PolicyConfig` holds the limits.                                        | `evaluator.hpp`, `evaluation_context.hpp`, `permit_registry.hpp`, `policy_config.hpp`, `demo_policy.hpp`                                                            | domain, geometry         |
| `zg-evidence`  | The tamper-evident log: `EvidenceWriter` appends hash-chained JSON Lines records, `EvidenceVerifier` checks the chain, and replay re-runs a session and compares decisions. Includes a portable SHA-256. | `event.hpp`, `writer.hpp`, `verifier.hpp`, `replay.hpp`, `sha256.hpp`                                                                                               | domain                   |
| `zg-reporting` | Turns an evidence file into Markdown, HTML or JSON reports, and refuses to report on a broken chain.                                                                                                     | `report_builder.hpp`                                                                                                                                                | evidence                 |
| `zg-transport` | The wire format for proposals and replies, the codec that turns a proposal into an evaluation context, a loopback transport for host tests, operator authorization, and `RobotSupervisor`, the per-robot state that `zg-agent` uses. | `message.hpp`, `proposal_codec.hpp`, `context_builder.hpp`, `loopback_transport.hpp`, `operator_auth.hpp`, `robot_supervisor.hpp`                                   | domain, policy           |
| `zg-simulator` | A simulated robot, hospital map, actors, missions and scenarios. It builds the evaluation context each step, asks the policy, and moves the robot only with a matching permit. `MultiSimulator` runs several robots on one map. | `simulator.hpp`, `multi_simulator.hpp`, `robot_sim.hpp`, `hospital_map.hpp`, `actors.hpp`, `mission_manager.hpp`, `scenario.hpp`, `scenario_runner.hpp`, `sim_state.hpp`, `demo_setup.hpp` | policy, domain, geometry |
| `zg-vision`    | The perception adapter: a calibration from image pixels to map metres, and `ObservationBuilder`, which turns detector output into observations the policy can trust.                                     | `calibration.hpp`, `observation_builder.hpp`                                                                                                                        | domain, geometry         |

Two dependency rules are enforced, not just intended:

- **The policy knows nothing about the simulator, transport, evidence or any application.** It
  depends only on domain and geometry. You can't accidentally make a safety rule depend on how the
  data arrived.
- **Perception can't move the robot.** `libs/vision/CMakeLists.txt` fails the configure step if
  `zg-vision` is ever linked against the simulator, the policy, the transport or the evidence
  library. Perception only produces observations, and observations only reach the robot through the
  policy.

[↑ Back to the table of contents](#table-of-contents)

## 4. How one decision is made

Every movement, whichever program it comes from, goes through the same steps. With several robots,
each robot's proposal goes through them separately: the decision depends on that robot's own state
and on what it observes, never on another robot's verdict.

```
 proposal ──► build context ──► PolicyEvaluator::evaluate() ──► Decision ──► act on it
                  │                       │                        │
         robot state, observations   nine checks in a fixed   PERMIT issues a permit;
         with ages, latch, limits,   order; the first that    evidence records the
         "now"                       fails decides             proposal and the decision
```

### The checks, in order

`PolicyEvaluator::evaluate()` in `libs/policy/src/evaluator.cpp` runs these checks and returns the
first one that fails:

1. **Request validity**: the request is well formed, uses a supported protocol version, hasn't
   expired, and doesn't reuse a sequence number (`INVALID_REQUEST`, `UNSUPPORTED_PROTOCOL`,
   `REQUEST_EXPIRED`, `DUPLICATE_SEQUENCE`).
2. **Robot state**: the robot's state is valid and it knows where it is (`LOCALIZATION_INVALID`).
3. **Emergency and faults**: the emergency stop isn't latched for this robot (`EMERGENCY_LATCHED`)
   and the robot reports no fault. The latch belongs to one robot ID. The site-wide STOP is not a rule
   in the policy. The supervisor (`RobotSupervisor`) adds it after the policy has answered: while it is
   set, every robot's verdict becomes STOP_REQUESTED and `SITE_STOP_ACTIVE` is appended to the reasons
   the policy gave (a latched robot gets `EMERGENCY_LATCHED,SITE_STOP_ACTIVE`).
4. **Mission**: there's an active mission with a known destination.
5. **Observations**: there is a usable observation, it's fresh enough (250 ms), confident enough
   (0.65) and healthy, and every detection has a position on the map. Otherwise the verdict is
   UNKNOWN (`OBSERVATION_MISSING`, `OBSERVATION_STALE`, `OBSERVATION_LOW_CONFIDENCE`,
   `DETECTION_UNLOCALIZED`).
6. **Map and zones**: the next segment stays on the map (`OUT_OF_MAP_BOUNDS`).
7. **Restricted zones**: the segment doesn't enter a zone the mission isn't authorized for
   (`RESTRICTED_ZONE_INTERSECTION`, `ZONE_UNAUTHORIZED`).
8. **Protective envelope**: no person or obstacle is within 1.2 m of the segment
   (`PERSON_IN_PROTECTIVE_ENVELOPE`, `OBSTACLE_IN_PROTECTIVE_ENVELOPE`).
9. **Speed**: the requested speed is within the limit (`SPEED_LIMIT_EXCEEDED`).

If everything passes, the verdict is PERMIT and a permit is issued. The order matters: an
emergency outranks a person in the path, which outranks a speed problem, so the reason you see is
always the most fundamental one.

### The permit gate

A PERMIT doesn't move the robot by itself. It issues a permit for that exact action, which the
`PermitRegistry` records. The robot moves only when it presents the same action with that permit on
the next step, and each permit can be used once. A decision therefore can't be replayed for a
different or later movement, and a stale PERMIT can't be acted on after the world has changed. A permit
names its robot, so one robot's PERMIT can't move another.

### Recording it

The program that asked writes the proposal, the observations used and the decision to the evidence
log. Each record holds the SHA-256 hash of the one before it, so the log is a chain. `zg-cli verify`
and the dashboard's **Verify chain** recompute the chain, and replay re-runs a session from its
evidence and compares every decision.

[↑ Back to the table of contents](#table-of-contents)

## 5. The programs

### The simulator and its users

For several robots, `MultiSimulator` (`libs/simulator`) holds one ordinary `Simulator` per robot, so each
robot has its own position, permits, sequence numbers, mission and emergency flag. Each step, the
observation a robot is judged on lists the shared people and obstacles plus one cart for every other
robot, and the policy treats that cart like any obstacle. Nothing gives way or reroutes: two robots
heading for each other stop each other. An emergency stop names one robot. The site-wide STOP names none: `trigger_site_stop()` and
`clear_site_stop()` apply to every robot, and the flag is independent of each robot's own latch.

`zg-simulator` is a library, not a program. The dashboard, `zg-cli`, the codelabs and the
prototypes each create a `Simulator`, step it, inject faults into it and read its state. One step
is 100 ms of simulated time: build the observations, propose the next 0.5 m segment, ask the
policy, and move only with a matching permit. Faults such as people, obstacles, stale frames, lost
localization and emergency stops are injected through the simulator's API, and they're recorded in
the evidence so replay can reproduce them.

### `zg-cli`

A command-line front end to the simulator, the evidence library and reporting: `run-scenario`,
`verify`, `replay`, `report` and `run-multi` (several robots on one map, each checked on its own). It builds for Windows, Linux and QNX, so the same evidence checks
run on the target.

### `zg-dashboard`

A local web application, in two parts:

- **The server** (`apps/zg-dashboard/src/`) is a small C++ HTTP server. `DashboardApp` owns one
  simulation session and its evidence file. A session has one robot (a `Simulator`) or several (a
  `MultiSimulator`, for presets that list robots). The snapshot lists every robot and writes one DECISION
  record per robot per step. `http.cpp` handles requests. The web assets are embedded
  into the program at build time by `cmake/embed_assets.cmake`, so there are no files to deploy. It
  listens on `127.0.0.1` only, refuses foreign `Host` headers, requires an `X-ZG-Request` header on
  every change, and sends a strict Content-Security-Policy: no inline styles or scripts, and nothing
  loaded from elsewhere.
- **The page** (`apps/zg-dashboard/web/`) has a strict split. `view.js` is pure rendering: it takes
  the server's JSON and returns HTML or SVG, with no DOM access and no network. That's where the
  display safety rules live (green only for a PERMIT backed by a fresh observation, UNKNOWN never
  shown as safe, every colour with a text label; with several robots, each robot has its own verdict,
  colour and ID label), and `tests/view.test.js` tests them under Node
  against real server output. `app.js` does the fetching, clicking and wiring. `style.css` is the
  light-theme layout, built on CSS Grid and container queries.

The server also serves the codelab web pages and the Labs mode described in section 7.

### `zg-agent` on QNX

The QNX service in `targets/qnx/agent/src/main.cpp`. It links `zg-policy`, `zg-transport` and
`zg-evidence` and wraps them in QNX services:

```
           clients (MsgSend)                     cat /dev/zg/status
                 │                                       │
                 ▼                                       ▼
 ┌──────────────────────────────────┐    ┌──────────────────────────────┐
 │ IPC thread, SCHED_FIFO 50        │    │ status thread, priority 10   │
 │ fixed-priority channel           │    │ resource manager             │
 │ /dev/name/local/zg-agent         │    │ /dev/zg/status (read-only)   │
 │ decode → evaluate → reply        │    └──────────────────────────────┘
 │ watchdog pulse (500 ms timer)    │    ┌──────────────────────────────┐
 │ operator check (ConnectClientInfo)├──►│ logger thread, priority 8    │
 └──────────────────────────────────┘    │ evidence file + slog2         │
                                         └──────────────────────────────┘
```

- **The robot table** is the agent's per-robot state: `RobotSupervisor` in
  `libs/transport/include/zg/transport/robot_supervisor.hpp`, portable code that the host tests run
  too. It has 16 slots, one per robot ID. Each slot holds that robot's emergency latch, its permit
  sequence numbers, its watchdog clock and its counters. A robot gets a slot on its first valid
  proposal or on a health ping that names it. If the table is full, a new robot's proposal is
  INDETERMINATE, never PERMIT. A robot that is silent and not latched is forgotten after
  `--forget-after-ms`. A latched robot is never forgotten.
- **The IPC thread** runs at `SCHED_FIFO` priority 50 on a channel created with
  `_NTO_CHF_FIXED_PRIORITY`, so every decision runs at 50 whatever the client's priority. It
  decodes the message, builds the context with `zg-transport`, calls the policy and replies. It
  never writes to disk.
- **The watchdog** is a QNX timer that delivers a pulse to the same channel. If no request from a
  robot arrives for 500 ms, the agent latches the emergency stop for that robot. The other robots are
  not affected.
- **Operator resets** are checked against the kernel's view of the sender, using
  `ConnectClientInfo()`, before a latch is cleared. An emergency stop and a reset name the robots they
  apply to (`robots=a,b`) and change only those. An unknown or malformed ID refuses the whole message
  and changes nothing.
- **The site-wide STOP** is one flag held by `RobotSupervisor`, not a per-robot slot. `SITE_STOP_NOTIFY`,
  from any client, sets it. `SITE_CLEAR_NOTIFY` clears it and is checked exactly like a reset: the agent
  asks the kernel who sent it (`authorize_operator()`), records the attempt in the evidence log and
  answers `MsgError(EPERM)` to anyone outside the operator group. The flag covers robots that
  register after it was set, survives a robot being forgotten, and neither clears nor is cleared by
  any robot's latch. Every health reply carries it as `site_stop` and `/dev/zg/status` shows
  `site_stop=0|1 site_stops=N site_clears=N site_clears_refused=N`.
- **The logger thread** runs at priority 8. The IPC thread hands it records through an in-memory
  queue, and it writes them to the evidence file. Slow disk writes can't delay a decision.
- **The status thread** runs at priority 10 and serves `/dev/zg/status` as a resource manager.

The wire format is defined in `libs/transport/include/zg/transport/message.hpp`: a fixed-size,
little-endian frame of 4,120 bytes. It has an 8-byte header (magic `ZGIP`, version 3, kind, flags),
an 8-byte sequence number, a payload length, up to 4,096 bytes of payload and a CRC-32 over
everything before it. The message kinds are proposal, decision, health ping and pong, reset,
emergency stop, site-wide STOP (`0x07`) and site-wide clear (`0x08`). Ping, emergency stop and reset
carry a robot list in the payload (`robots=a,b`). The two site-wide messages have an empty payload and
are answered with a health pong. Version 1 and 2 frames are refused. Anything malformed is rejected with `INVALID_REQUEST`, and the agent keeps running.

### `zg-selftest` on QNX

The QNX client in `targets/qnx/client/src/main.cpp`. It finds the agent with `name_open()`, sends
real messages with `MsgSend()`, and checks 111 behaviours, from policy verdicts and hostile input to
the watchdog, operator authorization, serving priority and latency under CPU load. About forty of them
are about several robots: separate permit sequences, per-robot latches and watchdogs, the scope of an
emergency stop, the site-wide STOP and its operator-only clear, and what happens when the robot table is full.

### `zg-drive` on QNX

The client in `targets/qnx/drive` and `libs/drive` that plays a simulated mission through a running
agent. `DriveSession` is one robot: it proposes, sends the proposal with `MsgSend()` and moves only on a
PERMIT for that proposal. `MultiDriveSession` holds one `DriveSession` per robot, each with its own robot
ID, permit gate and sequence numbers. Key `x` sends the site-wide STOP and key `z` the operator clear;
`e` stops one robot, `x@robot` and `z@robot` are refused. It does not decide anything for the robots, and a reply that
names another robot or carries a refusal is never a PERMIT.

[↑ Back to the table of contents](#table-of-contents)

## 6. Builds and platforms

One CMake project builds everything. What gets built depends on the compiler.

| Build           | How                                                                          | What it produces                                                                               |
| --------------- | ---------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------- |
| Windows host    | `cmake --preset host-release` (MSYS2 GCC, Ninja)                             | The libraries, `zg-cli`, `zg-dashboard`, prototypes, host codelabs and all tests               |
| Linux host      | `tools/linux-check.sh` in WSL                                                | The same, plus runs under AddressSanitizer and UndefinedBehaviorSanitizer, and static analysis |
| QNX 8.0 x86_64  | `targets/qnx/toolchain-qnx8-x86_64.cmake` (`qcc`, `gcc_ntox86_64`)           | `zg-agent`, `zg-selftest`, `zg-cli`, the QNX codelabs, and the portable libraries              |
| QNX 8.0 aarch64 | `targets/qnx/toolchain-qnx8-aarch64.cmake` (`gcc_ntoaarch64le`)              | The same for 64-bit Arm. Compiled, not yet run.                                                |
| Momentics       | Momentics' own toolchain file, with the fixes at the top of `CMakeLists.txt` | The same as the QNX x86_64 build                                                               |

The top-level `CMakeLists.txt` decides what to add. A QNX compiler turns on
`ZURIGENMEDASSIST_QNX_TARGET` and adds `targets/qnx/agent` and `targets/qnx/client`. Asking for the
QNX targets without a QNX compiler is an error. When Momentics starts CMake without the SDP
environment, the same file finds the SDP, puts `qcc` on `PATH` and finds Ninja. On Windows it also
guards against other programs' DLLs shadowing the compiler's.

The QNX images are built with the SDP's `mkqnximage`:

- `targets/qnx/image/build-image.ps1` adds ZuriGen's programs and `zg-boot.sh` through buildfile
  snippets, and `targets/qnx/run-on-target.ps1` boots the image under QEMU, runs the suite on QNX and
  turns `ZG-BOOT RESULT: PASS` into an exit code.
- `targets/qnx/momentics/start-vm.ps1` builds a plain development image and boots it in WSL with
  `qconn` and SSH forwarded to `127.0.0.1`, for Momentics and for the codelabs.

[↑ Back to the table of contents](#table-of-contents)

## 7. The codelabs

The codelabs are part of the architecture, not an add-on: they build against the same libraries,
and they're graded by the same build.

- **The curriculum** is described in `codelabs/curriculum.json`: each lab's ID, title, level, where
  it runs and how it's checked.
- **Each lab** has a README, a `starter/` folder the learner edits, and a `solution/` folder. Each
  lab's checker prints `ZG-LABnn PASS` only when the code is right, so a fresh starter fails.
- **Grading** goes through `codelabs/assess.ps1`. Host labs run through CTest, and QNX labs run on
  the VM through `codelabs/run-qnx-lab.ps1`, which builds with the same CMake command Momentics
  uses. `codelabs/verify-curriculum.ps1` checks that every starter fails and every solution passes.
- **Momentics** gets shared run configurations (`.launch` files) inside the project, checked by
  `codelabs/momentics/check-launch.ps1`.
- **The web pages** are generated from the READMEs by `tools/codelabs_site.py` into
  `codelabs/site/`. The dashboard serves them at `/codelabs/`, and its Labs mode shows a lab's steps
  beside the map, with a checklist that ticks itself off from the running session.

[↑ Back to the table of contents](#table-of-contents)

## 8. Testing

| Layer                                                            | How it's tested                                                                                                  |
| ---------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------- |
| Domain, geometry, policy, evidence, transport, simulator, vision | GoogleTest suites in each library's `tests/` folder, run by CTest                                                |
| Dashboard server                                                 | GoogleTest (`zg-dashboard-tests`) and a real-socket self-test with security checks (`zg-dashboard --self-test`)  |
| Dashboard display rules                                          | `apps/zg-dashboard/tests/view.test.js` under Node, against state produced by the real server                     |
| Memory and undefined behaviour                                   | The whole suite under AddressSanitizer and UndefinedBehaviorSanitizer on Linux (`tools/linux-check.sh sanitize`) |
| Static analysis                                                  | cppcheck and clang-tidy (`tools/linux-check.sh analyze`)                                                         |
| QNX behaviour                                                    | `zg-selftest`, 111 checks on QNX 8.0, run by `targets/qnx/run-on-target.ps1`                                      |
| Codelabs                                                         | `codelabs/assess.ps1` and `codelabs/verify-curriculum.ps1`                                                       |
| Documentation                                                    | `python tools/docs_nav.py --check` checks every link and anchor                                                  |

The split in section 1 is what makes this work. Because the policy is pure and portable, the host
tests are tests of the code that runs on QNX, and the on-target suite confirms the QNX build
behaves the same.

[↑ Back to the table of contents](#table-of-contents)

## 9. Where to make common changes

| To change…                                           | Edit                                                                                                                                   | Then                                                                                                                                                                        |
| ---------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| A safety rule                                        | `libs/policy/src/evaluator.cpp`                                                                                                        | Add a policy test. If it needs a new reason code, add it at the end of the enum in `libs/domain` so recorded evidence stays readable, and add its explanation to `view.js`. |
| A limit (speed, radius, observation age, confidence) | `libs/simulator/include/zg/simulator/demo_setup.hpp` for host programs, `libs/policy/include/zg/policy/demo_policy.hpp` for `zg-agent` | Expect tests that check today's values to fail, and update them.                                                                                                            |
| The map                                              | `HospitalMap::create_demo_map()` in `libs/simulator/src/hospital_map.cpp`                                                              | Rebuild the dashboard and check the presets.                                                                                                                                |
| A dashboard preset                                   | `scenario_presets()` in `apps/zg-dashboard/src/dashboard_app.cpp`                                                                      | Add its expected verdict to the preset test.                                                                                                                                |
| The wire format                                      | `libs/transport/include/zg/transport/message.hpp`                                                                                      | Bump `kProtocolVersion`, and update `zg-agent`, `zg-selftest` and `zg-drive` together.                                                                                                |
| The QNX service                                      | `targets/qnx/agent/src/main.cpp`                                                                                                       | Run `pwsh targets/qnx/run-on-target.ps1`.                                                                                                                                   |
| A codelab                                            | its README and `starter/` and `solution/` folders                                                                                      | Run `pwsh codelabs/verify-curriculum.ps1` and `python tools/codelabs_site.py`.                                                                                              |

The capstone codelab, `codelabs/12-capstone`, walks through one of these changes end to end: adding
a new safety rule from the domain types through to the dashboard, with tests at every layer.

[↑ Back to the table of contents](#table-of-contents)
