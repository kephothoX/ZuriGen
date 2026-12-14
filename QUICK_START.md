# Quick start

<!-- nav:start -->
<sub>[Overview](README.md) · [What is ZuriGen?](ZURIGEN.md) · **Quick start** · [Architecture](ARCHITECTURE.md) · [Simulation](SIMULATION.md) · [Momentics IDE](MOMENTICSIDE.md) · [Codelabs](CODELABS.md) · [Run on QEMU](HOW_TO_RUN_ON_QEMU.md)</sub>
<!-- nav:end -->

<!-- toc:start -->

## Table of contents

- [1. Install the tools](#1-install-the-tools)
- [2. Build and test](#2-build-and-test)
- [3. Take a first look: the dashboard](#3-take-a-first-look-the-dashboard)
- [4. Script it: the command line](#4-script-it-the-command-line)
- [5. Prototype: your own experiments](#5-prototype-your-own-experiments)
  - [Run the example](#run-the-example)
  - [Make your own](#make-your-own)
  - [Change the rules](#change-the-rules)
- [6. Run it on QNX](#6-run-it-on-qnx)
  - [What you need](#what-you-need)
  - [One command: build, boot, test](#one-command-build-boot-test)
  - [Look around on the target yourself](#look-around-on-the-target-yourself)
  - [zg-agent's options](#zg-agents-options)
  - [Talk to zg-agent from your own QNX program](#talk-to-zg-agent-from-your-own-qnx-program)
  - [Build for a Raspberry Pi 5](#build-for-a-raspberry-pi-5)
  - [Using Momentics](#using-momentics)
- [7. The camera path (perception adapter)](#7-the-camera-path-perception-adapter)
- [8. Learn it properly: the labs](#8-learn-it-properly-the-labs)
- [9. When something goes wrong](#9-when-something-goes-wrong)

---

<!-- toc:end -->

This guide takes you from a fresh copy of ZuriGen to running your own experiments. Each part builds
on the one before, but you can stop anywhere. Parts 1–4 need about half an hour on a PC that already
has the tools. Part 6, the QNX part, adds the QNX SDP and a virtual machine.

If you want to know what ZuriGen _is_ before you build it, read [ZURIGEN.md](ZURIGEN.md) first.

> Everything here drives a **simulated** robot. Nothing in ZuriGen can move real hardware.

## 1. Install the tools

ZuriGen is developed and tested on **Windows 11**, with **MSYS2** for the compiler.

1. Install MSYS2 from <https://www.msys2.org/> into the default folder `C:\msys64`.
2. Open the **MSYS2 UCRT64** shell from the Start menu and install the compiler and build tools:

   ```sh
   pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
   ```

3. Install **CMake 3.25 or newer** for Windows (<https://cmake.org/download/>) if you'd like to run
   CMake from PowerShell, which is what this guide does. The MSYS2 CMake works too, from the MSYS2 shell.
4. _(Optional)_ Install **Node.js**. Then the build also runs the tests for the dashboard's web page.

You don't need to add MSYS2 to your PATH. The build finds `C:\msys64\ucrt64\bin` by itself, and also
copes with programs such as PostgreSQL that put older copies of the GCC runtime on your PATH.

For QNX (part 6) you'll also need the QNX SDP 8.0 and WSL2. Those are covered there.

[↑ Back to the table of contents](#table-of-contents)

## 2. Build and test

Open PowerShell in the ZuriGen folder:

```powershell
cmake --preset host-release
cmake --build --preset host-release
ctest --test-dir build/host-release
```

- **Configure:** the first command downloads GoogleTest the first time it runs, so it needs internet once.
- **Build:** the second command builds every library, the dashboard, the command-line tool, the labs and the example prototype.
- **Test:** the third runs every automated test, and should end with:

```
100% tests passed, 0 tests failed out of 410
```

The exact number grows as tests are added; what matters is `0 tests failed`. Everything you
build lands in `build/host-release/`. To start over, delete that folder.

`host-debug` works the same way if you want a debug build (`cmake --preset host-debug`, and so on).

[↑ Back to the table of contents](#table-of-contents)

## 3. Take a first look: the dashboard

```powershell
.\build\host-release\apps\zg-dashboard\zg-dashboard.exe
```

Open **<http://127.0.0.1:8765/>** in your browser. The dashboard only accepts connections from your
own machine. Stop it with Ctrl+C in the PowerShell window.

A good first tour:

1. **Pick "Person in path"** from the _Preset_ list, read the _Expect_ line under it, and click
   **Load / Reset**.
2. **Click Run.** The robot (the dark circle) moves east along the corridor. In front of it you'll see
   its next 0.5 m segment, inside a shaded capsule: the 1.2 m **protective envelope**. The verdict box
   on the right says PERMIT.
3. At step 4 a person appears ahead. When the envelope reaches them, the verdict turns to **STOP**,
   the reason reads `PERSON_IN_PROTECTIVE_ENVELOPE`, and the robot holds position for as long as the
   person stays there.
4. **Scrub back in time.** Drag the _Replay_ slider, or click any row in the event timeline, to see
   exactly what the supervisor saw and decided at that step. Click _Back to live_ to return.
5. **Inject your own faults.** Click **Place person** or **Place obstacle** and then click on the map.
   Or try **Stale observation**, **Localization fault** and **Emergency stop**. The emergency stop
   holds until you click **Clear emergency**. The **Site-wide STOP** card stops every robot at once; a red banner shows while it is in force, and **Operator: clear site-wide STOP** lifts it.
6. **Audit the session.** _Verify chain_ re-checks the evidence log's hashes. _Replay check_ re-runs
   the whole session, including your injections, and confirms every verdict comes out the same.
   The _Export_ links download a Markdown, HTML or JSON report, or the raw log.

You may notice PERMIT steps where the robot doesn't move. That's expected: a PERMIT first issues a
permit, and the robot moves on the next step, once the same action is presented with it.

Fourteen presets are built in. Seven have one robot: clear corridor, person in path, obstacle in path,
restricted zone, stale perception, emergency stop and localization fault. Seven have several robots:
two robots in clear lanes, a person in one robot's lane, an emergency stop of one robot, two
robots head-on, a site-wide STOP, an emergency stop followed by a site-wide STOP and its clear, and
five robots of which three are obstructed. Try **Emergency stop of one robot** and click **Run**: the inspector lists both
robots, and `robot-02` stops (`EMERGENCY_LATCHED`) while `robot-01` carries on. Click a robot in the
list to see its details; **Emergency stop**, **Clear emergency**, **Stale observation** and
**Localization fault** act on the robot you picked. The supervisor judges each robot on its own and
does not coordinate them: in **Two robots head-on** both stop and neither gives way.

A stop reaches only the robots it applies to. Try **Five robots, three obstructed** and click **Run**: the three robots with a person or obstacle in their path stop, the roster says "3 stopped, 2 moving", and the other two arrive. Each robot's row has its own **E-stop** button. The site-wide STOP is the other kind: **Site-wide STOP (2 robots)** stops both robots with `SITE_STOP_ACTIVE`, and nothing moves until an operator clears it. Clearing it does not release a robot's own emergency stop.

[↑ Back to the table of contents](#table-of-contents)

## 4. Script it: the command line

`zg-cli` runs canned scenarios and works with their evidence files, which is handy for scripts:

```powershell
$cli = ".\build\host-release\apps\zg-cli\zg-cli.exe"

& $cli run-scenario person-in-path --ticks 5 --out person.jsonl   # run, write evidence
& $cli verify person.jsonl                                        # check the hash chain
& $cli replay person.jsonl                                        # re-run and compare decisions
& $cli report person.jsonl --format html --out person.html        # human-readable report
```

The scenarios are `normal-delivery`, `person-in-path`, `restricted-zone`, `emergency-latched` and
`stale-perception`. Each makes one decision on a smaller 10 × 10 m map. The dashboard and the
prototypes below use the larger 20 × 15 m hospital map.

[↑ Back to the table of contents](#table-of-contents)

## 5. Prototype: your own experiments

The `prototypes/` folder exists for your own experiments. **Every `.cpp` file you put there becomes a
program of the same name**, already linked to the simulator, policy, camera adapter and evidence
libraries. No build files to edit.

### Run the example

```powershell
cmake --build --preset host-release --target first_prototype
.\build\host-release\prototypes\first_prototype.exe
```

It drives the robot down the corridor, puts a person 1 m ahead of it, presses the emergency stop,
clears it again, and prints every decision:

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

The last line is worth a second look. Clearing the emergency stop doesn't let the robot move, because
the person is still in the way. Each rule is checked on its own, every step.

### Make your own

Copy `prototypes/first_prototype.cpp` to, say, `prototypes/blocked_door.cpp`. Re-run
`cmake --preset host-release`, so CMake notices the new file, then build and run it:

```powershell
cmake --preset host-release
cmake --build --preset host-release --target blocked_door
.\build\host-release\prototypes\blocked_door.exe
```

The simulator calls you'll use most:

| Call                                                                                             | What it does                                                                            |
| ------------------------------------------------------------------------------------------------ | --------------------------------------------------------------------------------------- |
| `sim.step()`                                                                                     | one 100 ms step: observe, propose, decide, move only with a matching permit             |
| `sim.inject_person(x, y)`, `sim.inject_obstacle(x, y)`                                           | place someone or something on the map, in metres                                        |
| `sim.make_observation_stale()`                                                                   | the next camera frame arrives 400 ms late                                               |
| `sim.set_localization_invalid()`                                                                 | the robot loses track of where it is                                                    |
| `sim.trigger_emergency()`, `sim.clear_emergency()`                                               | press and release the emergency stop                                                    |
| `sim.state()`                                                                                    | everything: robot position and mode, the last decision and why, observations, event log |
| `sim.set_observation_mode(Simulator::ObservationMode::EXTERNAL)` + `sim.submit_observation(obs)` | replace the simulated sensors with your own data, e.g. from the camera adapter          |

The map's named points are `dispatch` (2, 7.5), `delivery-station` (18, 7.5), `pre-restricted`
(13.6, 2.5) and `restricted-target` (17, 2.5). The public corridor runs along y = 5–10 m, and the
restricted clinical area covers x = 14–20 m, y = 0–5 m.

### Change the rules

| To change…                                                                  | Edit                                                                      | Used by                                        |
| --------------------------------------------------------------------------- | ------------------------------------------------------------------------- | ---------------------------------------------- |
| speed limit, protective radius, maximum observation age, minimum confidence | `libs/simulator/include/zg/simulator/demo_setup.hpp`                      | dashboard, prototypes, labs 04–05, vision demo |
| the same limits for the QNX service                                         | `libs/policy/include/zg/policy/demo_policy.hpp`                           | `zg-agent`, lab 03                             |
| the map: zones, named points                                                | `HospitalMap::create_demo_map()` in `libs/simulator/src/hospital_map.cpp` | dashboard, prototypes                          |
| the dashboard's scenario presets                                            | `scenario_presets()` in `apps/zg-dashboard/src/dashboard_app.cpp`         | dashboard                                      |
| the rules themselves                                                        | `libs/policy/src/evaluator.cpp`                                           | everything                                     |

Rebuild and run `ctest` afterwards. Some tests check today's limits and presets, so they fail when
you change those values, and that's expected. For example, adding a preset means adding its expected
verdict to `DashboardApp.EveryPresetLoadsAndProducesItsExpectedVerdict`. If a _rule_ change breaks a
test you didn't expect, it has found something you should look at.

[↑ Back to the table of contents](#table-of-contents)

## 6. Run it on QNX

### What you need

1. **QNX SDP 8.0**, installed with the QNX Software Center (free for non-commercial use). The scripts
   look for it in `%USERPROFILE%\qnx800` or `%USERPROFILE%\qnx800_2`. If yours is elsewhere, set
   `$env:QNX_BASE` to the folder that contains `qnxsdp-env.bat`.
2. **WSL2 with Ubuntu 24.04 and QEMU:**

   ```powershell
   wsl --install -d Ubuntu-24.04          # if you don't have it yet
   wsl -d Ubuntu-24.04 -u root -- apt-get install -y qemu-system-x86
   ```

   Hardware virtualisation (KVM) must be enabled in your BIOS. Without it everything still works,
   but about twenty times slower.

`pwsh codelabs/00-environment/check-environment.ps1` checks all of this for you and says what's missing.

### One command: build, boot, test

```powershell
pwsh targets/qnx/run-on-target.ps1
```

This takes about three to five minutes, in four stages:

1. It cross-compiles everything for QNX 8.0 x86_64 into `build/qnx-x86_64/`.
2. It builds a bootable QNX disk image with `mkqnximage` in `%USERPROFILE%\zg-qnx-image`.
3. It boots the image in QEMU, with no window.
4. On the target, it runs the QNX labs and `zg-selftest`, the full on-target check of decisions,
   bad messages, watchdog, operator rights, priority handling and response times. It then verifies the evidence the agent wrote.

It ends with:

```
ZG-SELFTEST RESULT: PASS (111 passed, 0 failed)
ZG-BOOT RESULT: PASS
ON-TARGET RESULT: PASS
```

The complete console output is saved in `evidence/qnx-run/console.log`. Search it for `ZG-BENCH` to
find the response-time measurements.

### Look around on the target yourself

Already have a QNX guest running under QEMU? [HOW_TO_RUN_ON_QEMU.md](HOW_TO_RUN_ON_QEMU.md) shows how to copy zg-agent to it, run the self-test and drive the simulated robot with zg-drive.

Boot a copy of the image with its serial console in your terminal. From a WSL shell:

```bash
cp /mnt/c/Users/<you>/zg-qnx-image/output/disk-qemu /tmp/zg.img
sudo qemu-system-x86_64 -enable-kvm -cpu host -smp 2 -m 1G \
     -drive file=/tmp/zg.img,format=raw,if=ide -nic user,model=virtio-net-pci \
     -display none -monitor none -serial stdio
```

The image runs its self-test first, which takes a couple of minutes, then leaves `zg-agent` running
and gives you a `#` prompt. Things to try:

```sh
cat /dev/zg/status              # live counters, latency percentiles, watchdog, operator settings
pidin -p zg-agent               # the agent's threads and what each is waiting on
slog2info | grep zg-agent       # the agent's system-log entries
ls /dev/name/local/             # zg-agent's published name
```

Press **Ctrl+C** in the terminal to stop QEMU. Working on a copy (`/tmp/zg.img`) keeps the original image clean.

### zg-agent's options

| Option                | Default | Meaning                                                                                            |
| --------------------- | ------- | -------------------------------------------------------------------------------------------------- |
| `--operator-gid G`    | none    | processes in group G may clear an emergency stop or the site-wide STOP; **without it, nobody can** |
| `--watchdog-ms N`     | 500     | latch a robot's stop if its controller is silent this long                                         |
| `--forget-after-ms N` | 60000   | forget a silent robot that is not latched after this long (at least twice the watchdog)            |
| `--deadline-us N`     | 5000    | decisions slower than this are counted as deadline misses                                          |
| `--rt-prio N`         | 50      | the real-time priority every decision runs at, whatever the caller's priority                      |
| `--evidence-dir DIR`  | `/tmp`  | where the agent writes its evidence log                                                            |

The boot image starts it with `--operator-gid 3000`. Asserting an emergency stop is open to every
client, and so is asserting the site-wide STOP. Only _clearing_ an emergency stop or the site-wide STOP needs the operator group.

### Talk to zg-agent from your own QNX program

`targets/qnx/client/src/main.cpp` (`zg-selftest`) is a complete, working client. The essentials are:

1. Find the agent with `name_open("zg-agent", 0)`.
2. Fill a `zg::transport::ProposalRequest` and encode it with `encode_proposal()`.
3. Put the result in an `IpcMessage` of kind `PROPOSAL_REQUEST` and call `seal()` to add the checksum.
4. Send the whole message with `MsgSend()`.
5. Check the reply with `is_frame_valid()` and read the verdict from its JSON payload.

Every proposal carries a robot ID, and the agent keeps separate state for each ID. Health pings,
emergency stops and resets carry a list of the robots they are about (`robots=robot-01,robot-02`).
The wire protocol is version 3, and older frames are refused. The site-wide STOP (`SITE_STOP_NOTIFY`) and its clear (`SITE_CLEAR_NOTIFY`) carry no robot list: they apply to every robot. A reply names the robot it is for
(`"robot"`), and a refused request says why (`"refusal"`). A client must never treat a decision for
another robot, or a refusal, as a PERMIT. Every health reply also says whether the site-wide STOP is set (`site_stop` is 0 or 1), and while it is set every decision is STOP_REQUESTED with `SITE_STOP_ACTIVE`.

The functions `make_msg()` and `send_proposal()` in that file show each step.

### Build for a Raspberry Pi 5

The same code cross-compiles for 64-bit ARM:

```bat
call %USERPROFILE%\qnx800\qnxsdp-env.bat
cmake -S . -B build/qnx-aarch64 -G "Unix Makefiles" -DCMAKE_MAKE_PROGRAM=%QNX_HOST%/usr/bin/make.exe -DCMAKE_TOOLCHAIN_FILE=targets/qnx/toolchain-qnx8-aarch64.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build/qnx-aarch64
```

These binaries build cleanly but haven't been run on a Pi yet.

### Using Momentics

Import the **repository root**, the project called _ZuriGen_, not a sub-folder such as `apps/zg-cli`.
The sub-folders can't be built on their own. When the build uses a QNX compiler, ZuriGen detects
it and includes the QNX programs by itself.

Momentics can't run its own QEMU virtual machines on Windows, so ZuriGen comes with a script that
runs one in WSL for it: `pwsh targets/qnx/momentics/start-vm.ps1`. The full walk-through covers the
VM, the target, the build, the run configurations and every error you might meet along the way. It's
in [MOMENTICSIDE.md](MOMENTICSIDE.md).

[↑ Back to the table of contents](#table-of-contents)

## 7. The camera path (perception adapter)

The camera adapter turns what a detector saw in a frame into observations, using a documented
pixel-to-metre calibration, and feeds them through the same policy. ZuriGen ships the adapter
(calibration and `ObservationBuilder`) but no video reader and no detector. The adapter code is plain C++
and builds everywhere, including for QNX.

Lab 04 drives it with hand-written detections. A person blob makes the robot stop. A stale, blocked or
missing frame makes it hold with `INDETERMINATE`. Run it with:

```powershell
cmake --build --preset host-release --target lab04_perception_solution
.\build\host-release\codelabs\lab04_perception_solution.exe
```

The calibration format, and how the supplied calibration was derived, is described in
`config/vision/README.md`.

[↑ Back to the table of contents](#table-of-contents)

## 8. Learn it properly: the labs

`codelabs/` holds thirteen labs, numbered 00 to 12, from setting up the tools to a capstone where you add a
safety rule through the whole system. They are grouped by level: newbie (00), beginner (01 to 03),
intermediate (04 to 08), advanced (09 to 11) and the capstone (12). [CODELABS.md](CODELABS.md) has the
full table. Labs 01, 02 and 07 to 11 run on QNX in the virtual machine; the others run on your PC.

Every lab has a README with numbered steps, a `starter/` folder you edit and a `solution/` folder to
compare with. A starter fails its check until you finish the TODOs. Start with
`codelabs/00-environment/README.md`. If you've never built a project like this before, Lab 14,
`codelabs/14-run-and-test/README.md`, walks through installing, building, testing and running ZuriGen
one command at a time, with no code to write.

You can follow a lab in four ways:

- **Online.** Every lab is published as a step-by-step codelab at
  <https://kephothox.github.io/ZuriGen/codelabs/>.
- **Markdown.** Read the README in the lab folder.
- **Web pages.** Open `codelabs/site/index.html` from disk, or start the dashboard and open
  `http://127.0.0.1:8765/codelabs/`. Each step is one page.
- **Labs mode in the dashboard.** The **Labs** toggle in the app bar shows the steps beside the map and ticks a
  checklist as you try the lab's scenario. `http://127.0.0.1:8765/#labs/03` opens it on lab 03.

To build and run a QNX lab, use either the script or Momentics:

```powershell
pwsh codelabs/run-qnx-lab.ps1 -Lab 01 -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
pwsh codelabs/run-qnx-lab.ps1 -Lab 01 -Solution   # the shipped solution instead of your code
```

The Momentics run configurations are in `codelabs/momentics/` (see
[the Momentics guide](MOMENTICSIDE.md#8-create-the-run-configurations)).

To grade your own code, or the solutions, on your PC and on the VM:

```powershell
pwsh codelabs/assess.ps1                        # your starter code (host labs; QNX labs are skipped)
pwsh codelabs/assess.ps1 -Solutions             # the shipped solutions
pwsh codelabs/assess.ps1 -RunTarget -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519   # also the QNX labs, on a running VM
```

A QNX lab that can't be graded in a run is reported as SKIPPED, never as PASS.

[↑ Back to the table of contents](#table-of-contents)

## 9. When something goes wrong

| What you see                                                                                                          | What to do                                                                                                                                    |
| --------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------- |
| `The C++ compiler ... g++.exe is not able to compile a simple test program` or `g++.exe - broken`, with no error text | Something earlier on PATH (often PostgreSQL) has older GCC DLLs. Delete the build folder and configure again; the build now puts MSYS2 first. |
| A test window says **Entry Point Not Found**                                                                          | The same cause. Delete the build folder and rebuild; programs are now linked so they don't load those DLLs.                                   |
| `QNX SDP 8.0 not found`                                                                                               | Set `$env:QNX_BASE` to the folder containing `qnxsdp-env.bat`, or pass `-Sdp <path>` to the scripts.                                          |
| A QNX build complains about a missing compiler at an old path                                                         | The build folder remembers an earlier SDP location. Delete `build/qnx-*` and run again.                                                       |
| `cannot listen on 127.0.0.1:8765`                                                                                     | Something else uses that port. Start the dashboard with `--port 8770` (any free port).                                                        |
| The QNX run is very slow, or warns about `KVM acceleration: NO`                                                       | Enable hardware virtualisation in the BIOS; check with `check-environment.ps1`.                                                               |
| Response times on QNX look much worse than usual                                                                      | QEMU shares your CPU. Close heavy programs (compilers, browsers with many tabs) and run again.                                                |
| Momentics: `apps/zg-cli cannot be configured on its own`                                                              | Import the repository root instead (see part 6).                                                                                              |
| GoogleTest download fails                                                                                             | The first configure needs internet. After that everything works offline.                                                                      |

[↑ Back to the table of contents](#table-of-contents)
