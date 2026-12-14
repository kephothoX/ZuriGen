id: zurigen-14-run-and-test
title: ZuriGen Lab 14: Run and test ZuriGen, step by step
summary: Get ZuriGen onto your computer, build it, run its tests, and watch the safety supervisor stop and release simulated robots, with nothing assumed beyond being able to open a terminal.
categories: Robotics & Medical, Getting Started
tags: beginner
platforms: Windows, Linux
published: 2026-12-14
featured: false
status: published
authors: Kephotho Solutions
feedback_link: https://github.com/kephothoX/ZuriGen/issues

# ZuriGen Lab 14: Run and test ZuriGen, step by step

## Overview
Duration: 3:00

**Goal:** get ZuriGen onto your computer, build it, run its tests, and watch the safety supervisor
stop and release simulated robots, with nothing assumed beyond being able to open a terminal.

**Level:** newcomer. **Time:** about 60 minutes (plus downloads). **Runs on:** Windows 11. The QNX
part at the end is optional.

**What you will do:** run commands and look at what they print. You don't write any code. A checker,
`check-run-and-test.ps1`, confirms at the end that you did each part.

**Files:** this README, the checker, and a `work\` folder that you create in step 7.

ZuriGen is a simulation. Nothing in this lab, or anywhere in ZuriGen, controls a physical robot.

### Get the code

Every ZuriGen lab works on a copy of the ZuriGen repository:

```bash
git clone https://github.com/kephothoX/ZuriGen.git
cd ZuriGen
```

This lab's files are in [codelabs/14-run-and-test](https://github.com/kephothoX/ZuriGen/tree/main/codelabs/14-run-and-test). New to ZuriGen? Start with [Lab 00](https://github.com/kephothoX/ZuriGen/blob/main/codelabs/00-environment/README.md) and the [quick start](https://github.com/kephothoX/ZuriGen/blob/main/QUICK_START.md).

ZuriGen is a simulation: nothing in these labs controls a physical robot.

## What you are about to run
Duration: 7:00

ZuriGen is a **safety supervisor** for hospital delivery robots. Before a robot takes each half-metre
step, it asks the supervisor, and the supervisor answers with one of four verdicts:

| Verdict | Meaning |
|---|---|
| **PERMIT** | Take this one step. |
| **STOP** | A person or an obstacle is in the way, or a stop button has been pressed. |
| **REJECT** | The move isn't allowed at all, for example into a restricted area. |
| **UNKNOWN** | The supervisor can't tell whether the move is safe, so it isn't. |

It can supervise several robots at once. A person in one robot's path stops only that robot. An
**emergency stop** halts only the robots it names. A **site-wide STOP** halts every robot, and only
an operator can clear it.

In this lab you'll build ZuriGen, run its automated tests, watch the robots in the dashboard, run
scenarios from the command line, and, if you like, run it on QNX 8.0 in a virtual machine.

You'll type commands into **PowerShell**. To open it, press the Windows key, type `PowerShell`, and
press Enter. Each block of commands in this lab can be pasted in one go.

## Install the tools
Duration: 7:00

You need four things. If you already have one, skip it.

1. **Git**, to download the code: install it from &lt;https://git-scm.com/download/win> with the default
   options.
2. **MSYS2**, which provides the C++ compiler: install it from &lt;https://www.msys2.org/> into the
   default folder `C:\msys64`. Then open the **MSYS2 UCRT64** shell from the Start menu and run:

   ```sh
   pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
   ```

   Press Enter to accept the defaults, and `Y` when asked. Close the MSYS2 window when it finishes.
3. **CMake 3.25 or newer** for Windows, from &lt;https://cmake.org/download/>. During installation,
   choose **Add CMake to the system PATH**.
4. **Python 3**, from &lt;https://www.python.org/downloads/>. Tick **Add python.exe to PATH**.

You don't need to add MSYS2 to your PATH. ZuriGen's build finds `C:\msys64\ucrt64\bin` by itself.

Close PowerShell and open a new one, so it sees the new programs. Then check each one:

```powershell
git --version
cmake --version
python --version
Test-Path C:\msys64\ucrt64\bin\g++.exe
```

You should see a version number for each of the first three (CMake must say 3.25 or higher), and
`True` for the last line. If a command says it isn't recognized, that program isn't on your PATH:
reinstall it with the PATH option ticked, then open a new PowerShell.

## Get the code
Duration: 2:00

Pick a folder for your projects, then download ZuriGen into it:

```powershell
cd $HOME
git clone https://github.com/kephothoX/ZuriGen.git
cd ZuriGen
```

`git clone` prints a few lines ending with something like `Resolving deltas: 100%`. You now have a
`ZuriGen` folder, and PowerShell is inside it. **Every command from here on is run from this
folder.** If you open a new PowerShell later, start with `cd $HOME\ZuriGen`.

## Build it
Duration: 4:00

```powershell
cmake --preset host-release
cmake --build --preset host-release
```

The first command **configures** the build. It checks your compiler and, the first time, downloads
GoogleTest, the test framework, so it needs an internet connection once. It ends with
`-- Build files have been written to: …/build/host-release`.

The second command **builds** everything: the libraries, the dashboard, the command-line tool, the
labs and the tests. It prints lines like `[57/312] Building CXX object …` and takes a few minutes the
first time. It should end without any line containing `error` or `warning`.

Everything you build lands in `build\host-release\`. If something goes badly wrong and you want to
start again, delete that folder and repeat this step.

## Run the tests
Duration: 4:00

```powershell
ctest --test-dir build/host-release
```

This runs every automated test: the safety rules, the geometry, the evidence log, the message
format, the simulator, the dashboard and the labs. Each test prints one line, and the run ends with:

```
100% tests passed, 0 tests failed out of 410
```

The exact number grows as tests are added. What matters is `0 tests failed`.

If a test fails, the summary lists it by name. To see why, run just the failures again with their
output:

```powershell
ctest --test-dir build/host-release --rerun-failed --output-on-failure
```

Run the full command once more (without `--rerun-failed`) before you go on, because the checker in
step 9 looks at the last full run.

## Watch the robots in the dashboard
Duration: 13:00

Start the dashboard:

```powershell
.\build\host-release\apps\zg-dashboard\zg-dashboard.exe
```

It prints the address it's listening on. Open **&lt;http://127.0.0.1:8765/>** in your web browser. The
dashboard only accepts connections from your own computer. Leave PowerShell open: closing it, or
pressing Ctrl+C in it, stops the dashboard.

You'll see a striped **SIMULATION** band, a hospital map in the middle, controls on the left and the
**Decision inspector** on the right.

### A guided tour: five robots, three obstructed

1. In the **Preset** list, choose **Five robots, three obstructed**. Read the **Expect** box under it.
2. Click **Load / Reset**, then **Run**.
3. Watch the map. A person and an obstacle appear in three of the five lanes. Those three robots get
   **STOP**, with the reason `PERSON_IN_PROTECTIVE_ENVELOPE` or `OBSTACLE_IN_PROTECTIVE_ENVELOPE`, and
   hold their position. The other two keep getting **PERMIT** and reach the delivery station.
4. In the **Decision inspector**, look at each robot's row: its verdict, its reason, and its own
   **E-stop** button.

That's the main idea of ZuriGen: each robot is judged on its own path, so trouble in one lane never
stops the others.

### Try the two kinds of stop

1. Click **Load / Reset** again and run for a few steps.
2. Click one robot's **E-stop** button in the Decision inspector. Only that robot stops, with the
   reason `EMERGENCY_LATCHED`. The others carry on.
3. Click **Site-wide STOP**. A banner appears, and every robot stops with the reason
   `SITE_STOP_ACTIVE`.
4. Click **Operator: clear site-wide STOP**. The robots start again, except the one you e-stopped:
   its own emergency stop is still latched. Clearing one kind of stop never clears the other.
5. Select that robot and click **Clear emergency** to release it.

### Make your own trouble

- Click **Place person** or **Place obstacle**, then click a spot on the map in front of a robot.
- Try the **Stale observation** and **Localization fault** buttons, and watch the verdict turn to
  UNKNOWN or REJECT.
- Drag the **Replay** slider, or click a row in the **Event timeline**, to see exactly what the
  supervisor saw and decided at any earlier step.
- Click **Verify chain**. A green box saying **Chain intact** means the evidence log hasn't been
  changed.

[SIMULATION.md](https://github.com/kephothoX/ZuriGen/blob/main/SIMULATION.md) describes every preset and control in detail. When you've seen
enough, press Ctrl+C in the PowerShell window to stop the dashboard.

## Run scenarios from the command line
Duration: 6:00

`zg-cli` runs the same supervisor without a browser. First make a folder for your results:

```powershell
New-Item -ItemType Directory -Force codelabs\14-run-and-test\work
$cli = ".\build\host-release\apps\zg-cli\zg-cli.exe"
```

**Several robots at once.** List the multi-robot scenarios, then run the five-robot one:

```powershell
& $cli run-multi list
& $cli run-multi five-robots-three-stopped
```

The second command prints one line per robot. Three show `NOT ARRIVED … STOP_REQUESTED`, two show
`ARRIVED … PERMIT`, and the last line is `MULTI RESULT: PASS`.

**One scenario, with its evidence.** Run the person-in-path scenario, writing its evidence file into
your work folder, then check the file and turn it into a report:

```powershell
& $cli run-scenario person-in-path --ticks 5 --out codelabs\14-run-and-test\work\person.jsonl
& $cli verify codelabs\14-run-and-test\work\person.jsonl
& $cli report codelabs\14-run-and-test\work\person.jsonl --format html --out codelabs\14-run-and-test\work\person.html
start codelabs\14-run-and-test\work\person.html
```

- `run-scenario` ends with a decision summary showing `STOP_REQUESTED: 1`.
- `verify` prints `PASS — chain intact, 3 events verified.` Every record in the file includes the
  hash of the one before it, so changing any record would break the chain.
- `report` writes an HTML report, and `start` opens it in your browser.

The other single-robot scenarios are `normal-delivery`, `restricted-zone`, `emergency-latched` and
`stale-perception`. Try one or two.

## Step 8 (optional) — Run it on QNX 8.0
Duration: 6:00

ZuriGen's supervisor is a native QNX 8.0 program. You can run it on QNX in a virtual machine, with
one command, once two more things are installed:

- **The QNX SDP 8.0**, with a free licence from &lt;https://www.qnx.com/getqnx>, installed with the QNX
  Software Center into its default folder.
- **QEMU in WSL.** In PowerShell, run `wsl --install -d Ubuntu-24.04` and restart if asked. Then, in
  the Ubuntu window, run `sudo apt update` and `sudo apt install -y qemu-system-x86`.

Then, back in PowerShell in the ZuriGen folder:

```powershell
pwsh targets/qnx/run-on-target.ps1
```

It compiles ZuriGen for QNX, builds a QNX system image, boots it, runs the supervisor and its full
self-test on QNX, and stops the virtual machine. It takes a few minutes. Look for these lines near
the end:

```
QNX noname 8.0.0 … x86pc x86_64
ZG-SELFTEST RESULT: PASS (… passed, 0 failed)
ZG-BOOT RESULT: PASS
```

The first line shows it really is QNX 8.0. The QNX console is saved in `evidence\qnx-run\console.log`.

To go further on QNX, such as watching robots drive through the supervisor with `zg-drive`, see
[HOW_TO_RUN_ON_QEMU.md](https://github.com/kephothoX/ZuriGen/blob/main/HOW_TO_RUN_ON_QEMU.md) and Lab 13. To work in QNX Momentics IDE, see
[MOMENTICSIDE.md](https://github.com/kephothoX/ZuriGen/blob/main/MOMENTICSIDE.md).

## Check your work
Duration: 3:00

```powershell
pwsh codelabs/14-run-and-test/check-run-and-test.ps1
```

The checker looks at what you produced. It doesn't build or run anything itself. You should see:

```
[PASS] the build exists (zg-cli and zg-dashboard)
[PASS] the full test suite ran and passed (… passed, 0 failed)
[PASS] work\person.jsonl exists
[PASS] its evidence chain verifies
[PASS] it records a STOP for the person in the path
[PASS] work\person.html report exists
ZG-LAB14 PASS (0 failed check(s))
```

A `[FAIL]` line comes with a hint naming the step to redo. The QNX step is reported as information
only, so skipping it doesn't count against you.

## When something goes wrong
Duration: 6:00

| What you see | What to do |
|---|---|
| `'cmake' is not recognized` (or `git`, `python`) | Reinstall it with the "add to PATH" option, then open a new PowerShell. |
| The configure step can't find a compiler | Check that `C:\msys64\ucrt64\bin\g++.exe` exists. If not, repeat step 2's `pacman` command. |
| The configure step fails to download GoogleTest | Check your internet connection and run it again. It's needed only the first time. |
| `cannot open output file … zg-dashboard.exe: Permission denied` | The dashboard is still running. Press Ctrl+C in its window, then build again. |
| The dashboard page doesn't load | Make sure `zg-dashboard.exe` is still running, and use the address it printed. |
| A robot doesn't move on a PERMIT step | That's normal: a PERMIT issues a permit, and the robot moves on the next step. |
| The checker says the test suite didn't run | Run `ctest --test-dir build/host-release` without any filter, then the checker again. |
| `run-on-target.ps1` can't find the SDP | Install the QNX SDP 8.0 into its default folder, or set `QNX_BASE` to where it is. |

## Done when
Duration: 2:00

- `check-run-and-test.ps1` prints `ZG-LAB14 PASS`.
- You've watched three of five robots stop while the other two keep moving, and seen a site-wide
  STOP halt every robot until an operator cleared it.

Where next: [Lab 00](https://github.com/kephothoX/ZuriGen/blob/main/codelabs/00-environment/README.md) checks your tools in more depth, and
[Lab 01](https://github.com/kephothoX/ZuriGen/blob/main/codelabs/01-native-ipc/README.md) starts the QNX labs, where you write the code yourself.
