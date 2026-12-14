# ZuriGen codelabs

<!-- nav:start -->
<sub>[Overview](README.md) · [What is ZuriGen?](ZURIGEN.md) · [Quick start](QUICK_START.md) · [Architecture](ARCHITECTURE.md) · [Simulation](SIMULATION.md) · [Momentics IDE](MOMENTICSIDE.md) · **Codelabs** · [Run on QEMU](HOW_TO_RUN_ON_QEMU.md)</sub>
<!-- nav:end -->

<!-- toc:start -->

## Table of contents

- [1. The curriculum](#1-the-curriculum)
- [2. How a lab is laid out](#2-how-a-lab-is-laid-out)
- [3. Four ways to follow a lab](#3-four-ways-to-follow-a-lab)
- [4. Running the programs](#4-running-the-programs)
  - [4.1 Host labs (00, 03 to 06, 12)](#41-host-labs-00-03-to-06-12)
  - [4.2 QNX labs with a script](#42-qnx-labs-with-a-script)
  - [4.3 QNX labs in Momentics](#43-qnx-labs-in-momentics)
- [5. Grading](#5-grading)
- [6. The capstone](#6-the-capstone)
- [7. What was and wasn't checked](#7-what-was-and-wasnt-checked)

---

<!-- toc:end -->

The codelabs teach the ideas behind ZuriGen by having you build parts of it. The whole project is a simulation: no lab connects to a real robot, camera or hospital system.

## 1. The curriculum

There are fourteen labs. The list lives in `codelabs/curriculum.json`; the Markdown, web pages, dashboard Labs mode and `assess.ps1` all read it.

| Lab | Level        | Title                                              | Runs on                       | Folder                  |
| --- | ------------ | -------------------------------------------------- | ----------------------------- | ----------------------- |
| 00  | newbie       | Prepare the development environment                | your PC                       | `00-environment`        |
| 01  | beginner     | QNX native IPC: a server and a client              | QNX VM                        | `01-native-ipc`         |
| 02  | beginner     | QNX resource manager: a status node                | QNX VM                        | `02-resource-manager`   |
| 03  | beginner     | The deterministic policy supervisor                | your PC                       | `03-policy-supervisor`  |
| 04  | intermediate | The perception adapter: detections to observations | your PC (also builds for QNX) | `04-perception-adapter` |
| 05  | intermediate | Fault injection and fail-closed behaviour          | your PC                       | `05-fault-injection`    |
| 06  | intermediate | Evidence integrity and replay                      | your PC                       | `06-evidence-replay`    |
| 07  | intermediate | Fixed-priority channels                            | QNX VM                        | `07-fixed-priority`     |
| 08  | intermediate | Timers, pulses and a software watchdog             | QNX VM                        | `08-timers-pulses`      |
| 09  | advanced     | Client identity and operator authorization         | QNX VM                        | `09-client-identity`    |
| 10  | advanced     | slog2 logging and kernel tracing                   | QNX VM                        | `10-slog2-tracing`      |
| 11  | advanced     | Latency and deadlines under CPU load               | QNX VM                        | `11-latency-under-load` |
| 12  | capstone     | Add a safety rule end to end                       | your PC                       | `12-capstone`           |
| 13  | intermediate | Run and drive ZuriGen on QEMU                      | QNX VM                        | `13-run-and-drive`      |
| 14  | newbie       | Run and test ZuriGen, step by step                 | your PC (QNX optional)        | `14-run-and-test`       |

Newcomers should start at 00 and go in order. If you already know C++ but not QNX, labs 01, 02 and 07 to 11 are the QNX path. Lab 13 is the one to take once a QNX VM is running and you want to see ZuriGen work on it: you write the `MsgSend()` exchange and the one-use permit of `zg-drive`, check them against two robots on one agent and a site-wide STOP, then drive the real agent (see [HOW_TO_RUN_ON_QEMU.md](HOW_TO_RUN_ON_QEMU.md)). The agent keeps separate state for each robot ID, and the check programs of labs 08, 09 and 13 touch that: a watchdog, a reset, the site-wide STOP (one message that stops every robot, cleared only by an operator) and a `MsgSend()` that must come back with the right robot's answer. The capstone assumes you have read the policy lab (03).

Lab 04 does not use OpenCV. OpenCV is not part of the QNX 8.0 SDP installed here, so the lab works from hand-written detections.

[↑ Back to the table of contents](#table-of-contents)

## 2. How a lab is laid out

Every lab folder has:

- `README.md`: numbered `## Step N` sections, then a "Done when" section.
- `starter/`: the code you edit. It has TODOs and fails its check until you finish them.
- `solution/`: a finished program to compare with.

Each program prints a marker such as `ZG-LAB03 PASS` or `ZG-LAB03 FAIL`. That marker is what grading looks for.

[↑ Back to the table of contents](#table-of-contents)

## 3. Four ways to follow a lab

1. **Online.** The labs are published as codelabs, in the same format as QNX's own codelab site, at
   <https://kephothox.github.io/ZuriGen/codelabs/>. Each step has its own address: `#0` is the overview,
   `#1` the next step, and so on. The pages are built from the READMEs by `python tools/codelabs_claat.py`,
   which writes the codelab sources to `codelabs/claat/` and the pages to `docs/codelabs/` using Google's
   `claat` tool (`--claat <path>` if it isn't on `PATH`; releases are at
   <https://github.com/googlecodelabs/tools/releases>). Run it again after editing a README and commit
   `codelabs/claat/` and `docs/`; `--check` tells you whether they are current. GitHub Pages serves the
   `docs/` folder of the `main` branch.
2. **Markdown.** Read `README.md` in the lab folder.
3. **Web pages.** Open `codelabs/site/index.html` from disk, or start the dashboard and browse to `http://127.0.0.1:8765/codelabs/`. Each step is one page and your progress is remembered in the browser. The pages are generated by `python tools/codelabs_site.py` and checked in; run it again after editing a README. `python tools/codelabs_site.py --check` tells you whether they are current.
4. **Dashboard Labs mode.** Start `build\host-release\apps\zg-dashboard\zg-dashboard.exe`, then use the **Labs** toggle in the app bar. Pick a lab and its steps appear beside the map. Choosing a lab loads its scenario, and a checklist ticks off items as the matching policy decision shows up. Each item says "done" or "not yet" in text. `http://127.0.0.1:8765/#labs/03` opens straight onto lab 03. Labs without a scenario show steps only. The page server can be pointed at another folder with `--codelabs-dir`.

[↑ Back to the table of contents](#table-of-contents)

## 4. Running the programs

### 4.1 Host labs (00, 03 to 06, 12)

```powershell
cmake --preset host-release
cmake --build --preset host-release
pwsh codelabs/assess.ps1
```

The first command builds everything. `assess.ps1` builds your starter programs and runs them. You can also build one target, for example `cmake --build --preset host-release --target lab03_policy`, and run the program from `build\host-release\codelabs`.

### 4.2 QNX labs with a script

Start a virtual machine (see [Momentics IDE](MOMENTICSIDE.md#5-start-the-virtual-machine)), then:

```powershell
pwsh codelabs/run-qnx-lab.ps1 -Lab 07 -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
pwsh codelabs/run-qnx-lab.ps1 -Lab 07 -Solution -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
```

The script builds the lab with the Momentics toolchain file, copies it to the VM over ssh, runs it and reports the marker. Labs 07, 09 and 11 set priorities or user ids, so they run as `root`; the script logs in as `root`. Lab 13 runs with the same command (`-Lab 13`).

To run a lab on the QSTI guest instead (the QNX VM that lives inside WSL Ubuntu, for example `192.168.122.242`), add `-Target Qsti`:

```powershell
pwsh codelabs/run-qnx-lab.ps1 -Lab 13 -Solution -Target Qsti          # -QstiHost, -QstiUser, -QstiPassword, -QstiDistro change the defaults
pwsh codelabs/run-qnx-lab.ps1 -Lab 13 -Solution -Target Qsti -DryRun  # only write and print the script it would run
```

The guest is only reachable from inside WSL, so with `-Target Qsti` the script builds on Windows and then does all ssh and scp work in WSL from one generated bash script (`sshpass`, `ssh -n`, `sudo -S`). WSL needs `sshpass` installed. `assess.ps1` and `verify-curriculum.ps1` accept `-Target` too.

### 4.3 QNX labs in Momentics

The files in `codelabs/momentics/` are ready-made run configurations, one for each program in its starter and solution form. Import them as described in [the Momentics guide](MOMENTICSIDE.md#8-create-the-run-configurations). Labs 01 and 02 need two configurations (server, then client). Labs 07 to 11 and 13 are single programs. Lab 13 has two configurations (`ZG_Lab13_Drive`, `ZG_Lab13_Drive_Solution`), and `ZG_Drive` runs the real `zg-drive` against a running `zg-agent`.

[↑ Back to the table of contents](#table-of-contents)

## 5. Grading

```powershell
pwsh codelabs/assess.ps1                  # your starter code
pwsh codelabs/assess.ps1 -Solutions       # the shipped solutions
pwsh codelabs/assess.ps1 -RunTarget -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519   # also the QNX labs
```

A lab passes only when its program printed its `ZG-LABnn PASS` marker. A lab that can't be graded in a given run is reported as SKIPPED, which is not a pass. An untouched starter reports FAIL; that is expected.

For maintainers, `pwsh codelabs/verify-curriculum.ps1` checks that every starter fails and every solution passes (add `-HostOnly` to skip the QNX labs).

The solutions also run as part of the normal test suite: `ctest -L codelab`. The starters are registered as tests (label `codelab-learner`) only if you configure with `-DZG_CODELAB_LEARNER_TESTS=ON`.

[↑ Back to the table of contents](#table-of-contents)

## 6. The capstone

Lab 12 walks through the layers in order: domain types, geometry, policy, simulator, evidence, transport, the QNX agent and the dashboard. Then you add a new safety rule, a speed limit inside a named zone, end to end. The graded program wraps the real `PolicyEvaluator` with your rule. The README also shows the real patch to apply to a copy of the source (a new reason code, a zone field, the rule itself and a test) and the other places a new reason code touches.

[↑ Back to the table of contents](#table-of-contents)

## 7. What was and wasn't checked

The starters and solutions of the host labs and of the QNX labs were run, and the QNX ones ran on a test VM with the scripts. The Momentics launch files are checked for structure and for the existence of the programs they point at; importing them through the Momentics window has not been tried. In labs 07, 08 and 11, timing results depend on the machine, so run them on an otherwise idle PC. In lab 10, the slog2 part ran on the VM; the kernel tracing steps in the README are documented but were not run.

[↑ Back to the table of contents](#table-of-contents)
