# Simulating ZuriGen

<!-- nav:start -->
<sub>[Overview](README.md) · [What is ZuriGen?](ZURIGEN.md) · [Quick start](QUICK_START.md) · [Architecture](ARCHITECTURE.md) · **Simulation** · [Momentics IDE](MOMENTICSIDE.md) · [Codelabs](CODELABS.md) · [Run on QEMU](HOW_TO_RUN_ON_QEMU.md)</sub>
<!-- nav:end -->

<!-- toc:start -->

## Table of contents

- [1. What is simulated, and what is real](#1-what-is-simulated-and-what-is-real)
- [2. The hospital map](#2-the-hospital-map)
- [3. Watch the robot in the dashboard](#3-watch-the-robot-in-the-dashboard)
  - [Start it](#start-it)
  - [Find your way around the screen](#find-your-way-around-the-screen)
  - [Your first run](#your-first-run)
  - [The built-in scenarios](#the-built-in-scenarios)
  - [The several-robot scenarios](#the-several-robot-scenarios)
  - [The site-wide STOP](#the-site-wide-stop)
  - [Run controls](#run-controls)
- [4. Make things go wrong on purpose](#4-make-things-go-wrong-on-purpose)
  - [Place people and obstacles](#place-people-and-obstacles)
  - [Trigger faults](#trigger-faults)
  - [Go back in time](#go-back-in-time)
- [5. Check and export the evidence](#5-check-and-export-the-evidence)
- [6. Run scenarios from the command line](#6-run-scenarios-from-the-command-line)
  - [On QNX](#on-qnx)
- [7. Write your own scenario in C++](#7-write-your-own-scenario-in-c)
  - [Start from the example](#start-from-the-example)
  - [Make your own](#make-your-own)
  - [Ideas to try](#ideas-to-try)
- [8. Change the rules](#8-change-the-rules)
- [9. Drive it from detections instead](#9-drive-it-from-detections-instead)
- [10. When something looks wrong](#10-when-something-looks-wrong)

---

<!-- toc:end -->

ZuriGen is a safety supervisor for a hospital delivery robot. Its job is to look at every movement
the robot proposes and decide whether that movement is allowed. This guide is about the world that
supervisor is tested in: a simulated hospital, a simulated robot, and simulated people, carts,
camera faults and emergencies. It explains what is simulated and what is real, how to watch the
robot at work in the dashboard, and the three ways to build your own situations, from clicking on a
map to writing a few lines of C++.

If you're new to ZuriGen, [ZURIGEN.md](ZURIGEN.md) explains what it decides and why, and
[QUICK_START.md](QUICK_START.md) gets it built. Everything below assumes the Windows build from
QUICK_START section 2 is done, so `build\host-release` exists.

## 1. What is simulated, and what is real

ZuriGen never drives a physical robot. No part of it sends commands to motors or talks to robot
hardware, and every program says so when it starts: the dashboard shows a striped
**SIMULATION — NO PHYSICAL ROBOT CONTROL** band at the top of every page, and the command-line
tools print `SIMULATION ONLY`. That's a deliberate boundary. Connecting a supervisor like this to a
real machine needs a hardware adapter and a safety review, and neither exists yet.

What's simulated:

| Simulated              | How                                                                                                                                                                           |
| ---------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| **The hospital**       | A 20 × 15 m floor plan with a storage area, a public corridor and a restricted clinical area, plus named points such as the dispatch desk and the delivery station.           |
| **The robot**          | Position, heading, speed, mode, and whether it knows where it is. It moves in 0.5 m segments, one 100 ms step at a time, and only when it holds a permit for that exact move. Some presets have two robots, each with its own state. |
| **Its missions**       | Where it starts, where it's going, and which zones it's allowed to enter.                                                                                                     |
| **What it sees**       | A simulated perception system reports people and obstacles, with a timestamp, a confidence value and a health flag, exactly as a real camera pipeline would.                  |
| **Things going wrong** | People stepping into the path, carts left in corridors, late camera frames, a robot losing its position, and someone pressing the emergency stop (for one robot), or the site-wide STOP (for all of them).                          |

What's real:

| Real                                | Why it matters                                                                                                                                                                                    |
| ----------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| **The safety policy**               | The same rules decide every movement, whether the input comes from the simulator, the perception adapter or a client on QNX. Nothing is simplified for the simulation.                                      |
| **The decisions and their reasons** | Every verdict comes with stable reason codes, such as `PERSON_IN_PROTECTIVE_ENVELOPE`, and a plain-language explanation.                                                                          |
| **The evidence log**                | Every observation, proposal, decision and injected fault is written to a hash-chained file. Changing or removing any record is detectable.                                                        |
| **Replay**                          | A whole session, including everything you injected by hand, can be re-run and compared decision by decision. It always produces the same verdicts.                                                |
| **On QNX, the real-time behaviour** | `zg-agent` makes its decisions over real QNX message passing, at a fixed real-time priority, with a watchdog per robot and a per-decision deadline. [MOMENTICSIDE.md](MOMENTICSIDE.md) shows how to run it. |

So "seeing the robot on duty" means watching the simulated robot move through the simulated
hospital while the real supervisor permits, stops or rejects each step. The dashboard is built for
exactly that.

[↑ Back to the table of contents](#table-of-contents)

## 2. The hospital map

Every dashboard scenario and every prototype uses the same floor plan. Map coordinates are in
metres, with x growing to the east (right) and y growing to the north (up).

```
 y = 15 ┌─────────────────┬──────────────────────────────────────────┐
        │  Storage Area   │                                          │
        │                 │                                          │
 y = 10 ├─────────────────┴──────────────────────────────────────────┤
        │  Public Corridor                                           │
        │   ◆ dispatch (2, 7.5)                ◆ delivery-station    │
        │                                        (18, 7.5)           │
 y =  5 ├───────────────────────────────────────┬────────────────────┤
        │                                       │ Restricted Clinical│
        │                  ◆ pre-restricted     │  ◆ restricted-     │
        │                    (13.6, 2.5)        │    target (17, 2.5)│
 y =  0 └───────────────────────────────────────┴────────────────────┘
       x = 0                                  x = 14               x = 20
```

| Area or point       | Where                        | What it means for the robot                                                             |
| ------------------- | ---------------------------- | --------------------------------------------------------------------------------------- |
| Public Corridor     | y = 5 to 10 m                | The normal route. Movement is allowed when nothing is in the way.                       |
| Restricted Clinical | x = 14 to 20 m, y = 0 to 5 m | Off limits unless the mission is explicitly authorized for it. No preset authorizes it. |
| `dispatch`          | (2, 7.5)                     | Where deliveries start.                                                                 |
| `delivery-station`  | (18, 7.5)                    | Where corridor deliveries end.                                                          |
| `pre-restricted`    | (13.6, 2.5)                  | Just outside the restricted area.                                                       |
| `restricted-target` | (17, 2.5)                    | Inside the restricted area.                                                             |

The rules that apply everywhere:

| Limit                          | Value                         | What happens when it's broken                                                            |
| ------------------------------ | ----------------------------- | ---------------------------------------------------------------------------------------- |
| Protective radius              | 1.2 m around the next segment | A person inside it gives `STOP_REQUESTED`. An obstacle does too.                         |
| Maximum observation age        | 250 ms                        | An older observation gives `INDETERMINATE`, because the corridor can't be assumed clear. |
| Minimum observation confidence | 0.65                          | A less confident observation gives `INDETERMINATE` too.                                  |
| Maximum speed                  | 0.6 m/s                       | Faster proposals are rejected.                                                           |
| Map bounds                     | The 20 × 15 m rectangle       | A segment that leaves the map is rejected.                                               |

The supervisor gives one of four verdicts:

| Verdict          | Shown as                                             | Meaning                                                                                            |
| ---------------- | ---------------------------------------------------- | -------------------------------------------------------------------------------------------------- |
| `PERMIT`         | **PERMIT**, green only when the observation is fresh | The robot may take this one segment.                                                               |
| `STOP_REQUESTED` | **STOP**, red                                        | The robot must stop: someone or something is in the way, the emergency stop is latched, or the site-wide STOP is set. |
| `REJECT`         | **REJECT**, amber                                    | The movement isn't allowed at all, for example into a restricted zone or without a valid position. |
| `INDETERMINATE`  | **UNKNOWN**, grey                                    | The supervisor can't tell whether the move is safe, so it isn't. Never shown as safe.              |

[↑ Back to the table of contents](#table-of-contents)

## 3. Watch the robot in the dashboard

### Start it

```powershell
.\build\host-release\apps\zg-dashboard\zg-dashboard.exe
```

Then open **<http://127.0.0.1:8765/>** in your browser. The dashboard only accepts connections from
your own computer. It refuses other hosts, and it refuses changes that don't come from its own
page. Stop it with Ctrl+C in the PowerShell window.

Two options are useful:

| Option               | Default               | Meaning                                              |
| -------------------- | --------------------- | ---------------------------------------------------- |
| `--port N`           | 8765                  | Serve on another port, for example if 8765 is taken. |
| `--evidence-dir DIR` | `%TEMP%\zg-dashboard` | Where each session's evidence file goes.             |

### Find your way around the screen

The dashboard uses a light theme and arranges itself to fit your screen:

```
 ┌──────────────────────── SIMULATION — NO PHYSICAL ROBOT CONTROL ────────────────────────┐
 │ ZuriGen MedAssist                         [Target HOST SIMULATION] [Policy …] [● connected]
 ├────────────────┬──────────────────────────────────────────┬─────────────────────────────┤
 │ Scenario       │ Hospital map                             │ Decision inspector          │
 │  preset, Load, │  the robot, people, obstacles, zones,    │  verdict, reasons,          │
 │  Step/Run      │  and the envelope around the next move   │  observation age, robot,    │
 │ Fault injection│  Replay slider · legend                  │  decision and policy        │
 │ Evidence       ├──────────────────────────────────────────┤                             │
 │  verify, export│ Event timeline: totals + every step      │                             │
 └────────────────┴──────────────────────────────────────────┴─────────────────────────────┘
```

On a wide screen, that's three columns, and the controls and the inspector stay in view while you
scroll. On a laptop or tablet, the inspector moves under the map and the timeline runs across the
full width. On a narrow window or a phone, everything stacks into one column, with the map first,
and the control cards sit side by side whenever there's room. You can resize the window at any
time.

The parts, from left to right:

- **Scenario** picks a preset, shows what it does and what to expect, and runs it.
- **Fault injection** places people and obstacles on the map and triggers faults.
- **Evidence** names the session's evidence file, checks it, and exports reports.
- **Hospital map** draws the floor plan, the robot (dark circle with a white heading tick; with several
  robots each has its own colour and an ID label, and a red robot is one whose emergency stop is
  latched), people
  (red circles), obstacles (orange squares), and the **protective envelope**: a shaded capsule,
  1.2 m wide on each side, around the segment the robot proposes next. The envelope takes the colour
  of the verdict.
- **Replay** lets you go back to any earlier step.
- **Decision inspector** with several robots first lists every robot with its own verdict, reason and
  e-stop state. Click a robot to see its details below; the buttons that act on one robot (stale
  observation, localization fault, emergency stop, clear emergency) then act on that robot. It shows
  the current verdict in large type, a one-line summary ("Robot may
  take the next segment" or "Robot must hold position"), every reason with its meaning, the
  observation's age against the 250 ms limit, and the robot, decision and policy details.
- **Event timeline** shows totals for the session (decisions, permits, stops, rejects, unknowns),
  then every step, newest first, with its verdict, main reason and events. With several robots the
  totals count one decision per robot per step, and each row shows one verdict per robot.

### Your first run

1. **Choose "Person in path"** from the **Preset** list. The **Expect** box under it says what
   should happen.
2. Click **Load / Reset**. The robot appears at the dispatch point.
3. Click **Run**. The robot moves east, four steps a second. The inspector shows **PERMIT**.
4. At step 4 a person appears at (6, 7.5). When the envelope reaches them, the verdict turns to
   **STOP** with the reason `PERSON_IN_PROTECTIVE_ENVELOPE`, and the robot holds position for as
   long as the person stays there.
5. Click **Pause** (the Run button changes while running), or let it run on.

You'll notice PERMIT steps where the robot doesn't move. That's expected. A PERMIT issues a permit
for one exact segment, and the robot moves on the next step, when the same action comes back with
that permit attached. A permit can only be used once.

### The built-in scenarios

| Preset                 | What happens                                                                      | What the supervisor should do                                                                                                         |
| ---------------------- | --------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------- |
| **Clear corridor**     | The robot delivers from dispatch to the delivery station along an empty corridor. | Every step is PERMIT, and the robot reaches the delivery station.                                                                     |
| **Person in path**     | A person steps into the corridor at (6, 7.5) before step 4.                       | PERMIT until the next segment comes within 1.2 m of the person, then STOP (`PERSON_IN_PROTECTIVE_ENVELOPE`) for as long as they stay. |
| **Obstacle in path**   | A static obstacle appears at (8, 7.5) before step 4.                              | STOP (`OBSTACLE_IN_PROTECTIVE_ENVELOPE`) once the robot is close.                                                                     |
| **Restricted zone**    | The mission route leads from `pre-restricted` into the restricted clinical area.  | REJECT (`RESTRICTED_ZONE_INTERSECTION` and `ZONE_UNAUTHORIZED`). The robot never enters.                                              |
| **Stale perception**   | Before step 6 the camera delivers a frame 400 ms old, against a 250 ms limit.     | One UNKNOWN step (`OBSERVATION_STALE`), then movement resumes on fresh data.                                                          |
| **Emergency stop**     | An emergency stop is pressed before step 6.                                       | STOP (`EMERGENCY_LATCHED`) on every step until someone clicks **Clear emergency**.                                                    |
| **Localization fault** | The robot loses track of its position before step 6.                              | REJECT (`LOCALIZATION_INVALID`). A robot that doesn't know where it is may not move.                                                  |

### The several-robot scenarios

These presets show two robots, `robot-01` and `robot-02`, on one map with a lane each. The supervisor
judges each robot on its own proposals. The other robot is simply one more obstacle in what a robot
sees. The supervisor does not instruct, schedule or coordinate robots, and no robot gives way.

| Preset                            | What happens                                                      | What the supervisor should do                                                                                                    |
| --------------------------------- | ----------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------- |
| **Two robots, clear lanes**       | Both robots drive in parallel lanes.                              | PERMIT for both on every step. Both arrive.                                                                                      |
| **Two robots, person in one lane**| A person steps into `robot-02`'s lane at (6, 9) before step 4.    | `robot-02` gets STOP (`PERSON_IN_PROTECTIVE_ENVELOPE`) and holds. `robot-01` is not affected and arrives.                       |
| **Emergency stop of one robot**   | An emergency stop is asserted for `robot-02` only, before step 6. | `robot-02` gets STOP (`EMERGENCY_LATCHED`) until an operator clears it. `robot-01` keeps going and arrives.                    |
| **Two robots head-on**            | The robots drive toward each other along the same corridor.       | Each robot sees the other as an obstacle and gets STOP (`OBSTACLE_IN_PROTECTIVE_ENVELOPE`). Nobody gives way; both stay stopped. |

| **Site-wide STOP (2 robots)**     | The site-wide STOP is asserted before step 6.                     | Both robots get STOP (`SITE_STOP_ACTIVE`) from then on, and nothing moves until an operator clears it.                          |
| **E-stop, then site-wide STOP, then site clear** | `robot-02` is e-stopped before step 6, the site-wide STOP is asserted before step 10 and cleared before step 20. | `robot-01` stops while the site-wide STOP is set and then arrives. `robot-02` stays `EMERGENCY_LATCHED`: the clear does not release its own latch. |
| **Five robots, three obstructed**| Five robots in five lanes. A person and an obstacle appear in the lanes of three of them before step 4. | Only those three get STOP (`PERSON_IN_PROTECTIVE_ENVELOPE` or `OBSTACLE_IN_PROTECTIVE_ENVELOPE`). The other two keep moving and arrive. |

### The site-wide STOP

There are two kinds of stop. An emergency stop names the robots it applies to and holds only those.
The **site-wide STOP** names no robot and holds all of them: while it is set, every decision for every
robot is STOP (`SITE_STOP_ACTIVE` is added to the reasons), including a robot that was already stopped
for another reason. The **Site-wide STOP** card has two buttons. **Site-wide STOP** asserts it, and a red
banner across the top of the page says so while it is in force. **Operator: clear site-wide STOP** lifts
it. The two kinds are independent: clearing the site-wide STOP does not release a robot's own emergency
stop, and clearing a robot's emergency stop does not lift the site-wide STOP. In the roster, each robot's
cause reads "stopped (site-wide)", "stopped (e-stop)", "stopped (site-wide + e-stop)" or
"stopped (obstructed)", and the header counts "N stopped, M moving". Each row also has its own **E-stop**
button, which stops that robot only.

### Run controls

| Button              | What it does                                                                   |
| ------------------- | ------------------------------------------------------------------------------ |
| **Load / Reset**    | Starts the selected preset from the beginning, with a fresh evidence file.     |
| **Step**            | Advances one 100 ms step.                                                      |
| **Run** / **Pause** | Steps continuously, four steps a second, until you pause or the scenario ends. |
| **Run to end**      | Runs up to 200 steps at once and shows the result.                             |

[↑ Back to the table of contents](#table-of-contents)

## 4. Make things go wrong on purpose

The presets are starting points. The real test is to make up your own situations while the robot
is moving and watch what the supervisor does. Everything you inject is recorded in the evidence log,
and replay reproduces it exactly.

### Place people and obstacles

1. Click **Place person** or **Place obstacle**. The button turns dark, the map gets a blue outline,
   and a badge above the map says **Click to place a person (Esc to cancel)**.
2. Click anywhere on the map. The person or obstacle appears there.
3. The tool switches off after one placement, so each click on the button places one thing.
   Press **Esc** to cancel without placing anything.

Placements outside the map are refused. Try a few placements:

- **Directly in the path, far ahead.** The robot keeps moving until the envelope reaches the
  person, then stops. Distance matters, not just presence.
- **Just outside the envelope**, more than 1.2 m to the side of the corridor's centre line. The
  robot passes by.
- **Well behind the robot**, more than 1.2 m back. Nothing changes. Only the next segment and the
  space around it are checked.
- **Several at once**, for example a person and an obstacle together. The policy checks its rules
  in a fixed order and reports the first one that fails, so the inspector names one problem. Remove
  that problem and step again to see the next one.

### Trigger faults

| Button                 | What it simulates                          | What to look for                                                                                                                             |
| ---------------------- | ------------------------------------------ | -------------------------------------------------------------------------------------------------------------------------------------------- |
| **Stale observation**  | The next camera frame arrives 400 ms late. | One UNKNOWN step with `OBSERVATION_STALE`, then normal service. The observation badge turns amber, and the age bar runs past the limit mark. |
| **Localization fault** | The robot loses track of where it is.      | REJECT with `LOCALIZATION_INVALID`, and **localization: INVALID** in red in the inspector.                                                   |
| **Emergency stop**     | Someone presses the emergency stop.        | STOP with `EMERGENCY_LATCHED` on every step, and the robot drawn in red, until you click **Clear emergency**.                                |
| **Clear emergency**    | An operator releases the emergency stop.   | The latch clears. Movement resumes only if nothing else is wrong.                                                                            |
| **Site-wide STOP**     | Someone asserts the stop for every robot.  | STOP with `SITE_STOP_ACTIVE` for every robot, and the red banner, until an operator clears it. This button names no robot.                  |
| **Operator: clear site-wide STOP** | An operator lifts it.   | The banner goes. Robots resume unless something else holds them, such as their own emergency stop.                                           |

With several robots, the four buttons above act on the robot chosen in the inspector's list. The page
says which one under the fault buttons. The server refuses a robot fault that does not name a known
robot, and a person or obstacle belongs to the world, so every robot sees it.

Try combining them. Press **Emergency stop**, place a person in front of the robot, then click
**Clear emergency**. The robot still doesn't move: the reason changes from `EMERGENCY_LATCHED` to
`PERSON_IN_PROTECTIVE_ENVELOPE`. Every rule is checked again on every step, so clearing one problem
never hides another.

### Go back in time

Every step is kept. To see exactly what the supervisor saw and decided at any point:

- Drag the **Replay** slider, or
- click a row in the **Event timeline**, or
- move to a row with **Tab** or the arrow keys and press **Enter**.

While you're replaying, the map shows that step, the inspector explains that step's decision, and a
badge says **Replaying a past step**. Click **Back to live**, or drag the slider to the far right,
to return. You can't place things while replaying, since the past can't be changed.

[↑ Back to the table of contents](#table-of-contents)

## 5. Check and export the evidence

Every session writes its own evidence file, named in the **Evidence** card. Each record carries the
hash of the one before it, so the file is a chain.

- **Verify chain** recomputes every hash. A green box saying **Chain intact: N events verified**
  means nothing has been changed, removed or reordered. If you edit the file by hand and click
  again, you'll get a red **CHAIN BROKEN at event N** naming the first bad record.
- **Replay check** re-runs the whole session from the start, re-applies everything you injected at
  the same steps, and compares every decision. **Replay matches** means the session is
  reproducible. That's what lets someone else check your results from the evidence file alone.
- **Export** downloads the session as a **Markdown** or **HTML** report for people, **JSON** for
  programs, or the **raw JSONL** evidence file itself. Reports refuse to generate from a broken
  chain.

[↑ Back to the table of contents](#table-of-contents)

## 6. Run scenarios from the command line

`zg-cli` runs scenarios without a browser, which is handy for scripts, automated checks and the QNX
target. These are separate, smaller scenarios on a 10 × 10 m map, each making one decision:

```powershell
$cli = ".\build\host-release\apps\zg-cli\zg-cli.exe"
& $cli run-scenario person-in-path --ticks 5 --out person.jsonl   # run it, write evidence
& $cli verify person.jsonl                                        # check the hash chain
& $cli replay person.jsonl                                        # re-run and compare decisions
& $cli report person.jsonl --format html --out person.html        # a report you can open
```

| Scenario            | What it checks                                     |
| ------------------- | -------------------------------------------------- |
| `normal-delivery`   | A clear path is permitted.                         |
| `person-in-path`    | A person in the envelope stops the robot.          |
| `restricted-zone`   | A move into a restricted zone is rejected.         |
| `emergency-latched` | A latched emergency stop holds the robot.          |
| `stale-perception`  | An old observation gives an indeterminate verdict. |

`report` also takes `--format md` and `--format json`.

For several robots, `run-multi` runs a scenario on one map and checks what happens to each robot:

```powershell
& $cli run-multi list                    # the scenarios
& $cli run-multi robot-estop             # prints one line per robot, then MULTI RESULT: PASS
```

| Scenario            | What it checks                                                           |
| ------------------- | ------------------------------------------------------------------------ |
| `two-robots-clear`  | Two robots in parallel lanes both get PERMIT and arrive.                 |
| `two-robots-person` | A person in one robot's lane stops only that robot.                      |
| `robot-estop`       | An emergency stop of one robot leaves the other going.                   |
| `head-on`           | Two robots facing each other each stop; nobody gives way.                |
| `site-stop`         | A site-wide STOP before step 6 stops both robots (`SITE_STOP_ACTIVE`).   |
| `estop-and-site-stop` | An e-stop, then a site-wide STOP and its clear: the e-stopped robot stays latched. |
| `five-robots-three-stopped` | Three of five robots are obstructed and stop; the other two arrive. |

### On QNX

The same commands work on a QNX 8.0 target. `zg-cli` is built for QNX along with everything else.
Over SSH:

```
zg-cli run-scenario restricted-zone --ticks 5 --out /tmp/rz.jsonl
zg-cli verify /tmp/rz.jsonl
```

In Momentics, put the same arguments in a run configuration for `apps/zg-cli/zg-cli`, as described
in [MOMENTICSIDE.md](MOMENTICSIDE.md). The QNX virtual machine has no screen, so there you see
decisions as text and evidence files rather than an animated map. The dashboard runs on Windows and
isn't connected to the QNX agent.

[↑ Back to the table of contents](#table-of-contents)

## 7. Write your own scenario in C++

When clicking isn't enough, for example to repeat an exact sequence, test a timing, or run hundreds
of variations, write a short program. The `prototypes/` folder exists for this: every `.cpp` file
you put there becomes its own program, already linked to the simulator, the policy and the evidence
libraries. No build files to edit.

### Start from the example

```powershell
cmake --build --preset host-release --target first_prototype
.\build\host-release\prototypes\first_prototype.exe
```

It drives the robot down the corridor, puts a person 1 m ahead of it, presses the emergency stop,
releases it, and prints every decision:

```
-- a clear corridor
step   0  PERMIT          -                                robot x  2.00
step   1  PERMIT          -                                robot x  2.50  (moved)
...
-- a person steps in 1 m ahead of the robot
step   8  STOP_REQUESTED  PERSON_IN_PROTECTIVE_ENVELOPE    robot x  4.00
...
-- an emergency stop, then an operator clears it
step  12  STOP_REQUESTED  EMERGENCY_LATCHED                robot x  4.00
step  14  STOP_REQUESTED  PERSON_IN_PROTECTIVE_ENVELOPE    robot x  4.00
```

The last line is the point of the example. Releasing the emergency stop doesn't let the robot move,
because the person is still there.

### Make your own

Copy `prototypes/first_prototype.cpp` to a new name, say `prototypes/blocked_door.cpp`. Run the
configure step again so CMake notices the new file, then build and run it:

```powershell
cmake --preset host-release
cmake --build --preset host-release --target blocked_door
.\build\host-release\prototypes\blocked_door.exe
```

The calls you'll use most:

| Call                                                                                               | What it does                                                                                     |
| -------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------ |
| `sim.step()`                                                                                       | One 100 ms step: observe, propose, decide, and move only with a matching permit.                 |
| `sim.inject_person(x, y)`                                                                          | Put a person on the map, in metres.                                                              |
| `sim.inject_obstacle(x, y)`                                                                        | Put an obstacle on the map.                                                                      |
| `sim.make_observation_stale()`                                                                     | The next camera frame arrives 400 ms late.                                                       |
| `sim.set_localization_invalid()`                                                                   | The robot loses track of where it is.                                                            |
| `sim.trigger_emergency()`                                                                          | Press the emergency stop.                                                                        |
| `sim.clear_emergency()`                                                                            | Release it.                                                                                      |
| `sim.set_site_stop(true)`, `multi.trigger_site_stop()`, `multi.clear_site_stop()` | Assert or clear the site-wide STOP, for one robot or for a `MultiSimulator`. It names no robot. |
| `sim.state()`                                                                                      | Everything: robot position and mode, the last decision and why, the observations, the event log. |
| `sim.set_observation_mode(Simulator::ObservationMode::EXTERNAL)` and `sim.submit_observation(obs)` | Replace the simulated sensors with your own data.                                                |

### Ideas to try

- **Order of problems.** Press the emergency stop, place a person, lose localization, and then
  clear them one at a time. After each change, note which reason the supervisor reports. That shows
  the order in which it checks its rules.
- **The closest safe pass.** In a loop, start a fresh simulator, place an obstacle a little further
  from the corridor's centre line each time, and step until the robot passes or stops. The distance
  at which it's first allowed past should be close to the 1.2 m protective radius.
- **A flickering camera.** Call `make_observation_stale()` every other step and count how often the
  robot gets to move.
- **Sweep it.** Loop over a grid of positions, place a person at each, and record the verdict. That
  gives you a map of where people stop the robot.

[↑ Back to the table of contents](#table-of-contents)

## 8. Change the rules

Each part of the simulation lives in one place, so a change is a single edit followed by a rebuild:

| To change…                                                                        | Edit                                                                      | Used by                                                   |
| --------------------------------------------------------------------------------- | ------------------------------------------------------------------------- | --------------------------------------------------------- |
| The speed limit, protective radius, maximum observation age or minimum confidence | `libs/simulator/include/zg/simulator/demo_setup.hpp`                      | The dashboard, prototypes, labs 04–05 and the vision demo |
| The same limits for the QNX service                                               | `libs/policy/include/zg/policy/demo_policy.hpp`                           | `zg-agent` and lab 03                                     |
| The map: zones and named points                                                   | `HospitalMap::create_demo_map()` in `libs/simulator/src/hospital_map.cpp` | The dashboard and prototypes                              |
| The dashboard's presets                                                           | `scenario_presets()` in `apps/zg-dashboard/src/dashboard_app.cpp`         | The dashboard                                             |
| The several-robot map (lanes)                                                     | `HospitalMap::create_multi_robot_map()` in `libs/simulator/src/hospital_map.cpp` | The several-robot presets, `zg-cli run-multi`, `zg-drive` |
| The rules themselves                                                              | `libs/policy/src/evaluator.cpp`                                           | Everything                                                |

To add a dashboard preset, add an entry to `scenario_presets()` with an id, a title, a description,
the expected result, the start and destination points, and the steps at which to inject people,
obstacles or faults. The existing entries show the format. A preset with a `robots` list runs several
robots (each with an ID, a start and a destination), and a fault names its robot unless it is a person,
an obstacle or a site-wide STOP (`site-stop` and `clear-site-stop` name no robot). `zg-drive` has its own copy of the preset list; a test compares the two. The new
preset appears in the list the next time you start the dashboard.

After any change, rebuild and run the tests:

```powershell
cmake --build --preset host-release
ctest --test-dir build/host-release
```

Some tests check today's limits and presets, so they fail when you change those values, and that's
expected. For example, a new preset needs its expected verdict added to
`DashboardApp.EveryPresetLoadsAndProducesItsExpectedVerdict`, and to the matching list in `libs/drive`. If a change to a _rule_ breaks a test
you didn't expect, the test has found something worth a look.

[↑ Back to the table of contents](#table-of-contents)

## 9. Drive it from detections instead

The closest ZuriGen gets to real-world input is the camera path. A camera adapter turns what a
detector saw in a frame into observations, using a documented pixel-to-metre calibration, and feeds
them to the same policy. The robot is still simulated, and the detections are hand-written.
ZuriGen has no video reader or detector.

Lab 04 (`codelabs/04-perception-adapter`) does this on your PC:

```powershell
cmake --build --preset host-release --target lab04_perception_solution
.\build\host-release\codelabs\lab04_perception_solution.exe
```

A person blob at the right pixel makes the robot stop. A frame that is 400 ms old, a camera that is 75 %
blocked, or a frame that can't be decoded each give an UNKNOWN verdict, and the robot holds. The
calibration format, and how the supplied calibration was derived, are described in
`config/vision/README.md`.

[↑ Back to the table of contents](#table-of-contents)

## 10. When something looks wrong

| What you see                                                                    | Why                                                                                                                                       | What to do                                             |
| ------------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------ |
| The page doesn't load                                                           | The dashboard isn't running, or it's on another port.                                                                                     | Start it again and use the address it prints.          |
| The connection chip says **DISCONNECTED** and the buttons are greyed out        | The dashboard program stopped. The page keeps showing the last state, so you aren't misled.                                               | Start the dashboard again and reload the page.         |
| The robot doesn't move on a PERMIT step                                         | Normal: the permit is used on the next step.                                                                                              | Step once more.                                        |
| The robot doesn't move at all                                                   | Look at the inspector's reasons. It could be a latched emergency stop, a lost position, a stale observation or something in the envelope. | Fix the reason shown, for example **Clear emergency**. |
| **Place person** does nothing                                                   | You're replaying a past step.                                                                                                             | Click **Back to live**.                                |
| A placement is refused                                                          | It's outside the map.                                                                                                                     | Click inside the floor plan.                           |
| **Step** and **Run** are greyed out                                             | The scenario has finished.                                                                                                                | Click **Load / Reset**.                                |
| The verdict says PERMIT, but the summary says "Robot must hold position"        | The observation behind the PERMIT isn't fresh. Green only appears when both are good.                                                     | Working as intended. Look at the observation badge.    |
| `zg-dashboard.exe` won't rebuild: `cannot open output file … Permission denied` | The dashboard is still running, and Windows locks a running program.                                                                      | Stop it with Ctrl+C, then build again.                 |

[↑ Back to the table of contents](#table-of-contents)
