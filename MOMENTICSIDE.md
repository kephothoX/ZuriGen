# Running ZuriGen in Momentics IDE

<!-- nav:start -->
<sub>[Overview](README.md) · [What is ZuriGen?](ZURIGEN.md) · [Quick start](QUICK_START.md) · [Architecture](ARCHITECTURE.md) · [Simulation](SIMULATION.md) · **Momentics IDE** · [Codelabs](CODELABS.md) · [Run on QEMU](HOW_TO_RUN_ON_QEMU.md)</sub>
<!-- nav:end -->

<!-- toc:start -->

## Table of contents

- [1. What you will end up with](#1-what-you-will-end-up-with)
- [2. How the pieces fit together](#2-how-the-pieces-fit-together)
- [3. Why not use a Momentics virtual machine?](#3-why-not-use-a-momentics-virtual-machine)
- [4. Before you start](#4-before-you-start)
  - [What you need installed](#what-you-need-installed)
  - [Check that KVM works in WSL](#check-that-kvm-works-in-wsl)
  - [Where the SDP lives](#where-the-sdp-lives)
- [5. Start the virtual machine](#5-start-the-virtual-machine)
  - [Start it](#start-it)
  - [Check, stop and rebuild it](#check-stop-and-rebuild-it)
  - [Optional: log in over SSH](#optional-log-in-over-ssh)
- [6. Prepare Momentics](#6-prepare-momentics)
  - [Point Momentics at the right SDP](#point-momentics-at-the-right-sdp)
  - [Import ZuriGen](#import-zurigen)
  - [Add the virtual machine as a target](#add-the-virtual-machine-as-a-target)
- [7. Build ZuriGen for the virtual machine](#7-build-zurigen-for-the-virtual-machine)
  - [Choose the target and build](#choose-the-target-and-build)
  - [What a good build looks like](#what-a-good-build-looks-like)
  - [Warnings you can ignore](#warnings-you-can-ignore)
- [8. Create the run configurations](#8-create-the-run-configurations)
  - [Why the Run button alone isn't enough](#why-the-run-button-alone-isnt-enough)
  - [The agent configuration](#the-agent-configuration)
  - [The self-test configuration](#the-self-test-configuration)
  - [If Browse shows only `.exe` files](#if-browse-shows-only-exe-files)
  - [The lab run configurations](#the-lab-run-configurations)
- [9. Run the self-test and read the results](#9-run-the-self-test-and-read-the-results)
  - [Start the agent first](#start-the-agent-first)
  - [What a passing run looks like](#what-a-passing-run-looks-like)
  - [Reading the status block](#reading-the-status-block)
  - [Run it again](#run-it-again)
- [10. Look around on the target](#10-look-around-on-the-target)
  - [The live status file](#the-live-status-file)
  - [The process in Target Navigator](#the-process-in-target-navigator)
  - [Check the evidence with `zg-cli`](#check-the-evidence-with-zg-cli)
  - [Run the scenarios natively](#run-the-scenarios-natively)
- [11. When something goes wrong](#11-when-something-goes-wrong)
  - [Build problems](#build-problems)
  - [Virtual machine problems](#virtual-machine-problems)
  - [Launch problems](#launch-problems)
  - [Where to look when the message isn't enough](#where-to-look-when-the-message-isnt-enough)
- [12. Reference](#12-reference)
  - [Files used in this guide](#files-used-in-this-guide)
  - [`start-vm.ps1` options](#start-vmps1-options)
  - [The three run configurations at a glance](#the-three-run-configurations-at-a-glance)
  - [What to read next](#what-to-read-next)

---

<!-- toc:end -->

This guide walks you through building ZuriGen in QNX Momentics IDE, running it on a QNX 8.0 virtual
machine under QEMU, and reading the results. It is written for someone who has the QNX tools
installed but hasn't used Momentics much. Every step says what to click and what you should see,
and the troubleshooting section collects every problem I hit while setting this up, along with how
to fix it.

If you only want to see ZuriGen run on QNX and don't care about the IDE, there is a shorter route:
`pwsh targets/qnx/run-on-target.ps1` builds everything, boots a VM and runs the full test suite in
one command. It's described in [QUICK_START.md](QUICK_START.md#6-run-it-on-qnx). This guide is for
when you want to work _inside_ Momentics: edit, build, run, look at the target, and repeat. To run the agent and `zg-drive` on a QNX guest under QEMU, see [HOW_TO_RUN_ON_QEMU.md](HOW_TO_RUN_ON_QEMU.md).

Everything here was tried on Windows 11 with QNX SDP 8.0, Momentics IDE 8.0 and Ubuntu 24.04 under
WSL2. The results quoted in this guide come from those runs.

## 1. What you will end up with

By the end of this guide you will have:

- **A QNX 8.0 x86_64 virtual machine** running under QEMU with KVM acceleration inside WSL. Windows
  reaches it on `127.0.0.1`: port 8000 for `qconn` (the service Momentics talks to) and port 2222
  for SSH.
- **ZuriGen imported into Momentics** as a single CMake project, building for that VM with no
  errors.
- **Two run configurations.** `ZG_Agent` starts the safety supervisor on the VM. `ZG_SelfTest`
  runs the acceptance and latency suite against it. A healthy run ends with:

  ```
  ZG-SELFTEST RESULT: PASS (111 passed, 0 failed)
  ```

- **A way to look inside the running system**: the agent's live status file, the evidence it
  writes, and a tool that checks that evidence hasn't been tampered with.

The whole setup takes about an hour the first time, most of it waiting for installers. After that,
starting the VM takes about 20 seconds and a rebuild-and-run cycle takes under a minute.

[↑ Back to the table of contents](#table-of-contents)

## 2. How the pieces fit together

It helps to know what talks to what before you start clicking, because most of the problems in
section 11 come from one piece pointing at the wrong place.

```
 Windows                                         WSL (Ubuntu)
┌───────────────────────────────┐              ┌──────────────────────────────┐
│ Momentics IDE                 │              │ QEMU + KVM                   │
│  ├─ builds ZuriGen with qcc   │              │  └─ QNX 8.0 x86_64 guest     │
│  │  (from the QNX SDP)        │   127.0.0.1  │      ├─ qconn   :8000        │
│  └─ uploads + runs programs ──┼──── :8000 ───┼──►   ├─ sshd    :22  (→2222) │
│     through qconn             │              │      ├─ zg-agent             │
│                               │              │      └─ zg-selftest          │
│ start-vm.ps1 ─────────────────┼── wsl.exe ──►│ qemu-vm.sh                   │
└───────────────────────────────┘              └──────────────────────────────┘
```

**Momentics** compiles ZuriGen on Windows with the QNX compiler, `qcc`, from your SDP. When you run
a program, Momentics copies it to `/tmp` on the target through `qconn` and starts it there. The
program's output comes back to a console tab in Momentics.

**The virtual machine** is a standard image made by QNX's own `mkqnximage` tool, the same tool
Momentics uses when you create a "QNX Virtual Machine Target". The difference is where it runs. On
Windows, Momentics can build these images but can't run them properly (section 3 explains why). So
the image runs in QEMU inside WSL, with its ports forwarded to `127.0.0.1` on Windows. Momentics
then treats it like any other networked QNX target.

**ZuriGen on the target** is two programs, plus a third you'll meet later:

| Program | What it is |
|---|---|
| `zg-agent` | The safety supervisor. It registers the name `zg-agent`, receives movement proposals over QNX native message passing, decides `PERMIT`, `REJECT`, `STOP_REQUESTED` or `INDETERMINATE`, and writes a hash-chained evidence log. It also publishes a live status file at `/dev/zg/status`. |
| `zg-selftest` | A client that connects to the agent and checks its behaviour: 111 checks covering policy decisions, malformed input, operator authentication, the watchdog, several robots on one agent, the site-wide STOP and its operator-only clear, priority handling, and a 2,000-request latency benchmark with and without CPU load. |
| `zg-cli` | The command-line tool. On the target you'll use it to verify evidence files and to run scenarios. |

All three are simulation only. Nothing in ZuriGen drives real hardware.

[↑ Back to the table of contents](#table-of-contents)

## 3. Why not use a Momentics virtual machine?

Momentics has a **QNX Virtual Machine Target** wizard, and it's the obvious thing to try. On
Windows it doesn't work, for three separate reasons, each of which shows up as its own error:

1. **aarch64 images can't be built.** If the wizard creates an `aarch64le` VM, the build stops with
   `Host file 'startup-qemu-virt' not available`. The SDP doesn't include an aarch64 start-up
   program for QEMU's `virt` board, so there's nothing to boot.
2. **x86_64 images build but can't run properly.** QNX's own run script for QEMU says, in a
   comment, that it doesn't know whether Windows will work at all. It expects a Linux network
   bridge called `virbr0`, and QEMU for Windows isn't part of the SDP.
3. **The IP address can't be found.** Momentics finds a VM's address by looking up its MAC
   address in the host's ARP table. Without the bridge, the VM never appears there, and you get
   `Error occurred while finding IP address for vm1 — Cannot parse output`.

Running the same image in WSL avoids all three. WSL2 has KVM, so the guest runs at near-native
speed, and QEMU's user-mode networking forwards the guest's ports to `localhost` without any bridge
or administrator rights. Windows forwards `localhost` ports from WSL automatically.

[↑ Back to the table of contents](#table-of-contents)

## 4. Before you start

### What you need installed

| What | Why | How to check |
|---|---|---|
| **QNX SDP 8.0** with an active licence | The compiler (`qcc`), the target libraries and `mkqnximage` | `C:\Users\<you>\qnx800\qnxsdp-env.bat` exists |
| **QNX Momentics IDE 8.0** | The IDE itself | It starts without a licence error |
| **CMake 3.25 or newer** | ZuriGen's build system | `cmake --version` |
| **Ninja** | Momentics generates Ninja builds for CMake projects | `C:\msys64\ucrt64\bin\ninja.exe` exists, or `ninja --version` works |
| **WSL2 with Ubuntu 24.04** | Runs QEMU | `wsl -l -v` lists `Ubuntu-24.04` with version 2 |
| **QEMU in that Ubuntu** | Runs the QNX guest | `wsl -d Ubuntu-24.04 -- qemu-system-x86_64 --version` |
| **PowerShell 7** (`pwsh`) | Runs the helper script | `pwsh --version` |
| **Windows OpenSSH** (optional) | Logging in to the VM from a terminal | `ssh -V` |

The standard SDP 8.0 installation from QNX Software Center is enough. ZuriGen doesn't need any
extra QNX packages.

If QEMU isn't installed yet, open Ubuntu and run:

```
sudo apt update
sudo apt install qemu-system-x86 qemu-utils
```

If you don't have Ninja, the quickest way is MSYS2: install it from msys2.org, then run
`pacman -S mingw-w64-ucrt-x86_64-ninja` in its terminal. ZuriGen's build looks in
`C:\msys64\ucrt64\bin` on its own, so you don't have to add it to `PATH` for Momentics.

### Check that KVM works in WSL

QEMU is around ten times faster with KVM. Check that it's available:

```
wsl -d Ubuntu-24.04 -- ls -l /dev/kvm
```

If the file exists, you're set. If it doesn't, the VM will still boot using slow emulation (the
helper script falls back on its own and says so), but the latency numbers in section 9 won't mean
much. The usual fix is to turn on "Virtual Machine Platform" in Windows Features and
virtualisation in your PC's firmware settings.

### Where the SDP lives

This guide assumes the SDP is in `C:\Users\<you>\qnx800`, which is where QNX Software Center puts
it by default. ZuriGen's scripts also look in `qnx800_2` and in the folder named by the `QNX_BASE`
environment variable. If yours is somewhere else, set `QNX_BASE` or pass `-Sdp <folder>` to the
scripts.

One thing to watch for: if you ever moved or reinstalled the SDP, Momentics may still remember the
old location. Section 6 shows how to check, and it matters more than it sounds. A stale SDP entry is
behind the most confusing error in this guide, "No binaries".

[↑ Back to the table of contents](#table-of-contents)

## 5. Start the virtual machine

### Start it

From the ZuriGen folder, in PowerShell:

```
pwsh targets/qnx/momentics/start-vm.ps1
```

The first time, the script builds the image in `C:\Users\<you>\zg-momentics-vm`. This takes about
a minute, and you'll see `mkqnximage` print `Generating system partition`, `Generating ifs` and so
on. Then it boots the image in WSL and waits until `qconn` answers. A successful start ends with:

```
== booting the VM in WSL (Ubuntu-24.04)
QNX zgvm 8.0.0 2026/10/30-09:10:05EDT x86pc x86_64
VM up: qconn on 127.0.0.1:8000, ssh on 127.0.0.1:2222
```

The VM keeps running in the background after the script returns. Later starts skip the image
build and take about 20 seconds.

A few details worth knowing:

- **The image is a template.** The script copies the disk image into WSL (`/root/zg-momentics-vm-8000`)
  and boots the copy. Whatever you do on the VM is lost when you restart it, and the template in
  your user folder stays clean. That's intentional: every test run starts from the same state.
- **The guest's console** is written to `/root/zg-momentics-vm-8000/console.log` inside WSL. If
  the VM doesn't come up, that file shows how far it got.
- **The VM stops when WSL shuts down.** While QEMU runs, WSL keeps going in the background, and
  in testing the VM stayed up for hours. It does stop when you run `wsl --shutdown`, update WSL or
  restart Windows. If Momentics suddenly can't reach the target, check the VM first.

### Check, stop and rebuild it

```
pwsh targets/qnx/momentics/start-vm.ps1 -Status     # is it running? shows the last console lines
pwsh targets/qnx/momentics/start-vm.ps1 -Stop       # shut it down
pwsh targets/qnx/momentics/start-vm.ps1 -Rebuild    # make a fresh image, then boot it
```

You only need `-Rebuild` if you want a different image, for example with the SSH key described
below, or after an SDP update.

If something else on your PC already uses port 8000 or 2222, pick other ports:
`-QconnPort 8100 -SshPort 2322`. Use the same port when you add the target to Momentics in
section 6. You can even run two VMs at once on different ports. Each gets its own state folder.

### Optional: log in over SSH

Momentics doesn't need SSH, but a terminal on the target is handy for poking around. The image
allows root SSH only with a key, so rebuild it with your public key:

```
ssh-keygen -t ed25519                     # only if you don't have a key yet
pwsh targets/qnx/momentics/start-vm.ps1 -Rebuild -SshIdent $HOME\.ssh\id_ed25519.pub
ssh -oMACs=hmac-sha2-256 -p 2222 root@127.0.0.1
```

The `-oMACs=hmac-sha2-256` part matters. Without it, Windows' SSH client and the QNX SSH server pick
a message-authentication method that fails with `Corrupted MAC on input`. You can make it permanent
by adding this to `C:\Users\<you>\.ssh\config`:

```
Host qnxvm
    HostName 127.0.0.1
    Port 2222
    User root
    MACs hmac-sha2-256
```

After that, `ssh qnxvm` is enough. `scp` takes the same options, with a capital `-P` for the port.

[↑ Back to the table of contents](#table-of-contents)

## 6. Prepare Momentics

### Point Momentics at the right SDP

Open **Window → Preferences → QNX → SDPs** (on some versions it is under **QNX → SDK**). There
should be exactly one entry, pointing at the folder where your SDP really is, and it should be
the active one. If you see entries for folders that no longer exist, for example an old
`qnx800_2` or `qnx800_3`, remove them. If Momentics won't let you, remove them in QNX Software
Center.

This matters because Momentics ties every QNX build configuration to an SDP. If a build
configuration is tied to an SDP folder that's gone, its toolchain can't start. Strangely, the build
can still succeed, because ZuriGen's build finds the SDP on its own. But Momentics then can't
recognise the programs it built, and every launch fails with "No binaries". The workspace log
(`<workspace>\.metadata\.log`) shows `CreateProcess error=2` and `Failed to determine supported
target platforms` when this is the cause.

### Import ZuriGen

1. **File → Import… → General → Existing Projects into Workspace**, then **Next**.
2. **Select root directory**: the ZuriGen folder.
3. In the project list, tick **only `ZuriGen`**. Untick everything else.
4. Make sure **Search for nested projects** is _off_ and **Copy projects into workspace** is _off_.
5. **Finish**.

The ZuriGen folder contains project files in some of its sub-folders too (`apps/zg-cli`,
`libs/policy`, `targets/qnx/agent` and others). Don't import those. They can't be built on their
own, they overlap the main project, and they add their own launch entries that run on Windows.
If you already imported them, select them in Project Explorer, right-click, **Delete**, and leave
**Delete project contents on disk** _unticked_. Only the workspace entries go. Your files stay.

When you're done, Project Explorer should show `ZuriGen` and nothing else from this repository.

### Add the virtual machine as a target

With the VM running (section 5):

1. **File → New → Other… → QNX → QNX Target**, then **Next**.
2. Choose to add an existing target (not "Create a QNX Virtual Machine Target").
3. **Target name**: anything. Momentics will suggest `127.0.0.1`, which is fine.
4. **Hostname or IP**: `127.0.0.1`. **Port**: `8000` (or whatever you passed as `-QconnPort`).
5. **Finish**.

Open the **Target Navigator** view (Window → Show View → Other… → QNX Targets). The new target
should show as connected and list the VM's processes. You can expand it and see `qconn`, `sshd`,
`devc-pty` and the other system services. If it doesn't connect, check the VM with
`start-vm.ps1 -Status`.

If you previously created a `vm1` target with the VM wizard, delete it, or at least never select
it. Selecting it makes Momentics try to rebuild and start it, which ends in the errors described in
section 3.

[↑ Back to the table of contents](#table-of-contents)

## 7. Build ZuriGen for the virtual machine

### Choose the target and build

Momentics' toolbar has a **launch bar**: a drop-down for the launch configuration, a mode selector
(Run or Debug), and an **on:** drop-down for the target.

1. Set the first drop-down to **ZuriGen**.
2. Set **on:** to **127.0.0.1**.
3. Click the **Build** button (the hammer).

Choosing the target is what makes Momentics pick the right compiler. It asks the target what
processor it has (x86_64) and creates a build configuration named
`cmake.run.qnx.x86_64.8.0.0.127_0_0_1`. The build goes in
`build\cmake.run.qnx.x86_64.8.0.0.127_0_0_1` in the ZuriGen folder. It also makes that
configuration the **active** one, which is what section 8 depends on.

### What a good build looks like

The **Console** view (the "CDT Build Console [ZuriGen]" tab) shows the CMake configure step and
then the compile. The configure step should include these lines:

```
-- QNX SDP environment was not set; using C:/Users/<you>/qnx800
-- qcc was not on PATH; added C:\Users\<you>\qnx800\host\win64\x86_64\usr\bin
-- Using Ninja: C:/msys64/ucrt64/bin/ninja.exe
-- The CXX compiler identification is QCC 12.2.0
-- Build files have been written to: …/build/cmake.run.qnx.x86_64.8.0.0.127_0_0_1
```

The first two lines are ZuriGen's build fixing the environment Momentics starts CMake with.
Momentics runs CMake without `QNX_HOST`, `QNX_TARGET` or `qcc` on `PATH`, and without these fixes
the configure step fails with `The CMAKE_CXX_COMPILER: qcc is not a full path and was not found in
the PATH`. The third line is the same kind of fix for Ninja.

The build then compiles 58 steps and ends with:

```
Build complete (0 errors, …): C:\…\ZuriGen\build\cmake.run.qnx.x86_64.8.0.0.127_0_0_1
```

The programs you'll use are at these paths inside that build folder:

| Program | Path in the build folder |
|---|---|
| `zg-agent` | `targets/qnx/agent/zg-agent` |
| `zg-selftest` | `targets/qnx/client/zg-selftest` |
| `zg-cli` | `apps/zg-cli/zg-cli` |
| the QNX labs | `codelabs/lab01_server`, `codelabs/lab01_client`, `codelabs/lab07_fixed_priority`, … (each also as `<name>_solution`) |

### Warnings you can ignore

You'll see two kinds of warning, and neither means anything is wrong with ZuriGen:

- **`cc: warning - lang-c++ is deprecated`**, once per file. Momentics' own toolchain file tells
  `qcc` to compile C++ with `-lang-c++`, an old spelling `qcc` still accepts. It comes from
  Momentics, not from ZuriGen, and is harmless.
- **`-Wstringop-overflow` and `-Wstringop-overread`**, with long traces through `basic_string`
  and messages like `writing 77 bytes into a region of size 1`. These are false positives. GCC 12,
  compiling the libc++ `std::string` that Momentics' toolchain selects, confuses the small-string
  buffer inside a temporary string with the destination of a copy. Every one of them points at
  ordinary string building, such as `"Event at index " + std::to_string(i) + …`. The same code
  builds with no warnings with ZuriGen's own QNX toolchain and on Windows, and it passes the
  AddressSanitizer and UndefinedBehaviorSanitizer runs on Linux, which would catch a real
  overflow.

[↑ Back to the table of contents](#table-of-contents)

## 8. Create the run configurations

### Why the Run button alone isn't enough

If you press **Run** with ZuriGen selected in the launch bar, Momentics uses a launcher called
"QNX C/C++ Application (auto)". It asks the build configuration for the executables it built,
takes the **first** one, copies it to `/tmp` on the target and runs it. ZuriGen builds 13 programs,
so "the first one" could be a lab exercise rather than the program you want. And when Momentics
can't recognise the executables at all (see section 6), it fails with **No binaries**.

The fix is a run configuration that names the program. You need two of them, one for the agent and
one for the self-test.

### The agent configuration

1. **Run → Run Configurations…**
2. In the list on the left, right-click **C/C++ QNX Application** and choose **New Configuration**.
3. **Name**: `ZG_Agent`.
4. **Main** tab:
   - **Project**: `ZuriGen`.
   - **C/C++ Application**: click **Browse…** or **Search Project…** and choose
     `build/cmake.run.qnx.x86_64.8.0.0.127_0_0_1/targets/qnx/agent/zg-agent`.
   - **Target**: `127.0.0.1`.
5. **Arguments** tab, **Program arguments**:

   ```
   --evidence-dir /tmp --operator-gid 3000
   ```

6. **Apply**.

What the arguments do:

- `--evidence-dir /tmp` tells the agent where to write its evidence log. `/tmp` is also the
  default, but naming it makes the configuration self-explanatory, and you can point it anywhere
  writable.
- `--operator-gid 3000` says that members of POSIX group 3000 are operators. Operators are the
  only clients allowed to clear an emergency latch or the site-wide STOP. **Don't leave this out.** Without it the
  agent refuses every reset, which is deliberate: it fails closed when nobody has been named as
  an operator. The self-test then fails many of its checks, all for that one reason (see section 11).

The agent has more options, all optional:

| Option | Default | Meaning |
|---|---|---|
| `--evidence-dir DIR` | `/tmp` | Where the evidence log goes |
| `--operator-gid G` | none | Group whose members may reset an emergency latch or clear the site-wide STOP |
| `--watchdog-ms N` | 500 | Latch a robot's emergency stop if no request from it arrives for this long |
| `--forget-after-ms N` | 60000 | Forget a silent robot that is not latched after this long (at least twice the watchdog) |
| `--deadline-us N` | 5000 | Count a decision as a deadline miss if it takes longer than this |
| `--rt-prio N` | 50 | The agent's `SCHED_FIFO` priority |

### The self-test configuration

Make a second configuration the same way:

- **Name**: `ZG_SelfTest`.
- **C/C++ Application**: `build/cmake.run.qnx.x86_64.8.0.0.127_0_0_1/targets/qnx/client/zg-selftest`.
- **Target**: `127.0.0.1`.
- **Program arguments**:

  ```
  --bench 2000 --operator-gid 3000
  ```

`--bench 2000` sets the number of requests in each latency benchmark. `--operator-gid 3000` must
match the agent's value. The self-test joins that group so it can check that an operator's reset
is accepted, and it also checks that clients outside the group are refused.

Both configurations now appear in the launch bar's first drop-down.

### If Browse shows only `.exe` files

When you click **Browse…**, Momentics lists the executables it knows about. If every entry ends in
`.exe` (`zg-cli.exe`, `lab04_perception.exe` and so on), it's listing Windows builds of ZuriGen,
not the QNX ones. Momentics recognises executables using the active build configuration, and the
active one is still a Windows configuration. Cancel the dialog, go back to section 7, select
**ZuriGen** with **on: 127.0.0.1**, build once, press **F5** on the project, and try **Browse…**
again. The QNX programs appear without `.exe`.

### The lab run configurations

The labs have their own run configurations, so you don't have to make them by hand. The files are in
`codelabs/momentics/`: one `.launch` file for each QNX lab program, in a "starter" form (your code) and a
`_Solution` form. They use the same target address (`127.0.0.1`) and the same build folder layout as the
`ZG_SelfTest` configuration above.

1. Build the project once (section 7) so the programs exist.
2. Choose **File > Import > Run/Debug > Launch Configurations**.
3. Select the `codelabs/momentics` folder and tick the files you want.
4. Open **Run > Run Configurations > C/C++ QNX Application** to check they're listed.

Labs 01 and 02 need two configurations (a server, then a client or check program). Labs 07 to 11 are single
programs. Labs 07, 09 and 11 need to run as `root`. `codelabs/momentics/README.md` has the full table, and
`pwsh codelabs/momentics/check-launch.ps1` confirms that each file parses and points at a program that exists
in the build folder. That script doesn't start Momentics, so the import itself is only as tested as the
steps above say.

[↑ Back to the table of contents](#table-of-contents)

## 9. Run the self-test and read the results

### Start the agent first

The self-test is a client. It looks up the agent by name, so the agent must already be running.

1. Select **ZG_Agent** in the launch bar and click **Run**. A console tab opens showing:

   ```
   [zg-agent] ready name=zg-agent chid=1 policy=SCHED_FIFO prio=50 watchdog=500ms deadline=5000us evidence=/tmp/zg-agent-….jsonl
   [zg-agent] status resource manager at /dev/zg/status
   ```

   The agent keeps running. Leave that console alone.

2. Select **ZG_SelfTest** and click **Run**. Its output appears in a second console tab, and it
   takes about 15 seconds.

If you run the self-test without the agent, it stops straight away with:

```
[FAIL] name_open(zg-agent)
ZG-SELFTEST RESULT: FAIL (agent not found)
```

### What a passing run looks like

Here is an abridged passing run from the VM described in this guide:

```
ZG-SELFTEST start (SIMULATION ONLY)
[PASS] self-test joins operator group 3000
[PASS] name_open(zg-agent)
client priority 45 SCHED_FIFO: ok
[PASS] reset -> pong
[PASS] health ping -> pong
[PASS] clear corridor -> PERMIT
[PASS] person in path -> STOP_REQUESTED
…
[PASS] non-operator (uid 65534) can assert E-STOP but its RESET is refused (EPERM)
[PASS] root without the operator group is refused (EPERM)
…
[PASS] bad CRC rejected
[PASS] agent still alive after malformed input
…
[PASS] silent controller -> STOP_REQUESTED (watchdog)
ZG-PRIO agent=50 serving min=50 max=50 (clients at 10 and 45)
ZG-BENCH idle n=2000 bad=0 rtt_us p50=38.7 p90=82.8 p99=178.2 max=582.0 mean=52.7
ZG-BENCH loaded n=2000 bad=0 rtt_us p50=33.2 p90=55.4 p99=160.6 max=604.8 mean=41.3
ZG-BENCH cpus=2 hog_threads=4
…
ZG-SELFTEST RESULT: PASS (111 passed, 0 failed)
```

The checks come in groups:

- **Policy decisions.** A clear corridor is permitted. A person or a cart in the robot's path
  stops it. Restricted zones, the speed limit and the map edge are rejected. Stale, missing or
  low-confidence perception is `INDETERMINATE`, because the agent won't permit movement it can't
  justify.
- **The emergency latch.** Once an E-STOP is asserted for a robot, every proposal from that robot gets `STOP_REQUESTED` until
  an operator resets the latch. An E-STOP and a reset name the robots they apply to and change only those. Any client may assert an E-STOP. A reset from a client outside the
  operator group is refused with `EPERM`, and that includes root.
- **Malformed input.** Bad magic numbers, versions, CRCs, sizes, keys and payloads are all
  rejected as `INVALID_REQUEST`, and the agent keeps running afterwards.
- **The watchdog.** The self-test goes silent for 800 ms. The agent's 500 ms watchdog latches the
  emergency stop for that robot. It is per robot: a second robot that keeps talking is not latched.
- **The site-wide STOP.** One message names no robot and stops every robot: every decision becomes `STOP_REQUESTED` with `SITE_STOP_ACTIVE`, including for a robot that registers afterwards. Any client may assert it. Clearing it is checked like a reset, so a client outside the operator group (root included) gets `EPERM`. Neither the site-wide STOP nor a robot's own latch clears the other.
- **Several robots.** Separate permit sequences for each robot ID, an E-STOP that latches only the
  robots it names, refused requests for unknown robots, a table of 16 robots that refuses the 17th
  with `INDETERMINATE` and never `PERMIT`. These checks need `--operator-gid`.
- **Priority.** Clients at priorities 10 and 45 send requests. Every decision runs at the agent's
  own priority, 50, whatever the client's priority is. The agent's channel uses fixed priority
  rather than QNX's default priority inheritance, so a low-priority client can't slow a safety
  decision down.
- **Latency.** 2,000 round trips with the CPUs idle, then 2,000 more with four threads keeping
  both CPUs busy. `bad=0` means every request got the expected answer. The numbers are round-trip
  times in microseconds as seen by the client.

Your latency numbers will differ from these. They depend on your PC, on what else is running,
and on whether KVM is available. On this setup the 99th percentile stayed under 200 µs both
idle and loaded. The agent counts any decision that takes longer than its 5 ms deadline, and it
reported none.

### Reading the status block

Near the end, the self-test prints the agent's status file:

```
---- /dev/zg/status ----
zg-agent version=1.3.0 simulation_only=1
uptime_ms=21232
sched=SCHED_FIFO prio=50
requests=4467 permit=4426 reject=26 stop=7 indeterminate=14
malformed=… pings=… disconnects=…
latched=0 watchdog_armed=1 watchdog_ms=500 watchdog_trips=1
deadline_us=5000 deadline_misses=0
operator_gid=3000 resets_allowed=8 resets_refused=2
site_stop=0 site_stops=… site_clears=… site_clears_refused=…
serving_prio last=50 min=50 max=50
latency_ns p50=… p99=… max=… samples=4096
evidence_path=/tmp/zg-agent-….jsonl evidence_written=… evidence_dropped=0
robots=2 capacity=16 forget_after_ms=60000 refused_table_full=2 refused_other=5 forgotten=0
robot id=robot-1 latched=0 armed=0 last_seq=… requests=… permit=… reject=… stop=… indeterminate=… watchdog_trips=1 idle_ms=…
robot id=… (one line for each robot the agent knows)
------------------------
```

This block is the quickest way to diagnose a bad run. The lines to look at first:

- **`operator_gid`** must be `3000`. If it says `none`, the agent didn't get its arguments.
- **`resets_refused`** should be small (the self-test deliberately sends two refused resets). If
  it's large and `resets_allowed=0`, resets aren't working, which again usually means
  `operator_gid=none`.
- **`latched`** tells you whether an emergency stop is set right now for any robot. The `robot id=` lines say which.
- **`site_stop`** is `1` while the site-wide STOP is in force, and it stops every robot. It is separate from `latched`. `site_clears_refused` counts attempts to clear it from outside the operator group (these get `EPERM`, like a refused reset).
- **`robots`** and **`capacity`** tell you how many robots the agent holds and how many fit. `refused_table_full` counts proposals from a robot that did not fit; they got `INDETERMINATE`, never `PERMIT`.
- **`deadline_misses`** and **`evidence_dropped`** should both be `0`.
- **`serving_prio min=50 max=50`** confirms that every decision ran at priority 50.

The numbers on the status lines are cumulative for the agent's lifetime. If you run the self-test
twice against the same agent, they keep counting up.

### Run it again

To run again with a clean agent, stop the old agent first. Click the red **Terminate** button on
the `ZG_Agent` console, then run `ZG_Agent` and `ZG_SelfTest` again. You can't start a second agent
while the first one is running, because the name `zg-agent` is already registered.

You can also run `ZG_SelfTest` again without restarting the agent. It resets the latches at the start
of its run, so it works with a fresh agent or with one left running. The table of robots fills up with the
self-test's own robot IDs, so the agent's `forgotten` count goes up as silent ones are dropped.

[↑ Back to the table of contents](#table-of-contents)

## 10. Look around on the target

### The live status file

While the agent runs, `/dev/zg/status` always shows its current state. It's served by the agent
itself, as a small QNX resource manager, so reading it is a message to the agent rather than a
disk read. In Momentics, the **Target File System Navigator** view lets you browse the target's
files: expand **127.0.0.1** and go to `/dev/zg/`. With SSH (section 5) it's one command:

```
cat /dev/zg/status
```

The file is read-only. Writing to it fails, and the self-test checks that.

### The process in Target Navigator

In the **Target Navigator** view, expand **127.0.0.1** and find `zg-agent` in the process list.
Selecting it shows its threads with their priorities, scheduling policies and states. A thread
that is waiting for the next request shows the `RECEIVE` state: it is blocked on the agent's
channel until a client sends a message. That's QNX message passing at work. Nothing in the
request path polls.

### Check the evidence with `zg-cli`

The agent writes every decision to a JSON Lines file in its evidence folder, here
`/tmp/zg-agent-<time>-<pid>.jsonl`. Each record includes the hash of the one before it, so changing,
removing or reordering any record breaks the chain. `zg-cli verify` checks the chain.

To run it from Momentics, make a third run configuration, `ZG_Verify`, for
`build/cmake.run.qnx.x86_64.8.0.0.127_0_0_1/apps/zg-cli/zg-cli`, with these program arguments:

```
verify /tmp/zg-agent-<time>-<pid>.jsonl
```

Take the file name from the `evidence=` part of the agent's "ready" line, or from
`evidence_path=` in the status file. Stop the agent first, so it flushes the last records. Over
SSH it's:

```
slay -s TERM zg-agent
zg-cli verify /tmp/zg-agent-*.jsonl
```

A good result looks like this:

```
[zg-cli] Verifying: /tmp/zg-agent-1797110224-712726.jsonl
[zg-cli] PASS — chain intact, 4490 events verified.
```

### Run the scenarios natively

`zg-cli` can also run ZuriGen's built-in scenarios on the target, with the same code the Windows
build runs:

```
zg-cli run-scenario person-in-path --ticks 5 --out /tmp/pip.jsonl
zg-cli verify /tmp/pip.jsonl
```

The scenarios are `normal-delivery`, `person-in-path`, `restricted-zone`, `emergency-latched` and
`stale-perception`. Each writes its own evidence file, which `zg-cli verify` should report as
intact. In Momentics, put the same arguments in a `zg-cli` run configuration.

[↑ Back to the table of contents](#table-of-contents)

## 11. When something goes wrong

The problems below are roughly in the order you'd meet them. Most have a clear message, and the
messages are quoted so you can search this page for them.

### Build problems

| What you see | Why | What to do |
|---|---|---|
| `The CMAKE_CXX_COMPILER: qcc is not a full path and was not found in the PATH` | Momentics started CMake without the SDP on `PATH`. | Current ZuriGen fixes this itself. If you still see it, your copy is older, or the SDP isn't in any folder ZuriGen looks in: set `QNX_BASE` to the SDP folder and restart Momentics. |
| `cc: The QNX_HOST/QNX_TARGET environment variables must be set` | Same cause, one step later. | Same fix. |
| `unable to find a build program corresponding to "Ninja"` | Ninja isn't installed, or isn't in `C:\msys64`. | Install Ninja (section 4), or add its folder to the system `PATH` and restart Momentics. |
| `ninja: error: loading 'build.ninja'` | The configure step failed, so there's nothing to build. | Scroll up to the first CMake error and fix that. |
| An error about `hospital_map.hpp` or a missing library in a sub-folder project | A sub-folder such as `apps/zg-cli` was imported as its own project. | Delete that project from the workspace (not from disk) and build `ZuriGen` (section 6). |
| Hundreds of `-Wstringop-overflow` warnings | GCC 12 false positives with libc++. | Ignore them (section 7). |

### Virtual machine problems

| What you see | Why | What to do |
|---|---|---|
| `Host file 'startup-qemu-virt' not available` | Momentics tried to build an aarch64 VM. | Use the x86_64 VM from section 5. Delete the `vm1` target, or never select it. |
| `Error occurred while finding IP address for vm1 — Cannot parse output` | Momentics can't run VMs on Windows (section 3). | Click **Yes** to stop it trying, stop `vm1`, and use the `127.0.0.1` target instead. |
| `start-vm.ps1` says `mkqnximage failed` and `mkqnximage` mentions `--force` | The image folder isn't empty and isn't an existing image. `mkqnximage` won't build into a folder with other files in it. | Use an empty folder for `-ImageDir`, or delete the stray files. |
| `VM did not finish booting` | QEMU failed to start or the guest crashed. | The script prints QEMU's messages and the last console lines. Check that QEMU is installed in WSL. |
| `no /dev/kvm: using slow emulation` | KVM isn't available in WSL. | Section 4. The VM works, just slowly. |
| The target shows as disconnected in Momentics | The VM stopped, usually because WSL shut down. | `start-vm.ps1 -Status`, then start it again. |
| `ssh: … Corrupted MAC on input` | Windows OpenSSH and the QNX SSH server disagree on the MAC. | Add `-oMACs=hmac-sha2-256` (section 5). |
| `Permission denied (publickey)` for root | The image was built without your key. | Rebuild with `-SshIdent` (section 5). |
| `bind: Address already in use`, or the VM starts but Momentics reaches something else | Another program uses port 8000 or 2222. | Use `-QconnPort` and `-SshPort`, and change the target's port to match. |

### Launch problems

| What you see | Why | What to do |
|---|---|---|
| `Launching ZuriGen has encountered a problem: No binaries` | The launch bar's automatic launcher found no executables. Either the build configuration is tied to a missing SDP, or the active configuration is a Windows one. | Fix the SDP list (section 6), build with **on: 127.0.0.1** (section 7), and use the run configurations from section 8. |
| `CreateProcess error=2` and `Failed to determine supported target platforms` in `.metadata\.log` | A build configuration points at an SDP folder that no longer exists. | Section 6. Then close Momentics, delete `build\cmake.run.qnx.x86_64.8.0.0.127_0_0_1` and build again, so the configuration is recreated. |
| **Browse…** lists only `.exe` files | The active build configuration is a Windows one. | Section 8, "If Browse shows only `.exe` files". |
| `[FAIL] name_open(zg-agent)` … `RESULT: FAIL (agent not found)` | The agent isn't running. | Run `ZG_Agent` first (section 9). |
| `[FAIL] reset -> pong` and about 20 failures with `verdict=STOP_REQUESTED` | The agent has no operator group (`operator_gid=none` in the status block), so it refuses every reset, and the latch stays set. | Put `--evidence-dir /tmp --operator-gid 3000` in **Program arguments** on `ZG_Agent`'s **Arguments** tab, terminate the old agent, and start it again. |
| `[FAIL] self-test joins operator group 3000` | The self-test isn't running as root, so it can't join the group. | Programs launched through `qconn` run as root on this image. If you changed that, run the self-test as root. |
| `ZG-BENCH … bad=2200` | Every benchmark request got the wrong answer, almost always because the latch is set and can't be reset. | Same as the `reset -> pong` row. |
| The agent exits straight away when you run it a second time | The first agent is still running and holds the name `zg-agent`, so registering the name (`name_attach`) fails. | Terminate the first one (red button on its console, or `slay zg-agent` over SSH). |

### Where to look when the message isn't enough

- **Momentics' own log**: `<workspace>\.metadata\.log`. Momentics often shows a short message in
  a dialog and puts the real cause here, sometimes with a stack trace.
- **The VM's console**: `wsl -d Ubuntu-24.04 -u root -- tail -50 /root/zg-momentics-vm-8000/console.log`.
- **The agent's state**: `/dev/zg/status`, as in section 9.
- **The system log on the target**: `slog2info | grep zg-agent` over SSH. The agent also writes
  its messages to the QNX system log, including the reason when it fails to start.

[↑ Back to the table of contents](#table-of-contents)

## 12. Reference

### Files used in this guide

| File | Purpose |
|---|---|
| `targets/qnx/momentics/start-vm.ps1` | Builds the VM image (first time only) and starts, stops or reports on the VM. |
| `targets/qnx/momentics/qemu-vm.sh` | The part that runs inside WSL: copies the image, starts QEMU with the port forwards, waits for `qconn`. |
| `CMakeLists.txt` (top of the file) | Finds the SDP, `qcc` and Ninja when Momentics doesn't provide them. |
| `targets/qnx/agent/src/main.cpp` | `zg-agent`. |
| `targets/qnx/client/src/main.cpp` | `zg-selftest`. |
| `targets/qnx/run-on-target.ps1` | The one-command route without Momentics. |

### `start-vm.ps1` options

| Option | Default | Meaning |
|---|---|---|
| `-ImageDir DIR` | `%USERPROFILE%\zg-momentics-vm` | Where the image template is built and kept |
| `-QconnPort N` | `8000` | Windows port forwarded to the guest's `qconn` |
| `-SshPort N` | `2222` | Windows port forwarded to the guest's SSH server |
| `-SshIdent FILE` | `none` | Public key allowed to log in as root (used when building the image) |
| `-Rebuild` | | Build a fresh image before starting |
| `-Status` | | Report whether the VM is running |
| `-Stop` | | Stop the VM |
| `-Sdp DIR` | auto-detected | The SDP folder |
| `-Distro NAME` | `Ubuntu-24.04` | The WSL distribution that runs QEMU |

### The three run configurations at a glance

| Name | Program (inside `build/cmake.run.qnx.x86_64.8.0.0.127_0_0_1/`) | Program arguments |
|---|---|---|
| `ZG_Agent` | `targets/qnx/agent/zg-agent` | `--evidence-dir /tmp --operator-gid 3000` |
| `ZG_SelfTest` | `targets/qnx/client/zg-selftest` | `--bench 2000 --operator-gid 3000` |
| `ZG_Verify` | `apps/zg-cli/zg-cli` | `verify /tmp/zg-agent-<time>-<pid>.jsonl` |

All three use project `ZuriGen` and target `127.0.0.1`. Run `ZG_Agent` first and leave it running.

### What to read next

- [ZURIGEN.md](ZURIGEN.md) explains what ZuriGen decides and why: the policy, the evidence chain,
  and how the agent uses QNX.
- [QUICK_START.md](QUICK_START.md) covers the Windows build, the dashboard, the command line and the
  labs, and [CODELABS.md](CODELABS.md) has the curriculum: QNX message passing, resource managers, priorities, timers, client identity, logging and latency, step by step.

[↑ Back to the table of contents](#table-of-contents)
