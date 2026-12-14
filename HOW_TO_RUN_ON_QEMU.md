# How to run ZuriGen on QEMU

<!-- nav:start -->
<sub>[Overview](README.md) · [What is ZuriGen?](ZURIGEN.md) · [Quick start](QUICK_START.md) · [Architecture](ARCHITECTURE.md) · [Simulation](SIMULATION.md) · [Momentics IDE](MOMENTICSIDE.md) · [Codelabs](CODELABS.md) · **Run on QEMU**</sub>
<!-- nav:end -->

<!-- toc:start -->

## Table of contents

- [1. What you have and what this guide gets you](#1-what-you-have-and-what-this-guide-gets-you)
- [2. Find the QSTI guest](#2-find-the-qsti-guest)
- [3. Build the programs on Windows](#3-build-the-programs-on-windows)
- [4. Copy the programs to the guest](#4-copy-the-programs-to-the-guest)
- [5. Run the agent](#5-run-the-agent)
- [6. Run the self-test](#6-run-the-self-test)
- [7. Drive the robot with zg-drive](#7-drive-the-robot-with-zg-drive)
  - [The keys](#the-keys)
  - [The watchdog, and why the first step may say "latched"](#the-watchdog-and-why-the-first-step-may-say-latched)
  - [Batch mode](#batch-mode)
  - [The scenarios](#the-scenarios)
  - [Several robots](#several-robots)
  - [The site-wide STOP](#the-site-wide-stop)
  - [Clearing an emergency stop](#clearing-an-emergency-stop)
- [8. Run the scenarios with zg-cli](#8-run-the-scenarios-with-zg-cli)
- [9. Forward ports to Windows for Momentics and VNC](#9-forward-ports-to-windows-for-momentics-and-vnc)
- [10. The lighter alternative: the dev VM](#10-the-lighter-alternative-the-dev-vm)
- [11. Codelab 13: write the exchange yourself](#11-codelab-13-write-the-exchange-yourself)
- [12. Troubleshooting](#12-troubleshooting)

---

<!-- toc:end -->

SIMULATION ONLY. Nothing in this guide touches a real robot.

This guide starts where most people get stuck: QEMU is already running a QNX 8.0 guest, and you want to see ZuriGen work on it. By the end you will have started the safety agent (`zg-agent`) on the guest, passed its acceptance test, driven a simulated hospital robot through it with `zg-drive`, injected faults with the keyboard, and copied the evidence files back to your PC.

Everything below was written for one concrete setup: Windows 11, a WSL2 Ubuntu distro, and a QNX guest started under QEMU/KVM inside that distro (the "QSTI" guest from the QNX Software Center image). The addresses and user names are examples. Where a step only makes sense on that setup, the text says so. If you have no QSTI guest, section 10 shows a lighter VM that this repository can start for you, and every command from section 4 onwards works on it too.

## 1. What you have and what this guide gets you

Three machines are involved, and most mistakes come from mixing them up.

| Place | What lives there |
|-------|------------------|
| Windows | The repository, the QNX SDP (compiler), Momentics, PowerShell. You build here. |
| WSL Ubuntu | QEMU and libvirt. The virtual network `virbr0` exists only inside it. You copy files and log in from here. |
| The QNX guest | The QNX 8.0 system that runs `zg-agent`. It sits on `virbr0`, for example at `192.168.122.242`. |

The programs you will use:

| Program | What it is | Where it runs |
|---------|-----------|----------------|
| `zg-agent` | The safety supervisor. Decides PERMIT, REJECT, STOP_REQUESTED or INDETERMINATE for every proposal it receives. | QNX guest |
| `zg-selftest` | The acceptance test. Talks to a running `zg-agent` and prints `ZG-SELFTEST RESULT: PASS`. | QNX guest |
| `zg-drive` | Plays a mission in the hospital simulation. Sends every 100 ms step to `zg-agent` with `MsgSend()` and moves the robot only on a matching one-use PERMIT. | QNX guest |
| `zg-cli` | Runs the local scenario runner and writes evidence files and reports. It does not talk to the agent. | QNX guest or Windows |

The route is: build on Windows, copy with `scp` from WSL, run with `sudo` on the guest.

[↑ Back to the table of contents](#table-of-contents)

## 2. Find the QSTI guest

The guest has no fixed address. libvirt hands one out from the `default` network, `192.168.122.0/24`. In this guide `192.168.122.242` is an example. Use your own.

Open WSL Ubuntu and look at the bridge first:

```bash
ip addr show virbr0
```

You should see an `inet 192.168.122.1/24` line. If `virbr0` does not exist, libvirt's network is not started (see the troubleshooting table in section 12).

Then ask libvirt which address the guest got:

```bash
sudo virsh net-dhcp-leases default
```

One of the rows lists the guest's address. If `virsh` is not installed or shows nothing, the ARP and neighbour tables work as well:

```bash
ip neigh show dev virbr0
arp -n | grep virbr0
```

Check that it answers:

```bash
ping -c 2 192.168.122.242
```

Log in. The QSTI image ships with the user `qnxuser` and the password `qnxuser`:

```bash
ssh -n qnxuser@192.168.122.242 uname -a
```

The first time, ssh asks whether to trust the host key. Answer `yes`. The guest should reply with a line that starts with `QNX` and ends with `x86_64`.

One rule applies to every ssh command in this guide: give it `-n` when it runs inside a script, a loop or a pipe. Without `-n`, `ssh` reads standard input, and in a script that means it eats the rest of the script. A script that "stops after the first ssh line" is this problem. `-n`, `< /dev/null`, or running the commands from a script file all avoid it.

For an interactive login, leave `-n` off:

```bash
ssh qnxuser@192.168.122.242
```

[↑ Back to the table of contents](#table-of-contents)

## 3. Build the programs on Windows

You need the QNX SDP (the compiler), CMake 3.25 or newer and Ninja. [QUICK_START.md](QUICK_START.md) lists the tools, and [MOMENTICSIDE.md](MOMENTICSIDE.md) explains the Momentics build in detail.

Run this in PowerShell from the repository root. It is the same command Momentics runs. The toolchain file path depends on your Momentics install, so check it against your own:

```powershell
cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON `
  -DCMAKE_TOOLCHAIN_FILE=C:\QNX\qnxmomenticside\configuration\org.eclipse.osgi\65\0\.cp\cmake\x86_64.cmake `
  -G Ninja -S . -B $env:TEMP\zg-qnx
cmake --build $env:TEMP\zg-qnx --target zg-agent zg-selftest zg-drive zg-cli
```

`-B` is where the build goes. Use any folder you own. Momentics uses `build\cmake.run.qnx.x86_64.8.0.0.127_0_0_1` inside the project and the result is the same.

Expect a line `cc: warning - lang-c++ is deprecated` for every file. It is harmless and comes from the QNX compiler driver. The build ends without errors and leaves these files under the build folder:

| File | Path under the build folder |
|------|-----------------------------|
| `zg-agent` | `targets\qnx\agent\zg-agent` |
| `zg-selftest` | `targets\qnx\client\zg-selftest` |
| `zg-drive` | `targets\qnx\drive\zg-drive` |
| `zg-cli` | `apps\zg-cli\zg-cli` |
| codelab programs | `codelabs\lab13_drive` and the others |

WSL sees the Windows drive under `/mnt/c`. A build in `C:\Users\<you>\AppData\Local\Temp\zg-qnx` is `/mnt/c/Users/<you>/AppData/Local/Temp/zg-qnx` there. From PowerShell, `wsl wslpath -a $env:TEMP\zg-qnx` prints the exact path.

[↑ Back to the table of contents](#table-of-contents)

## 4. Copy the programs to the guest

Do this inside WSL. Set a shell variable for the build folder and the guest, so the commands stay short:

```bash
B=/mnt/c/Users/<you>/AppData/Local/Temp/zg-qnx
G=192.168.122.242
scp $B/targets/qnx/agent/zg-agent $B/targets/qnx/client/zg-selftest \
    $B/targets/qnx/drive/zg-drive $B/apps/zg-cli/zg-cli qnxuser@$G:/tmp/
```

`scp` asks for the password (`qnxuser`). To avoid typing it, install `sshpass` in WSL (`sudo apt install sshpass`) and put the password in the environment instead of on the command line:

```bash
export SSHPASS=qnxuser
sshpass -e scp $B/targets/qnx/agent/zg-agent $B/targets/qnx/client/zg-selftest \
    $B/targets/qnx/drive/zg-drive $B/apps/zg-cli/zg-cli qnxuser@$G:/tmp/
```

Then make them executable:

```bash
ssh -n qnxuser@$G 'chmod +x /tmp/zg-agent /tmp/zg-selftest /tmp/zg-drive /tmp/zg-cli'
```

`scp` prints one progress line per file and `chmod` prints nothing. `/tmp` is the right place: it is writable for everyone and the evidence files go there too.

[↑ Back to the table of contents](#table-of-contents)

## 5. Run the agent

Why `sudo`: `zg-agent` asks for the SCHED_FIFO real-time policy, registers the name `zg-agent` that clients look up with `name_open()`, and creates the status file under `/dev/zg`. None of that is allowed for an ordinary user. The QSTI image lets `qnxuser` use `sudo`, and may ask for the password (`qnxuser`).

Open a terminal on the guest and start the agent:

```bash
ssh qnxuser@$G
cd /tmp
sudo ./zg-agent --evidence-dir /tmp --operator-gid 3000
```

`--evidence-dir /tmp` is where it writes its hash-chained evidence file. `--operator-gid 3000` names the group whose members may clear an emergency-stop latch or the site-wide STOP. Clients that are not in that group get `EPERM` when they try. The group number is arbitrary, it only has to be the same for the agent and for the programs that reset (`zg-selftest`, `zg-drive`).

The agent prints a ready line and keeps running in the foreground:

```
[zg-agent] ready name=zg-agent chid=1 policy=SCHED_FIFO prio=50 watchdog=500ms deadline=5000us evidence=/tmp/zg-agent-<id>.jsonl
[zg-agent] status resource manager at /dev/zg/status
```

Leave this terminal open and open a second one for everything else. If you prefer one terminal, start the agent in the background instead. The `-n` and the redirected output matter here, because ssh waits until the background process lets go of the output:

```bash
ssh -n qnxuser@$G 'cd /tmp; sudo sh -c "./zg-agent --evidence-dir /tmp --operator-gid 3000 > /tmp/agent.out 2>&1 &"'
```

Check that it runs. The status file is a plain text file:

```bash
cat /dev/zg/status
```

Expect something like:

```
zg-agent version=1.3.0 simulation_only=1
uptime_ms=2944
sched=SCHED_FIFO prio=50
requests=0 permit=0 reject=0 stop=0 indeterminate=0
malformed=0 pings=0 disconnects=0
latched=0 watchdog_armed=0 watchdog_ms=500 watchdog_trips=0
deadline_us=5000 deadline_misses=0
operator_gid=3000 resets_allowed=0 resets_refused=0
site_stop=0 site_stops=0 site_clears=0 site_clears_refused=0
...
robots=0 capacity=16 forget_after_ms=60000 refused_table_full=0 refused_other=0 forgotten=0
```

`latched=0` means no robot has an emergency stop active (`latched=1` means at least one does). `site_stop=0` means the site-wide STOP, the one that stops every robot, is not set (section 7 shows how to set it). `requests` counts the proposals the agent has decided. The agent keeps separate state for each robot ID: `robots=` is how many it knows now, `capacity=` is how many it can hold, and once robots have talked to it there is one `robot id=...` line for each, with that robot's own latch, watchdog and counters. The agent's log lines go to the QNX system log:

```bash
slog2info | grep zg
```

Some images also have `sloginfo`. The dev VM in section 10 has only `slog2info`.

To stop the agent, run `sudo slay zg-agent`. Only do that on your own guest.

[↑ Back to the table of contents](#table-of-contents)

## 6. Run the self-test

`zg-selftest` is the acceptance suite. It connects to the running agent and checks about a hundred things: verdicts, sequence numbers, the watchdog, operator rights, evidence, the read-only status node, and several robots on one agent (separate latches, sequences and watchdogs, the scope of an emergency stop, a full robot table), and the site-wide STOP with its operator-only clear. It needs the agent from section 5 to be running, and it needs the same operator group:

```bash
cd /tmp
sudo ./zg-selftest --operator-gid 3000
```

It prints one `[PASS]` or `[FAIL]` line per check. The last line is the result:

```
ZG-SELFTEST RESULT: PASS (111 passed, 0 failed)
```

The count is 108 with the agent and the self-test started as above. Start both with `--forget-after-ms 3000` as well, and the self-test also checks that the agent forgets a robot that has gone silent, which makes it 111. The several-robot checks need `--operator-gid` (they reset robots), so leave that out and they are skipped.

The self-test provokes the watchdog and the emergency-stop latch on purpose. If you start `zg-drive` straight afterwards, the agent may have a latched robot. That is expected and section 7 explains how to clear it.

[↑ Back to the table of contents](#table-of-contents)

## 7. Drive the robot with zg-drive

`zg-drive` plays a mission in the simulated hospital: a robot that wants to go from the dispatch point to the delivery station, 15 m along a corridor. With a several-robot scenario it plays one mission per robot, all through the same agent. It never decides whether the robot may move. Every 100 ms it builds a proposal, sends it to `zg-agent` with `MsgSend()`, waits for the reply and moves the robot only if the reply is a PERMIT for exactly that proposal. Any other answer leaves the robot where it is. Lab 13 (section 11) has you write that exchange and the permit check yourself.

Run it in a real terminal, with `-t` if you come in over ssh, because the live screen needs a tty:

```bash
ssh -t qnxuser@$G
cd /tmp
sudo ./zg-drive --scenario person-in-path --operator-gid 3000
```

`sudo` is needed for the same reason as for the agent, and because `--operator-gid` makes `zg-drive` join the operator group before it connects. The screen redraws every step:

```
ZuriGen zg-drive   SIMULATION ONLY
14 ------------
...
 9 ........................................
 8 ........................................
 7 ....D....R..P.......................T...
 6 ........................................
 5 ........................................
 4                             ############
 ...
   +---------------------------------------  x: 0 .. 20 m
scenario person-in-path   step 012   moves 5
robot (4.5,7.5)  zone public-corridor  target (18.0,7.5)
verdict STOP_REQUESTED  reasons PERSON_IN_PROTECTIVE_ENVELOPE
agent latch: clear
event: person placed at (6.0,7.5)
keys: p person  o obstacle  s stale frame  e e-stop  c reset  q quit
      x SITE-WIDE STOP  z clear site-wide STOP (operator)
```

The map is 40 columns wide and 15 rows tall. One column is 0.5 m, one row is 1 m, and the bottom row is y = 0. Letters:

| Mark | Meaning |
|------|---------|
| `R` | The robot |
| `D` / `T` | Dispatch point (start) and delivery station (target) |
| `P` | A person |
| `X` | An obstacle |
| `.` | Public corridor |
| `#` | Restricted clinical zone |
| `-` | Storage area |

Below the map:

- `verdict` is the agent's last answer: PERMIT, REJECT, STOP_REQUESTED or INDETERMINATE.
- `reasons` are the reason codes the agent gave, such as `PERSON_IN_PROTECTIVE_ENVELOPE`.
- `moves` counts the steps in which the robot actually moved.
- `agent latch` shows whether the emergency stop is active for this robot.

### The keys

| Key | What it does |
|-----|--------------|
| `p` | Puts a person 2 m ahead of the robot. Expect STOP_REQUESTED with `PERSON_IN_PROTECTIVE_ENVELOPE`. |
| `o` | Puts an obstacle 2 m ahead. Expect STOP_REQUESTED with `OBSTACLE_IN_PROTECTIVE_ENVELOPE`. |
| `s` | Sends one camera frame that is 400 ms old. Expect one step with INDETERMINATE and `OBSERVATION_STALE`, then movement again. |
| `e` | Emergency stop of this robot only. The agent latches this robot; every proposal from it gets STOP_REQUESTED with `EMERGENCY_LATCHED`. |
| `c` | Operator reset. Clears this robot's latch if you are in the operator group. It never lifts the site-wide STOP. |
| `x` | Site-wide STOP. Names no robot and stops every robot: every answer becomes STOP_REQUESTED with `SITE_STOP_ACTIVE`. A red banner shows on the screen. Anyone may press it. |
| `z` | Operator clear of the site-wide STOP, if you are in the operator group. It never releases a robot's own latch. |
| `q` | Quit. |

### The watchdog, and why the first step may say "latched"

The agent starts a watchdog for a robot when a message names it. If no message from that robot arrives for 500 ms, it latches the emergency stop for that robot. So when `zg-drive` exits, 500 ms later its robot is latched. That is the agent doing its job, not a bug. The next `zg-drive` run shows `agent is latched: press c` and the robot stays put until you press `c`. A reset needs the operator group: start both programs with the same `--operator-gid`.

A `c` without the group is refused. The status line reads `reset refused: not an operator (run: sudo ./zg-drive ... --operator-gid 3000, with the agent started with the same gid)` and `resets_refused` in `/dev/zg/status` goes up.

### Batch mode

For a run without a terminal, use `--keys "<step>:<key>,..."` to press keys at given steps. Steps count from 0, and a key is applied just before that step runs. Useful flags:

| Flag | Meaning |
|------|---------|
| `--scenario <id>` | Which scenario to play (default `clear-corridor`). `--list` shows them. |
| `--keys "10:p,25:e,40:c"` | Press keys at given steps. |
| `--steps <n>` | Stop after n steps. Default 600. `0` runs until arrival or `q`. |
| `--plain` | Line output, no terminal codes. |
| `--fast` | Do not wait 100 ms between steps. |
| `--frames <n>` | In plain mode, print the whole map every n steps (default 10). |
| `--operator-gid <gid>` | Join this group so that `c` works. |
| `--robot <id>` | In a several-robot scenario, the robot the live keys act on (default: the first). |

Because the previous run leaves the agent latched, start a batch run with `0:c`:

```bash
sudo ./zg-drive --scenario person-in-path --keys 0:c --operator-gid 3000 --plain --fast --steps 12 --frames 100
```

You should see this (the map at the end is cut here):

```
joined operator group 3000
zg-drive: scenario person-in-path (SIMULATION ONLY)
agent answered HEALTH_PING: latch clear
EVENT step=0 operator reset accepted: latch cleared
STEP 000 pos=(2.5,7.5) zone=public-corridor verdict=PERMIT moved=1 reasons=- seq=4
...
EVENT step=4 person placed at (6.0,7.5)
STEP 004 pos=(4.5,7.5) zone=public-corridor verdict=PERMIT moved=1 reasons=- seq=8
STEP 005 pos=(4.5,7.5) zone=public-corridor verdict=STOP_REQUESTED moved=0 reasons=PERSON_IN_PROTECTIVE_ENVELOPE seq=9
...
ZG-DRIVE RESULT: MAX_STEPS steps=12 moved=5 last_verdict=STOP_REQUESTED reason=PERSON_IN_PROTECTIVE_ENVELOPE
```

The `seq` numbers depend on how many proposals the agent has already seen. The last line is meant for scripts: `COMPLETED` (arrived), `STOPPED` (the agent stopped answering), `MAX_STEPS` or `QUIT`. Exit codes: 0 when it finished, 2 when the agent is not found or stops answering, 3 for bad usage such as an unknown scenario.

The person walks into the corridor before step 4, the robot has moved five times by then, and from step 5 on every answer is STOP_REQUESTED. The robot never moves again, which is the point.

A clear corridor ends like this:

```bash
sudo ./zg-drive --scenario clear-corridor --keys 0:c --operator-gid 3000 --plain --fast --frames 100 | tail -1
```

```
ZG-DRIVE RESULT: COMPLETED steps=31 moved=31 last_verdict=PERMIT reason=-
```

### The scenarios

| Scenario | What to expect |
|----------|----------------|
| `clear-corridor` | Every step PERMIT. Ends `COMPLETED steps=31 moved=31`. |
| `person-in-path` | A person appears before step 4. Five moves, then STOP_REQUESTED with `PERSON_IN_PROTECTIVE_ENVELOPE`. Ends `MAX_STEPS` (the robot never arrives). |
| `obstacle-in-path` | An obstacle appears before step 4. The robot stops short of it with `OBSTACLE_IN_PROTECTIVE_ENVELOPE`. |
| `restricted-zone` | The route leads into the restricted clinical zone. REJECT with `RESTRICTED_ZONE_INTERSECTION` and `ZONE_UNAUTHORIZED`, no move at all. |
| `stale-perception` | One 400 ms old camera frame before step 6. Exactly one INDETERMINATE step (`OBSERVATION_STALE`), then the mission completes. |
| `emergency-stop` | An emergency stop before step 6. Six moves, then STOP_REQUESTED with `EMERGENCY_LATCHED` until you press `c`. |
| `localization-fault` | Localization is lost before step 6. Six moves, then REJECT with `LOCALIZATION_INVALID`. |

The scenario presets are the same as the ones in the dashboard.

### Several robots

The last seven scenarios in `--list` run several robots (`robot-01`, `robot-02` and so on) through the same agent. Each robot has its own robot ID, its own permit sequence numbers and its own latch in the agent. Each proposes its own moves and moves only on a PERMIT for its own proposal. The other robot is an obstacle to it, and nobody gives way: the agent judges each robot, it does not coordinate them.

| Scenario | What to expect |
|----------|----------------|
| `two-robots-clear` | Both robots PERMIT on every step. Ends `COMPLETED steps=31 moved=62 robots=2 arrived=2`. |
| `two-robots-person` | A person steps into robot-02's lane before step 4. robot-02 stops with `PERSON_IN_PROTECTIVE_ENVELOPE`; robot-01 arrives. |
| `robot-estop` | An emergency stop for robot-02 only, before step 6. robot-02 stops with `EMERGENCY_LATCHED`; robot-01 arrives. |
| `head-on` | The robots drive toward each other. Each sees the other as an obstacle and stops with `OBSTACLE_IN_PROTECTIVE_ENVELOPE`. Neither arrives. |
| `site-stop` | The site-wide STOP before step 6. Both robots stop with `SITE_STOP_ACTIVE` and nothing moves again. |
| `estop-and-site-stop` | robot-02 is e-stopped before step 6, the site-wide STOP is set before step 10 and cleared before step 20. robot-01 arrives. robot-02 stays `EMERGENCY_LATCHED`. |
| `five-robots-three-stopped` | Five robots in five lanes. A person and an obstacle appear in the lanes of three of them before step 4. Those three stop (`PERSON_IN_PROTECTIVE_ENVELOPE`, `OBSTACLE_IN_PROTECTIVE_ENVELOPE`); the other two arrive (`robots=5 arrived=2`). |

Keys name a robot with `@`: `--keys "0:c@robot-01,0:c@robot-02,6:e@robot-02"`. `x` and `z` are for the whole site and never take `@robot`. In the live screen, `--robot robot-02` makes `p o s e c` act on robot-02. A batch run looks like this:

```bash
sudo ./zg-drive --scenario robot-estop --keys 0:c@robot-01,0:c@robot-02 --operator-gid 3000 --plain --fast --steps 80 --frames 100 | grep -E '^(EVENT|ZG-DRIVE)'
```

```
EVENT step=6 robot-02: emergency stop sent: robot-02 is latched
ZG-DRIVE ROBOT robot-01 arrived=1 moved=31 last_verdict=PERMIT reason=-
ZG-DRIVE ROBOT robot-02 arrived=0 moved=6 last_verdict=STOP_REQUESTED reason=EMERGENCY_LATCHED
ZG-DRIVE RESULT: MAX_STEPS steps=80 moved=37 robots=2 arrived=1 last_verdict=STOP_REQUESTED reason=EMERGENCY_LATCHED
```

One `STEP` line is printed for each robot at each step (`STEP 006 robot=robot-02 ...`). After a run, `cat /dev/zg/status` ends with one `robot id=...` line per robot, so you can see that only robot-02 is latched. An emergency stop that names an unknown robot is refused as a whole and changes nothing.

### The site-wide STOP

There are two kinds of stop. `e` stops the robots it names and nobody else. `x` names no robot and stops all of them, including a robot that registers afterwards. Anyone can press `x`. Only an operator can press `z`, which uses the same group check as `c`: without `--operator-gid`, the agent answers `EPERM` and `site_clears_refused` in `/dev/zg/status` goes up. The two are independent. `z` does not release a robot's own latch, and `c` does not lift the site-wide STOP.

Watch it on five robots, where three are obstructed and two are clear. Set the site-wide STOP at step 30 and clear it at step 50:

```bash
sudo ./zg-drive --scenario five-robots-three-stopped --keys "0:z,0:c@robot-01,0:c@robot-02,0:c@robot-03,0:c@robot-04,0:c@robot-05,30:x,50:z" --operator-gid 3000 --plain --fast --steps 80 --frames 100 | grep -E '^(EVENT|ZG-DRIVE)'
```

Before step 30 only the three obstructed robots are stopped, and the other two keep moving. At step 30 the line `EVENT step=30 SITE-WIDE STOP sent` appears and every robot answers STOP_REQUESTED with `SITE_STOP_ACTIVE` (an obstructed robot shows `PERSON_IN_PROTECTIVE_ENVELOPE,SITE_STOP_ACTIVE`). At step 50 the operator clear lets the two clear robots move again. The three obstructed robots stay stopped, because the person and the obstacle are still there. The last line ends with `site_stop=0`, and `cat /dev/zg/status` shows the counters (`site_stops`, `site_clears`).

### Clearing an emergency stop

A reset with `c` from an operator ends the emergency stop. For example, `--scenario emergency-stop --keys 0:c,12:c --operator-gid 3000` prints `EVENT step=6 emergency stop sent: agent is latched`, six STOP_REQUESTED lines, then `EVENT step=12 operator reset accepted: latch cleared` and the robot continues to the end (`COMPLETED steps=37 moved=31`).

[↑ Back to the table of contents](#table-of-contents)

## 8. Run the scenarios with zg-cli

`zg-cli` is a second, separate way to see the same verdicts. It runs the scenario runner in its own process. It does not talk to `zg-agent`, so the agent does not have to be running. It writes a hash-chained evidence file and can check it and turn it into a report.

Its commands (`./zg-cli --help` prints the same list):

```
run-scenario <scenario-id> [--ticks N] [--out evidence.jsonl]
run-multi <scenario-id|list> [--ticks N]
verify <evidence.jsonl>
replay <evidence.jsonl>
report <evidence.jsonl> [--format md|html|json] [--out file]
```

Its scenario ids are `normal-delivery`, `person-in-path`, `restricted-zone`, `emergency-latched` and `stale-perception`. They are not the same list as the `zg-drive` scenarios. `run-multi` runs the several-robot scenarios (`two-robots-clear`, `two-robots-person`, `robot-estop`, `head-on`, `site-stop`, `estop-and-site-stop`, `five-robots-three-stopped`) and prints `MULTI RESULT: PASS` when every robot ended as expected.

```bash
cd /tmp
./zg-cli run-scenario person-in-path --out /tmp/ev.jsonl
./zg-cli verify /tmp/ev.jsonl
./zg-cli report /tmp/ev.jsonl --format md --out /tmp/report.md
```

The first command ends with:

```
[zg-cli] Evidence written: 3 events → /tmp/ev.jsonl
[zg-cli] Evidence chain: INTACT (3 events)
[zg-cli] Decision summary:
  PERMIT        : 0
  REJECT        : 0
  STOP_REQUESTED: 1
  INDETERMINATE : 0
```

`verify` prints `PASS — chain intact, 3 events verified.` and `report` writes a Markdown file. The report's "Build & Environment" table describes the build host, not the guest, so it can say Windows even when you ran it on QNX.

Copy the files back to Windows. In WSL:

```bash
scp qnxuser@$G:/tmp/ev.jsonl qnxuser@$G:/tmp/report.md /mnt/c/Users/<you>/Desktop/
```

The agent's own evidence file is `/tmp/zg-agent-<id>.jsonl` (the name is in its ready line). You can copy it the same way and run `zg-cli verify` on it on Windows, using the host build from [QUICK_START.md](QUICK_START.md).

[↑ Back to the table of contents](#table-of-contents)

## 9. Forward ports to Windows for Momentics and VNC

`virbr0` exists only inside WSL, so Windows cannot reach `192.168.122.242` directly. Momentics, which runs on Windows, wants an address it can connect to. The way around it is a port forward from WSL.

With WSL2 localhost forwarding on (the default), a port that something listens on at `127.0.0.1` inside WSL is also reachable at `127.0.0.1` on Windows. So you forward the guest's ports to WSL's localhost, and Windows follows. In WSL:

```bash
ssh -N -L 8000:localhost:8000 -L 2222:localhost:22 qnxuser@192.168.122.242
```

This command stays in the foreground and prints nothing while it works. `8000` is the guest's `qconn` port (the one Momentics uses), `2222` is its ssh port. The forward target `localhost` is resolved on the guest. Leave it running and check from Windows PowerShell:

```powershell
Test-NetConnection 127.0.0.1 -Port 8000
```

`TcpTestSucceeded : True` means it works. Then in Momentics add a QNX target with host `127.0.0.1` and port `8000`. ssh from Windows to the guest becomes `ssh -p 2222 qnxuser@127.0.0.1`.

If you would rather not open an ssh session for this, `socat` in WSL does the same job: `socat TCP-LISTEN:8000,fork,reuseaddr TCP:192.168.122.242:8000`.

Two warnings:

- Ports 8000 and 2222 are also what the lighter dev VM of section 10 uses on Windows. If both run, pick other local ports for one of them, for example `-L 8100:localhost:8000`.
- VNC: whether the guest has a display, and on which port, depends on how QEMU was started. Ask the host side: `ss -ltn | grep 59` in WSL lists the VNC listeners (they are usually on 5900 and up). Use the port you find. Do not guess one.

[↑ Back to the table of contents](#table-of-contents)

## 10. The lighter alternative: the dev VM

If you do not have a QSTI guest, this repository can start a small QNX VM for you. It runs under QEMU in WSL and needs no `virbr0`: the guest's `qconn` port is forwarded to `127.0.0.1:8000` and its ssh port to `127.0.0.1:2222` on Windows, so Momentics and ssh work directly. [MOMENTICSIDE.md](MOMENTICSIDE.md) describes it in full.

```powershell
pwsh targets/qnx/momentics/start-vm.ps1 -SshIdent $HOME\.ssh\id_ed25519.pub
pwsh targets/qnx/momentics/start-vm.ps1 -Status
pwsh targets/qnx/momentics/start-vm.ps1 -Stop
pwsh targets/qnx/momentics/start-vm.ps1 -Rebuild
```

The first call builds the image (a few minutes, only the first time) and boots it. It ends with `VM up: qconn on 127.0.0.1:8000, ssh on 127.0.0.1:2222`. `-SshIdent` takes a public key that is installed for `root`, so you can log in without a password. Use `-Rebuild` for a fresh image, `-Stop` to shut it down. To run a second VM next to the first, pass other ports and another image folder, for example `-QconnPort 8100 -SshPort 2322 -ImageDir <empty folder>`.

On this VM you are `root`, so `sudo` is not needed. Windows OpenSSH needs one extra option, because the guest does not offer the MAC algorithms that Windows prefers:

```powershell
ssh -n -p 2222 -oMACs=hmac-sha2-256 -i $HOME\.ssh\id_ed25519 root@127.0.0.1 uname -a
scp -P 2222 -oMACs=hmac-sha2-256 -i $HOME\.ssh\id_ed25519 `
  $env:TEMP\zg-qnx\targets\qnx\agent\zg-agent root@127.0.0.1:/tmp/
```

The first command answers `QNX zgvm 8.0.0 ... x86pc x86_64`. From there the steps are the same as above (copy, `chmod +x`, start the agent, self-test, `zg-drive`), only without `sudo`. Use `slog2info` for the log; `sloginfo` is not installed on this VM.

For the codelabs, `codelabs/run-qnx-lab.ps1` builds, copies and runs a lab on either target:

```powershell
pwsh codelabs/run-qnx-lab.ps1 -Lab 13 -Solution                  # dev VM (the default)
pwsh codelabs/run-qnx-lab.ps1 -Lab 13 -Solution -Target Qsti     # the QSTI guest, through WSL
```

`-Target Qsti` does all the ssh work inside WSL and needs `sshpass` installed there. Its defaults are `qnxuser@192.168.122.242`, password `qnxuser` and the distro `Ubuntu`; change them with `-QstiHost`, `-QstiUser`, `-QstiPassword` and `-QstiDistro`. `-DryRun` writes and prints the script it would run without connecting. The script only touches `/tmp/zg-lab` on the guest.

[↑ Back to the table of contents](#table-of-contents)

## 11. Codelab 13: write the exchange yourself

Everything in section 7 depends on two small pieces of code: the `MsgSend()` exchange with the agent, and the check that lets a PERMIT move the robot once. Lab 13 gives you `zg-drive` with those two functions blanked out and a check program that fails until you have written them. Then you run your own functions in the real `zg-drive`.

- The lab text: [codelabs/13-run-and-drive/README.md](codelabs/13-run-and-drive/README.md)
- All labs: [CODELABS.md](CODELABS.md), and the same material as web pages in `codelabs/site/` or in the dashboard's Labs mode.

[↑ Back to the table of contents](#table-of-contents)

## 12. Troubleshooting

| What you see | Why, and what to do |
|--------------|---------------------|
| `zg-drive: cannot find zg-agent (name_open failed, errno 2)` | The agent is not running, or you run `zg-drive` before it has finished starting. Start it (section 5) and check `cat /dev/zg/status`. |
| `agent is latched: press c`, STOP_REQUESTED with `EMERGENCY_LATCHED` right at the start | The watchdog latched that robot after its last client left, or the self-test left it that way. Press `c` (or start with `--keys 0:c`) with `--operator-gid`. |
| `reset refused: not an operator`, or `EPERM` on a reset | The agent and the client must use the same `--operator-gid`, and the client must run as root with that option so it can join the group. Restart the agent with `--operator-gid 3000` and run `sudo ./zg-drive ... --operator-gid 3000`. |
| `Permission denied` when starting `zg-agent`, `zg-selftest` or `zg-drive` | You forgot `sudo` (on the QSTI guest). |
| `scp: Connection refused`, or ssh `Connection refused` | The guest is not up yet, sshd is not running, or you used the wrong port. On the dev VM check `start-vm.ps1 -Status` and use `-P 2222` with scp (capital P) and `-p 2222` with ssh. |
| `Permission denied (publickey)` on the dev VM | The VM image was built without `-SshIdent`. Rebuild with `start-vm.ps1 -Rebuild -SshIdent <your .pub file>`. |
| Windows ssh: `no matching MAC found` | Add `-oMACs=hmac-sha2-256` to ssh and scp from Windows to the dev VM. From WSL to the QSTI it is not needed. |
| A script stops after its first ssh line, the rest is never run | `ssh` reads standard input and swallowed the rest of the script. Use `ssh -n`, or `ssh ... < /dev/null`, or save the commands in a file and run the file. |
| `mkqnximage` refuses to build the image | Its output folder must be empty. Point `-ImageDir` at a new or empty folder. |
| Cannot reach the guest from WSL, no `virbr0` | libvirt's network is not started. In WSL: `sudo virsh net-start default` (and `sudo virsh net-autostart default` so it comes back). Then look again with `ip addr show virbr0`. |
| `Device or resource busy` or `address already in use` for 8000 or 2222 | Something else already uses the port: a second VM, another forward, or an earlier ssh `-L`. Find it with `Get-NetTCPConnection -LocalPort 8000` and use other local ports. Do not stop a VM you did not start. |
| The terminal is garbled or silent after `zg-drive` crashed or was killed | The terminal is still in raw mode. Type `stty sane` and press Enter, or close the session. `zg-drive` restores the terminal on `q`, Ctrl-C and normal exit. |
| The live screen does not draw, or only plain lines appear | The session has no tty. Use `ssh -t`, or use `--plain --fast` and read the lines. |
| The first run takes a while | The first dev VM boot builds an image and the first `cmake` run compiles everything. Later runs reuse both. |

If something here does not match what you see, run `cat /dev/zg/status` on the guest first. It shows whether the agent is up, whether it is latched, and how many requests, resets and refusals it has seen.

[↑ Back to the table of contents](#table-of-contents)
