id: zurigen-02-resource-manager
title: ZuriGen Lab 02: A read-only QNX resource manager
summary: Publish supervisor status as a file, /dev/zglab/status, that any program can read and no program can change.
categories: Robotics & Medical, QNX OS
tags: beginner
platforms: QEMU
published: 2026-12-14
featured: false
status: published
authors: Kephotho Solutions
feedback_link: https://github.com/kephothoX/ZuriGen/issues

# ZuriGen Lab 02: A read-only QNX resource manager

## Overview
Duration: 3:00

**Goal:** publish supervisor status as a file, `/dev/zglab/status`, that any program can read
and no program can change.
**Level:** beginner. **Time:** about 60 minutes. **Runs on:** the QNX 8.0 target (a QEMU VM).
**What you will write:** the two handlers in `starter/lab02_status_resmgr.cpp`, `on_open` and `on_read`.
**Files:** `starter/lab02_status_resmgr.cpp` (you edit this), `starter/lab02_check.cpp` (the check, complete),
`solution/lab02_status_resmgr.cpp` (peek only when stuck).

### Get the code

Every ZuriGen lab works on a copy of the ZuriGen repository:

```bash
git clone https://github.com/kephothoX/ZuriGen.git
cd ZuriGen
```

This lab's files are in [codelabs/02-resource-manager](https://github.com/kephothoX/ZuriGen/tree/main/codelabs/02-resource-manager). New to ZuriGen? Start with [Lab 00](https://github.com/kephothoX/ZuriGen/blob/main/codelabs/00-environment/README.md) and the [quick start](https://github.com/kephothoX/ZuriGen/blob/main/QUICK_START.md).

ZuriGen is a simulation: nothing in these labs controls a physical robot.

## Background: what a resource manager is
Duration: 16:00

In QNX, `open("/dev/zglab/status")` doesn't go to a kernel driver. The process manager looks up
which process registered that path and forwards the request to it as a message. That process is a
**resource manager**. It receives `_IO_CONNECT` (open), `_IO_READ`, `_IO_WRITE`, `_IO_CLOSE` and so
on, and answers them. Clients use plain POSIX calls: `cat`, `open()` and `read()` just work.

The resource-manager library handles the protocol. You provide only the handlers whose behaviour differs:

| Call                                          | Role                                               |
| --------------------------------------------- | -------------------------------------------------- |
| `dispatch_create()`                           | creates the channel and dispatch structure         |
| `iofunc_func_init()`                          | fills in a default POSIX handler for every message |
| `iofunc_attr_init(&attr, S_IFCHR \| 0444, …)` | describes the "file": a read-only character device |
| `resmgr_attach(…, "/dev/zglab/status", …)`    | claims the path                                    |
| `dispatch_block()` / `dispatch_handler()`     | receives a message and calls the right handler     |

This is not Linux FUSE. The kernel routes messages straight to the process, and the same
mechanism serves every QNX driver.

## Read the two handlers you will write
Duration: 12:00

- **`on_open`** must reject any open that asks for write access (`_IO_FLAG_WR`) with `EROFS`.
  Mode bits (`0444`) aren't enough on their own, because they don't stop `root`.
- **`on_read`** must use the client's file offset (`ocb->offset`), so `cat` and 3-byte reads both work.
  It takes one snapshot of the text when a client starts at offset 0, so a reader never sees
  half-old, half-new values. It copies bytes to the client with `resmgr_msgwrite()` and reports
  the count with `_IO_SET_READ_NBYTES()`. Returning 0 bytes means end of file.

The setup in `main()` and the status text (`render_status()`) are already written. In the starter,
`on_open` lets writers in and `on_read` returns `ENOSYS`, so the check fails until you write both.
The comments at TODO 1 and TODO 2 list the calls in order.

## Run it, with a script or from Momentics
Duration: 22:00

You need a running QNX VM (`targets/qnx/momentics/start-vm.ps1`; build the image with `-SshIdent <your public key>`
so the script can log in).

**With the script.** It builds with the Momentics CMake command, copies the programs to the VM, starts the
resource manager, runs the check and always stops the resource manager again:

```powershell
# your own code (starter/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 02 -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
# the finished resource manager (solution/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 02 -Solution -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
```

**With Momentics.** Import the run configurations once (see `codelabs/momentics/README.md`), build the project, then in
**Run > Run Configurations > C/C++ QNX Application** run `ZG_Lab02_Status_Resmgr`, and while it runs, `ZG_Lab02_Check`.
For the finished version use the `_Solution` pair. Stop the resource manager from the IDE when you are done.

The check ends like this with the solution (the starter prints `ZG-LAB02 FAIL (6 failed check(s))`):

```
lab02 status
uptime_ms=...
reads=1
writable=no
== Each open gets a fresh snapshot
[PASS] read counter advanced  -- reads 2 -> 3
== Small reads assemble the same text (offset handling)
[PASS] 3-byte reads return a complete status
== Clients cannot change anything
[PASS] open for writing is refused  -- errno=Read-only file system
ZG-LAB02 PASS (0 failed check(s))
```

On the target you can also try `cat /dev/zglab/status` while the resource manager runs. The boot image
used by `pwsh targets/qnx/run-on-target.ps1` contains the solution programs; `evidence/qnx-run/console.log` shows its `ZG-LAB02 PASS`.

## QNX notes
Duration: 4:00

- **Fixed path.** `resmgr_attach` claims `/dev/zglab/status`. If an old copy is still running, stop it first (`slay lab02_status_resmgr` on the target).
- **No special client.** The check uses only `open`, `read`, `write` and `close`. That is the point of a resource manager.

## Compare with the real supervisor
Duration: 3:00

`zg-agent` serves `/dev/zg/status` the same way, at a lower priority than its decision thread.
Its status shows request counters, latency percentiles, deadline misses and watchdog trips.
On the target, run `cat /dev/zg/status`.

## Done when
Duration: 2:00

`run-qnx-lab.ps1 -Lab 02` prints `ZG-LAB02 PASS` for your starter code (or the Momentics check console does), and the endpoint can't be opened for writing.
