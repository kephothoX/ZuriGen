# ZuriGen, explained

<!-- nav:start -->
<sub>[Overview](README.md) · **What is ZuriGen?** · [Quick start](QUICK_START.md) · [Architecture](ARCHITECTURE.md) · [Simulation](SIMULATION.md) · [Momentics IDE](MOMENTICSIDE.md) · [Codelabs](CODELABS.md) · [Run on QEMU](HOW_TO_RUN_ON_QEMU.md)</sub>
<!-- nav:end -->

<!-- toc:start -->

## Table of contents

- [1. The idea in one paragraph](#1-the-idea-in-one-paragraph)
- [2. Why a supervisor and not "just more code in the robot"](#2-why-a-supervisor-and-not-just-more-code-in-the-robot)
- [3. What a single decision looks like](#3-what-a-single-decision-looks-like)
- [4. The pieces](#4-the-pieces)
  - [Core libraries](#core-libraries)
  - [Programs](#programs)
- [5. Why QNX, and what ZuriGen does with it](#5-why-qnx-and-what-zurigen-does-with-it)
  - [What zg-agent does](#what-zg-agent-does)
  - [How fast it is](#how-fast-it-is)
- [6. How you can use it](#6-how-you-can-use-it)
  - [Explore the idea](#explore-the-idea)
  - [Script experiments](#script-experiments)
  - [Study the QNX side](#study-the-qnx-side)
  - [Learn with the labs](#learn-with-the-labs)
- [7. How it was made](#7-how-it-was-made)
  - [A small core, thin edges](#a-small-core-thin-edges)
  - [Fail closed everywhere](#fail-closed-everywhere)
  - [Simulated, but honest](#simulated-but-honest)
  - [Perception is data, never a command](#perception-is-data-never-a-command)
  - [Tested from several angles](#tested-from-several-angles)
- [8. Security and safety boundaries](#8-security-and-safety-boundaries)
  - [What it protects against](#what-it-protects-against)
  - [What it doesn't claim](#what-it-doesnt-claim)
  - [Known limits](#known-limits)
- [9. Words you'll meet](#9-words-youll-meet)

---

<!-- toc:end -->

This document is for anyone who wants to understand what ZuriGen is before touching the code:
what it does, why it's built the way it is, how to use it, and where its limits are. If you'd
rather start building straight away, go to the [Quick start](QUICK_START.md) and come back later.

> **ZuriGen only ever drives a simulated robot.** It contains no motor drivers, no hardware adapters
> and no network connection to anything in a hospital. It isn't a medical device and has no safety
> certification. Treat it as a working model of an idea, not as equipment.

## 1. The idea in one paragraph

Picture a small robot that carries supplies through a hospital, from a dispatch room to a ward's
delivery station. Something has to decide, many times a second, whether it's safe to drive the next
half metre. A person may have stepped into the corridor. The camera feed may have frozen. The
route may cut through an area the robot is not allowed to enter. Someone may have pressed the
emergency stop. ZuriGen is that **safety supervisor**. It doesn't plan routes or steer. It looks at each
small movement the robot proposes and answers _yes_, _no_, _stop_, or _I can't tell_. It explains
every answer in plain language and keeps a tamper-evident record of what it decided and why.

[↑ Back to the table of contents](#table-of-contents)

## 2. Why a supervisor and not "just more code in the robot"

In safety engineering it's common to separate the part that _wants_ to move (navigation, planning,
perception) from a smaller part that _permits_ movement. The permitting part is kept small and
predictable, so it can be read, tested and reasoned about in full. ZuriGen is that permitting part,
and four rules shape all of it:

1. **Nothing moves without a permit.** The simulated robot has exactly one way to move: present a
   permit that the supervisor issued for that exact action. There's no back door, not even for the UI.
2. **Unknown is not safe.** If the camera data is missing, too old, too blurry, or describes something
   that can't be placed on the map, the answer is "I can't tell", which means no movement.
   ZuriGen never concludes that a corridor is clear because it saw nothing.
3. **The same question always gets the same answer.** The decision logic is a pure function. It never
   reads a clock, a file or a sensor itself; everything it uses is handed to it. That is what lets us
   test it exhaustively, replay any past decision exactly, and run the identical code on a PC and on
   QNX.
4. **Every decision leaves evidence.** Each verdict is written to an append-only log in which every
   record contains a cryptographic hash of the record before it. If someone edits, deletes or
   reorders history, the log no longer verifies.

[↑ Back to the table of contents](#table-of-contents)

## 3. What a single decision looks like

Every 100 ms the simulated robot proposes "move 0.5 m from here towards the destination at 0.4 m/s".
The supervisor checks the proposal against the robot's state, its mission, the latest observation
and the map, in a fixed order. The first rule that fails decides the answer:

| #   | Check                                                                                                                     | If it fails                                                                           |
| --- | ------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------- |
| 1   | Is the request well formed, current, and not a replay of an earlier one?                                                  | REJECT                                                                                |
| 2   | Is the robot healthy and does it know where it is?                                                                        | REJECT                                                                                |
| 3   | Is this robot's emergency stop latched, or is the site-wide STOP set?                                                     | STOP                                                                                  |
| 4   | Is there an active mission with a destination?                                                                            | REJECT                                                                                |
| 5   | Is there a fresh (≤ 250 ms), confident (≥ 0.65), healthy observation, and can every detected object be placed on the map? | I CAN'T TELL (INDETERMINATE)                                                          |
| 6   | Does the move stay inside the mapped area?                                                                                | REJECT                                                                                |
| 7   | Does it avoid restricted zones the mission isn't allowed into? Touching a zone's edge counts.                             | REJECT                                                                                |
| 8   | Is every person or obstacle at least 1.2 m from the path?                                                                 | STOP                                                                                  |
| 9   | Is the speed at or below 0.6 m/s?                                                                                         | REJECT                                                                                |
| ✔   | All passed                                                                                                                | PERMIT, with a permit bound to this action, robot, sequence number and policy version |

Each answer carries a **reason code** that never changes spelling, such as
`PERSON_IN_PROTECTIVE_ENVELOPE`, `OBSERVATION_STALE` or `RESTRICTED_ZONE_INTERSECTION`, plus a sentence
explaining it. Reports, tests and the dashboard all rely on these codes.

One detail surprises people: the robot moves only on the step _after_ a PERMIT. The first PERMIT
issues and stores a permit. On the next step the same action is proposed again, the stored permit
matches, and only then does the robot move. If anything changes in between, the permit is withdrawn.
So you'll see PERMIT steps where the robot stays put. That's the gate working as intended.

[↑ Back to the table of contents](#table-of-contents)

## 4. The pieces

ZuriGen is a set of C++20 libraries with a few programs built on top of them.

### Core libraries

These run unchanged everywhere, and have no QNX or UI code in them:

- `domain`: the vocabulary: robot state, mission, observation, proposed action, decision, permit.
- `geometry`: points, segments and polygons, and the distance and intersection tests behind rules 6–8.
- `policy`: the decision logic described above.
- `simulator`: a deterministic hospital world: a 20 × 15 m map with a public corridor, a restricted
  clinical area and a storage area, a robot, and people and obstacles you can place.
- `evidence`: the hash-chained log, its verifier, and the replay comparison.
- `transport`: the fixed-size, checksummed message format used to talk to the QNX service, plus the
  rule that decides who counts as an operator.
- `vision`: turns camera detections into observations the policy can use. The calibration and the
  safety rules are plain C++. Reading video and finding objects happen outside ZuriGen; lab 04 uses hand-written detections.
- `reporting`: Markdown, HTML and JSON reports built from an evidence log.

### Programs

- `zg-dashboard`: a web interface that runs on your own machine. You pick a scenario, step or run
  the robot, drop people or obstacles on the map with a click, press the emergency stop, scrub back
  through time, check the evidence and export a report.
- `zg-cli`: the same ideas on the command line, for scripting: run a scenario, verify its evidence,
  replay it, and write a report.
- `zg-agent`: the supervisor as a native **QNX 8.0** service (see the next section).
- `zg-selftest`: runs on QNX next to the agent and proves its behaviour: decisions, malformed input,
  the watchdog, operator permissions and response times.

[↑ Back to the table of contents](#table-of-contents)

## 5. Why QNX, and what ZuriGen does with it

QNX is a real-time operating system built around a microkernel. Drivers, file systems and services
are ordinary processes that talk by passing messages through the kernel. That suits a safety
supervisor for three reasons: the supervisor is isolated from everything else, its timing is
predictable, and message passing is synchronous and bounded. A request either gets an answer or an
error; it never sits in a queue that grows.

### What zg-agent does

On QNX, `zg-agent` does the following:

- **Waits for questions** through native message passing. Clients find it by name
  (`/dev/name/local/zg-agent`), send a fixed-size, checksummed request, and stay blocked until it answers.
  Every malformed, truncated, oversized or unknown message gets a cautious INDETERMINATE answer, and
  the agent keeps running.
- **Keeps separate state for each robot.** Every request names a robot ID. The agent keeps one record
  per ID: its emergency latch, its permit sequence numbers, its watchdog clock and its counters.
  Sixteen robots fit in the table. A robot is registered by its first valid proposal, or by a health
  ping that names it. A robot that stays silent and is not latched is forgotten after a while (60 s
  by default); a latched robot is never forgotten. If the table is full, a new robot gets
  INDETERMINATE, never PERMIT. The agent only judges each robot's own proposals. It never instructs a
  robot, and it doesn't coordinate robots with each other.
- **Guards against a silent controller.** A kernel timer sends the agent a pulse ten times a second.
  If a robot's controller hasn't spoken for 500 ms, the agent latches the emergency stop for that
  robot, and only that robot.
- **Separates fast work from slow work.** Decisions are made on one thread, writing evidence to disk
  happens on a low-priority thread, and status reporting on another. A slow disk can't delay a decision.
  Decisions always run at the agent's own real-time priority (50 by default). Normally a QNX server
  takes on the priority of whichever client it is serving. That's called priority inheritance, and it
  would let a low-priority client's safety decision be held up behind other work. So the agent
  creates its channel as _fixed-priority_. The self-test proves it: a client at priority 10 and one
  at 45 are both served at 50.
- **Reports itself as a file.** `cat /dev/zg/status` shows request counts, response-time
  percentiles, deadline misses, watchdog trips and refused resets, plus one line for each robot. The status file is read-only, even for root.
- **Lets only operators clear an emergency stop.** Anyone may _assert_ an emergency stop, because stopping is
  always safe. An emergency stop or a reset names the robots it applies to ("robots=robot-02") and
  changes only those. An unknown or malformed robot ID is refused as a whole message and nothing
  changes. Clearing a latch is an operator action. The agent asks the kernel who sent the request, and
  accepts it only from processes in the configured operator group (`--operator-gid`). With no group
  configured, every reset is refused. Root gets no special treatment.
- **Has a site-wide STOP as well.** A separate message (`SITE_STOP_NOTIFY`) names no robot and stops
  all of them. While it is set, every decision for every robot is STOP_REQUESTED with the reason
  `SITE_STOP_ACTIVE`, including robots that register after it was set. Anyone may assert it. Clearing
  it (`SITE_CLEAR_NOTIFY`) is an operator action checked the same way as a reset, and anyone else
  gets `EPERM`. The site-wide STOP and the per-robot latches are independent: clearing the site-wide
  STOP does not release a robot's own emergency latch, and resetting a robot does not clear the
  site-wide STOP. The agent reports it as `site_stop=1` in `/dev/zg/status`.
- **Logs** to the QNX system log (`slog2info`) and to its own evidence file.

### How fast it is

Measured on QNX 8.0 running in QEMU with hardware virtualisation, over 2,000 requests, a full decision
round trip took about 70 µs typically and about 300 µs at the 99th percentile. That held with four
background threads loading both CPUs. These are figures from a virtual machine and vary from run to
run; a busy host can make them ten times worse. They show the design behaves, but they aren't a
real-time guarantee. That needs real hardware. The code also builds for 64-bit ARM, the
Raspberry Pi 5, but hasn't been run on one yet.

[↑ Back to the table of contents](#table-of-contents)

## 6. How you can use it

### Explore the idea

Open the dashboard. Load "Person in path", press Run, and watch the verdict
change to STOP as the robot gets close. Then click back through the timeline to the step where it
changed, and read the explanation in the inspector. [Quick start, part 3](QUICK_START.md#3-take-a-first-look-the-dashboard)
gives a guided tour.

### Script experiments

Write a few lines of C++ against the simulator. The `prototypes/` folder
has a ready example: drive, drop a person in the way, press the emergency stop, and print each verdict.
[Quick start, part 5](QUICK_START.md#5-prototype-your-own-experiments) shows how to build and extend it.

### Study the QNX side

Run the one-command target check. It builds everything for QNX,
creates a bootable disk image, starts it in a virtual machine and runs the self-test.
You can also boot the image and use its shell yourself.
[Quick start, part 6](QUICK_START.md#6-run-it-on-qnx) has the commands.

### Learn with the labs

Work through the labs in `codelabs/`. There are thirteen, numbered 00 to 12, from setting up the tools to a
capstone where you add a safety rule through the whole system. Each lab has a starter program with TODOs
that fails its check until you finish it, and a complete solution to compare with. [CODELABS.md](CODELABS.md)
lists every lab by level and explains the three ways to follow one (Markdown, web pages, the dashboard's Labs mode).

| Lab | Level        | You'll learn                                                          | Runs on               |
| --- | ------------ | --------------------------------------------------------------------- | --------------------- |
| 00  | newbie       | setting up and checking the tools                                     | Windows               |
| 01  | beginner     | QNX message passing: a tiny service that refuses bad requests         | QNX (virtual machine) |
| 02  | beginner     | a QNX resource manager: publishing read-only status as a file         | QNX (virtual machine) |
| 03  | beginner     | the policy: every rule firing, rule order, determinism                | your PC               |
| 04  | intermediate | turning detections into trustworthy observations                      | your PC               |
| 05  | intermediate | fault injection and fail-closed behaviour                             | your PC               |
| 06  | intermediate | the evidence hash chain: what tampering it catches, and what it can't | your PC               |
| 07  | intermediate | fixed-priority channels: serving at the server's priority             | QNX (virtual machine) |
| 08  | intermediate | timers, pulses and a software watchdog                                | QNX (virtual machine) |
| 09  | advanced     | client identity and operator authorization                            | QNX (virtual machine) |
| 10  | advanced     | slog2 logging and kernel tracing                                      | QNX (virtual machine) |
| 11  | advanced     | latency and deadlines under CPU load                                  | QNX (virtual machine) |
| 12  | capstone     | adding a safety rule end to end                                       | your PC               |

`pwsh codelabs/assess.ps1` grades your starter code; add `-Solutions` for the shipped solutions and `-RunTarget`
to include the QNX labs on a running VM. Where to start is in
[Quick start, part 8](QUICK_START.md#8-learn-it-properly-the-labs).

[↑ Back to the table of contents](#table-of-contents)

## 7. How it was made

ZuriGen is written in C++20 and built with CMake. The design follows a few deliberate choices.

### A small core, thin edges

Everything that matters for safety lives in the portable libraries and
is tested on an ordinary PC. QNX-specific code sits in two small programs (`zg-agent`,
`zg-selftest`). The policy that runs on QNX is the policy the PC tests exercise.

### Fail closed everywhere

Defaults lean towards stopping. A decision that was never filled in reads as
"I can't tell". An unclassified object counts as a person. A camera frame of the wrong size,
an object outside the calibrated view, or a message with a bad checksum all lead away from movement.

### Simulated, but honest

The simulator advances in fixed 100 ms steps with no randomness. Every
scenario plays out the same way every time, which makes replay meaningful.

### Perception is data, never a command

The camera adapter can't move the robot. The build fails if
anyone links it to the simulator or the policy. Its observations go through the same checks as
everything else. The supplied calibration is for a synthetic camera and is documented
pixel to metre; tests check it. It demonstrates the plumbing and makes no claim to recognise real people.

### Tested from several angles

410 automated tests on Windows cover the core,
the dashboard (including its web page's display rules, tested with Node.js), the command line and
the labs. The Linux suite also runs under AddressSanitizer and UndefinedBehaviorSanitizer to catch memory
and arithmetic errors (last run before several-robot support was added). Static analysers (cppcheck and clang-tidy) were run, and their real findings
fixed. On QNX the self-test runs 111 checks in the virtual machine. The dashboard was also checked by
taking screenshots in a headless browser. That caught two problems the automated tests had missed.

[↑ Back to the table of contents](#table-of-contents)

## 8. Security and safety boundaries

### What it protects against

Within its simulation, ZuriGen protects against:

- malformed or hostile messages to the QNX service, which are size-checked, checksummed and strictly
  parsed, and never crash it;
- stale or replayed requests: actions expire, and sequence numbers must increase;
- an unreliable camera: missing, late, blocked or unplaceable data never means "clear";
- a controller that goes quiet: the watchdog latches the stop for that robot;
- unauthorised clearing of an emergency stop or of the site-wide STOP on QNX: operators only,
  identified by the kernel;
- edited evidence: the hash chain exposes modified, deleted, reordered or truncated records;
- the dashboard being reached from elsewhere: it listens only on your own machine, rejects requests
  addressed to any other host name or arriving from other web pages, limits request sizes, and can't
  read files.

### What it doesn't claim

ZuriGen doesn't claim:

- that the software is free of defects, or that the robot would avoid every collision;
- any stopping distance, collision-avoidance or human-detection performance;
- any medical, functional-safety or hospital approval;
- real-time guarantees: timings come from a virtual machine.

### Known limits

Some limits are known and deliberate:

- The evidence log is _tamper-evident_, not tamper-proof. Someone who can rewrite the whole file can
  recompute every hash. Quietly removing the newest records also goes unnoticed unless the latest hash
  is stored somewhere else.
- The dashboard has no login. It relies on accepting connections only from your own machine.
- Any local program may send movement proposals to the QNX service, and any local program may assert
  an emergency stop or the site-wide STOP. Only _resetting_ an emergency stop and _clearing_ the
  site-wide STOP are restricted to operators.
- The QNX service uses a built-in copy of the demo policy and doesn't load policy files.
- Several robots are supervised, not coordinated. The supervisor judges each robot's own proposals and
  treats every other robot as an obstacle. It does not give anyone right of way or reroute anyone, so
  two robots heading for each other both stop. Coordination would belong in a separate component.
- The agent has room for 16 robots. A 17th gets INDETERMINATE until a silent robot is forgotten.

[↑ Back to the table of contents](#table-of-contents)

## 9. Words you'll meet

| Term                    | Meaning                                                                                                                                                  |
| ----------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------- |
| **Proposal**            | "May I move from A to B at this speed?", one 0.5 m segment at a time                                                                                     |
| **Permit**              | The supervisor's signed-off "yes" for one exact proposal; the only way the robot moves                                                                   |
| **Verdict**             | PERMIT, REJECT, STOP_REQUESTED or INDETERMINATE ("I can't tell")                                                                                         |
| **Reason code**         | The stable name of the rule that decided, e.g. `OBSERVATION_STALE`                                                                                       |
| **Protective envelope** | Everything within 1.2 m of the proposed segment; no person or obstacle may be inside it                                                                  |
| **Observation**         | What the sensors reported: when, how confident, and which objects where                                                                                  |
| **Emergency latch**     | Once set for a robot, every proposal from that robot gets STOP until an operator clears it; it never times out. Other robots are not affected            |
| **Site-wide STOP**      | One message that names no robot and stops every robot, reason `SITE_STOP_ACTIVE`. Only an operator clears it. It is independent of the emergency latches |
| **Robot ID**            | The name a request carries (for example `robot-02`). The agent keeps separate state for each one                                                         |
| **Evidence chain**      | The append-only, hash-linked log of everything that happened                                                                                             |
| **Replay**              | Re-running a recorded session and checking that every decision comes out the same                                                                        |

[↑ Back to the table of contents](#table-of-contents)
