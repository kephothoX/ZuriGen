# Lab 07 — Fixed-priority channels
**Goal:** make a server run at its own priority no matter who calls it, and measure that it does.
**Level:** intermediate. **Time:** about 45 minutes. **Runs on:** the QNX 8.0 target (a QEMU VM).
**What you will write:** one line in `starter/lab07_fixed_priority.cpp`: the flags passed to `ChannelCreate` (TODO 1).
**Files:** `starter/lab07_fixed_priority.cpp` (you edit this), `solution/lab07_fixed_priority.cpp` (peek only when stuck).
## Background: priority inheritance
In QNX a client that calls `MsgSend` blocks until the server replies. By default the server thread that receives the message runs at the client's priority while it handles it. That keeps a low-priority client from being served ahead of important work, but it also means a server's latency depends on who is asking.
The channel flag `_NTO_CHF_FIXED_PRIORITY` switches that off: the server thread keeps the priority it already has. `zg-agent` creates its channel with this flag, so every safety decision runs at priority 50 whether the caller runs at 10 or at 45. The `ZG-PRIO` lines of the self-test check exactly that.
## Step 1 — Read the program
The program runs a server thread (SCHED_FIFO, priority 50) and a client thread (SCHED_FIFO, priority 10) in one process. The client sends five messages. For each one the server asks the kernel, with `SchedGet`, which priority it is running at right now, and sends the number back. The program prints the five numbers and checks that all of them are 50.
Setting SCHED_FIFO priorities needs root, which is what the VM login and the script use.
## Step 2 — Run it, with a script or from Momentics
You need a running QNX VM (`targets/qnx/momentics/start-vm.ps1`; build the image with `-SshIdent <your public key>` so the script can log in). This lab is one program, so there is no server to start first.
**With the script.** It builds with the Momentics CMake command, copies `lab07_fixed_priority` to the VM, runs it as root and reads the last line:
```powershell
# your own code (starter/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 07 -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
# the finished program (solution/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 07 -Solution -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
```
**With Momentics.** Import the run configurations once (see `codelabs/momentics/README.md`), build the project, then run `ZG_Lab07_Fixed_Priority` from **Run > Run Configurations > C/C++ QNX Application**. For the finished version use the `_Solution` configuration.
## Step 3 — Make it fail, then fix it
Run the starter first. On the test VM it printed:
```
serving priorities: 10 10 10 10 10
[FAIL] every decision ran at the server's own priority, not the client's  -- client=10 server=50
ZG-LAB07 FAIL (1 failed check(s))
```
The server ran at the client's priority, 10. Now do TODO 1: pass `_NTO_CHF_FIXED_PRIORITY` to `ChannelCreate`. The program then prints `serving priorities: 50 50 50 50 50` and `ZG-LAB07 PASS`.
## Step 4 — Think about it
- Fixed priority is a trade-off. With inheritance off, the server no longer speeds up for an urgent client. `zg-agent` uses the fixed priority so that its decision time does not depend on who the caller is.
- Compare with `targets/qnx/agent/src/main.cpp`, where `ChannelCreate(_NTO_CHF_FIXED_PRIORITY | …)` is followed by `name_attach`.
## Done when
`run-qnx-lab.ps1 -Lab 07` (or the Momentics configuration) prints `ZG-LAB07 PASS` for your starter code.