# ZuriGen MedAssist

<!-- nav:start -->
<sub>**Overview** · [What is ZuriGen?](ZURIGEN.md) · [Quick start](QUICK_START.md) · [Architecture](ARCHITECTURE.md) · [Simulation](SIMULATION.md) · [Momentics IDE](MOMENTICSIDE.md) · [Codelabs](CODELABS.md) · [Run on QEMU](HOW_TO_RUN_ON_QEMU.md)</sub>
<!-- nav:end -->

<!-- toc:start -->

## Table of contents

  - [Watch the demo](#watch-the-demo)
- [1. What you need](#1-what-you-need)
- [2. Build it in four commands](#2-build-it-in-four-commands)
- [3. What's in the box](#3-whats-in-the-box)
- [4. Project layout](#4-project-layout)
- [5. Build options](#5-build-options)
- [6. How well it's tested](#6-how-well-its-tested)
- [7. Limits worth knowing](#7-limits-worth-knowing)
- [8. License](#8-license)

---

<!-- toc:end -->

**A safety supervisor for a simulated hospital delivery robot, running natively on QNX 8.0.**

> **Simulation only.** ZuriGen never controls real hardware. It isn't a medical device and holds no
> safety certification.

### Watch the demo

[![ZuriGen demo: five robots, three obstructed, a per-robot E-stop and a site-wide STOP](https://img.youtube.com/vi/heNbplD4mFE/maxresdefault.jpg)](https://youtu.be/heNbplD4mFE)

A three-minute tour of the dashboard: three of five robots stop for a person and an obstacle while the
other two keep moving, one robot's emergency stop, a site-wide STOP and its operator clear, replay, and
evidence verification. [Watch it on YouTube](https://youtu.be/heNbplD4mFE).

ZuriGen sits between a robot's planner and its wheels. Ten times a second the robot proposes a small
move, "half a metre along the corridor at 0.4 m/s", and ZuriGen decides whether that move is safe.
It answers with one of four verdicts: **PERMIT**, **REJECT**, **STOP**, or **INDETERMINATE** ("I can't
tell"). Each answer comes with a short explanation, and each one is written to a hash-chained evidence
log that you can verify and replay later.

What makes it worth a look:

- **It refuses to guess.** A missing, stale, blurry or unplaceable sensor reading never counts as a
  clear corridor. When in doubt, the robot stays put.
- **There is exactly one way to move.** The simulated robot moves only with a permit issued for that exact
  action, and the permit is withdrawn the moment anything changes.
- **Every answer is reproducible.** The decision logic is a pure function, so any session can be replayed
  step by step and checked for identical results.
- **It supervises several robots at once.** The agent keeps separate state for each robot ID: its own
  emergency latch, permit sequence and watchdog. Each robot is judged only on its own proposals. The
  supervisor never tells a robot where to go, and it does not make robots share space or give way.
- **It runs as a real QNX service.** It uses native message passing, a watchdog that latches the stop
  for a robot that goes quiet, a read-only status file under `/dev/zg/status`, and an emergency stop
  that only an authorised operator can clear. An emergency stop names the robots it applies to and
  affects only those.
- **It has two kinds of stop.** The per-robot emergency stop halts only the robots that are named, and
  an operator resets each one separately. The site-wide STOP names no robot and halts every robot,
  including robots that register later. Anyone can assert it. Only an operator can clear it, and
  clearing it does not release a robot's own emergency latch.
- **You can watch it think.** A local web dashboard shows the map, the robot, the protective envelope
  around its next move, and the reasoning behind every verdict.

For the full story of what ZuriGen is, how it works and why it's built this way, read
**[ZURIGEN.md](ZURIGEN.md)**. To build it and start experimenting, follow **[QUICK_START.md](QUICK_START.md)**.

## 1. What you need

|                                                                            | Needed for                                      | Notes                                |
| -------------------------------------------------------------------------- | ----------------------------------------------- | ------------------------------------ |
| Windows 11 with [MSYS2](https://www.msys2.org/) (UCRT64 GCC, CMake, Ninja) | building and running everything on your PC      | GCC 13 or newer, CMake 3.25 or newer |
| QNX SDP 8.0                                                                | building for QNX                                | free for non-commercial use          |
| WSL2 with Ubuntu and QEMU                                                  | running the QNX build in a virtual machine      | KVM makes it fast                    |
| Node.js                                                                    | _optional:_ the dashboard's browser-logic tests |                                      |

ZuriGen also builds and tests on Linux with GCC 13 and CMake; see `tools/linux-check.sh`.

[↑ Back to the table of contents](#table-of-contents)

## 2. Build it in four commands

```powershell
cmake --preset host-release
cmake --build --preset host-release
ctest --test-dir build/host-release
.\build\host-release\apps\zg-dashboard\zg-dashboard.exe     # then open http://127.0.0.1:8765/
```

The test run should end with `100% tests passed`. The [Quick start](QUICK_START.md#2-build-and-test)
walks through each step, covers [building for QNX](QUICK_START.md#6-run-it-on-qnx), and shows how to
[start your own prototype](QUICK_START.md#5-prototype-your-own-experiments). To run ZuriGen on a QNX guest under QEMU and drive the simulated robot with `zg-drive`, follow [HOW_TO_RUN_ON_QEMU.md](HOW_TO_RUN_ON_QEMU.md).

[↑ Back to the table of contents](#table-of-contents)

## 3. What's in the box

| Program                      | What it's for                                                                                                                             |
| ---------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------- |
| `zg-dashboard`               | Interactive web UI on your machine: scenarios (one robot or several), map, fault injection, decision inspector, timeline, replay, reports |
| `zg-cli`                     | Command line: run a scenario, verify and replay its evidence, write Markdown/HTML/JSON reports                                            |
| `zg-agent`                   | The supervisor as a native QNX 8.0 service, with separate state for each robot                                                            |
| `zg-selftest`                | On-target acceptance test and latency benchmark for `zg-agent`                                                                            |
| `zg-drive`                   | Drives simulated robots (one or several) through a running `zg-agent` on QNX; moves a robot only on its own PERMIT                        |
| `prototypes/first_prototype` | A short, commented example to copy for your own experiments                                                                               |
| `codelabs/`                  | Thirteen hands-on labs (00-12) with starter and solution code, seven of them on QNX                                                       |

[↑ Back to the table of contents](#table-of-contents)

## 4. Project layout

```
ZuriGen/
├── libs/                    portable C++20 libraries (no QNX or UI code inside)
│   ├── domain/              robot state, missions, observations, proposals, decisions, permits
│   ├── geometry/            points, segments, polygons, distance and intersection tests
│   ├── policy/              the decision rules
│   ├── simulator/           deterministic hospital map, robot, people and obstacles
│   ├── evidence/            hash-chained log, verifier, replay comparison
│   ├── transport/           checksummed message format and operator authorization
│   ├── vision/              camera-to-observation adapter (calibration, observation builder)
│   └── reporting/           Markdown / HTML / JSON reports
├── apps/
│   ├── zg-cli/              command-line tool
│   ├── zg-dashboard/        local web dashboard (C++ server + web/ assets)
├── targets/qnx/
│   ├── agent/               zg-agent, the QNX service
│   ├── client/              zg-selftest, the on-target test
│   ├── image/               scripts that build and boot the QNX disk image
│   ├── run-on-target.ps1    one command: build for QNX, boot, test
│   └── toolchain-qnx8-*.cmake  cross-compilation for x86_64 and AArch64
├── codelabs/                labs 00–12 (starter/solution), web pages, grading script
├── prototypes/              your experiments: every .cpp here becomes a program
├── config/                  demo map, policy and scenario files; vision calibration
├── demo/                    script, narration and helpers for recording a demo video
├── evidence/qnx-run/        console log and results from the latest QNX run
└── tools/linux-check.sh     Linux build, sanitizers and static analysis
```

[↑ Back to the table of contents](#table-of-contents)

## 5. Build options

| CMake option                      | Default                         | Effect                                                         |
| --------------------------------- | ------------------------------- | -------------------------------------------------------------- |
| `ZURIGENMEDASSIST_BUILD_TESTS`    | ON on PCs, OFF for QNX          | build the test suites (GoogleTest is downloaded automatically) |
| `ZURIGENMEDASSIST_BUILD_UI`       | ON on PCs, OFF for QNX          | build `zg-dashboard`                                           |
| `ZURIGENMEDASSIST_QNX_TARGET`     | ON when a QNX toolchain is used | build `zg-agent`, `zg-selftest` and the QNX labs               |
| `ZURIGENMEDASSIST_BUILD_CODELABS` | ON                              | build the lab programs                                         |
| `ZURIGENMEDASSIST_CXX17`          | OFF                             | fall back to C++17                                             |

[↑ Back to the table of contents](#table-of-contents)

## 6. How well it's tested

At the time of writing:

- **Windows:** 410 automated tests pass.
- **Linux:** the suite passed earlier (before several-robot support was added), and also under
  AddressSanitizer and UndefinedBehaviorSanitizer. It has not been re-run on Linux since.
- **QNX 8.0 in QEMU:** the on-target self-test passes 111 checks. They cover decisions, a dozen kinds of
  malformed message, the watchdog, operator-only reset, the site-wide STOP and its operator-only clear, fixed-priority decisions, response times and
  several robots on one agent (separate latches, sequences and watchdogs, and a full robot table). The typical round trip is
  about 70 µs, and the 99th percentile about 300 µs. These are virtual-machine figures, not hardware
  guarantees. The latest recorded run was on a busy host and was slower (99th percentile about 12 ms).

The raw console output of the last QNX run is in `evidence/qnx-run/console.log`, with a summary
alongside it.

[↑ Back to the table of contents](#table-of-contents)

## 7. Limits worth knowing

ZuriGen models an idea faithfully, but it is a model. There is no camera input: people and obstacles
come from the simulator, or as detections passed in through the perception adapter. The evidence log is tamper-evident but not tamper-proof. The dashboard has no login, which is
why it accepts connections only from your own machine. The QNX service has run in a virtual machine
but not yet on physical hardware. It supervises several robots but does not coordinate them: two robots
that meet head-on each see the other as an obstacle and both stop. [ZURIGEN.md, section 8](ZURIGEN.md#8-security-and-safety-boundaries) covers all of this in more detail.

[↑ Back to the table of contents](#table-of-contents)

## 8. License

Copyright 2026 Kephotho Solutions.

ZuriGen is licensed under the [Apache License, Version 2.0](LICENSE). You may use, copy, modify and
distribute it, including commercially, provided you keep the copyright and license notices (see
[NOTICE](NOTICE)) and mark any files you change. The license also grants a patent license from
contributors, and comes with no warranty.

The QNX SDP, QNX Momentics IDE and other QNX products are not part of this repository and are covered
by their own licenses from QNX. GoogleTest, downloaded at build time, is under the BSD 3-Clause license.

[↑ Back to the table of contents](#table-of-contents)
