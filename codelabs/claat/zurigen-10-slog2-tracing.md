id: zurigen-10-slog2-tracing
title: ZuriGen Lab 10: slog2 logging and kernel tracing
summary: Write structured records to the QNX system logger, read them back, and see how a kernel trace shows the same program in Momentics.
categories: Robotics & Medical, QNX OS
tags: advanced
platforms: QEMU
published: 2026-12-14
featured: false
status: published
authors: Kephotho Solutions
feedback_link: https://github.com/kephothoX/ZuriGen/issues

# ZuriGen Lab 10: slog2 logging and kernel tracing

## Overview
Duration: 3:00

**Goal:** write structured records to the QNX system logger, read them back, and see how a kernel trace shows the same program in Momentics.
**Level:** advanced. **Time:** about 60 minutes. **Runs on:** the QNX 8.0 target (a QEMU VM).
**What you will write:** two functions in `starter/lab10_slog2.cpp`: `open_log` (TODO 1) and `log_record` (TODO 2).
**Files:** `starter/lab10_slog2.cpp` (you edit this), `solution/lab10_slog2.cpp` (peek only when stuck).

### Get the code

Every ZuriGen lab works on a copy of the ZuriGen repository:

```bash
git clone https://github.com/kephothoX/ZuriGen.git
cd ZuriGen
```

This lab's files are in [codelabs/10-slog2-tracing](https://github.com/kephothoX/ZuriGen/tree/main/codelabs/10-slog2-tracing). New to ZuriGen? Start with [Lab 00](https://github.com/kephothoX/ZuriGen/blob/main/codelabs/00-environment/README.md) and the [quick start](https://github.com/kephothoX/ZuriGen/blob/main/QUICK_START.md).

ZuriGen is a simulation: nothing in these labs controls a physical robot.

## Background: slog2 and tracing
Duration: 15:00

**slog2** is the QNX system logger. A program registers a *buffer set* (one or more named ring buffers in shared memory) and writes records with `slog2f`, each with a severity from `SLOG2_SHUTDOWN` down to `SLOG2_DEBUG2`. Anyone can read the records with `slog2info`. `zg-agent` logs its start-up, refused RESETs and watchdog events this way.
Two facts that cost time if you do not know them (both seen on the test VM):
- `slogger2` turns `-` in a buffer set name into `_`. A set registered as `zg-lab10` is listed as `zg_lab10.<pid>`, and `slog2info -b zg-lab10` finds nothing. This lab registers `zg_lab10`.
- Records stay readable after the program exits (the buffer set is listed with the pid as a suffix), and every run adds a new set.
A **kernel trace** is different: it records what the kernel did (thread state changes, message passing, scheduling) with timestamps, and is read in the Momentics System Profiler. The program inserts one user event with `trace_logf` so you can find your own program in a trace.

## Read the program
Duration: 6:00

The program registers a buffer set, writes an INFO, a WARNING and an ERROR record that all contain a token made from its process id, inserts a trace event, and then runs `slog2info -b zg_lab10` itself. It asks again for up to 3 seconds because the logger notices a new buffer set a moment after it is registered. The checks look for the three tokens in the output.

## Run it, with a script or from Momentics
Duration: 12:00

You need a running QNX VM (`targets/qnx/momentics/start-vm.ps1`; build the image with `-SshIdent <your public key>` so the script can log in). This lab is one program, so there is no server to start first.
**With the script.** It builds with the Momentics CMake command, copies `lab10_slog2` to the VM, runs it as root and reads the last line:
```powershell
# your own code (starter/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 10 -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
# the finished program (solution/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 10 -Solution -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
```
**With Momentics.** Import the run configurations once (see `codelabs/momentics/README.md`), build the project, then run `ZG_Lab10_Slog2` from **Run > Run Configurations > C/C++ QNX Application**. For the finished version use the `_Solution` configuration.
The script needs `slog2info` on the target. The test VM image has it (it comes from `/proc/boot`).

## Make it fail, then fix it
Duration: 9:00

The starter registers nothing, so every check fails:
```
[FAIL] slog2 buffer set registered
[FAIL] slog2info lists the zg_lab10 buffer set
[FAIL] the INFO record is in the log
...
ZG-LAB10 FAIL (5 failed check(s))
```
TODO 1: fill a `slog2_buffer_set_config_t` (one buffer named `main`, 8 pages, verbosity `SLOG2_INFO`) and call `slog2_register(&cfg, handles, 0)`; it returns 0 on success. Keep `handles[0]`. TODO 2: call `slog2f(handle, 0, severity, "%s", text)`. Link with `-lslog2` (already set in `codelabs/CMakeLists.txt`).
After that, read the log yourself on the target:
```
slog2info -b zg_lab10
slog2info -S -b zg_lab10      # with the severity name on each line
```

## Trace it with the Momentics System Profiler
Duration: 14:00

This step is documented, not tested: the lab's script cannot drive the Momentics GUI, and it was not clicked through while writing this lab. Follow the QNX Momentics documentation if a menu name differs in your version.
1. Start your QNX VM and connect Momentics to it (the same target connection the `ZG_*` run configurations use).
2. Open the **QNX System Profiler** view (**Window > Show View > Other…** and look under the QNX folder).
3. Start a kernel event trace for the target, run `ZG_Lab10_Slog2_Solution` from its run configuration, then stop the trace.
4. In the trace, look for the `zg_lab10` user event and for the thread states of the process around it.
Kernel tracing needs a kernel that supports it; the target also has a command-line logger, `tracelogger` (run `use tracelogger` on the target for its options). If the trace stays empty, that is a limit of the image, not of your code.

## Done when
Duration: 3:00

`run-qnx-lab.ps1 -Lab 10` (or the Momentics configuration) prints `ZG-LAB10 PASS` for your starter code, and you have looked at a trace of the program in the System Profiler (the second part is on your honour).
