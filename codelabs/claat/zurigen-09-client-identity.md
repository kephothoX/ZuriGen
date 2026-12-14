id: zurigen-09-client-identity
title: ZuriGen Lab 09: Who is asking? Client identity and operator authorization
summary: Let only members of an operator group clear a latch, and refuse everyone else with EPERM.
categories: Robotics & Medical, QNX OS
tags: advanced
platforms: QEMU
published: 2026-12-14
featured: false
status: published
authors: Kephotho Solutions
feedback_link: https://github.com/kephothoX/ZuriGen/issues

# ZuriGen Lab 09: Who is asking? Client identity and operator authorization

## Overview
Duration: 3:00

**Goal:** let only members of an operator group clear a latch, and refuse everyone else with `EPERM`.
**Level:** advanced. **Time:** about 60 minutes. **Runs on:** the QNX 8.0 target (a QEMU VM), as root.
**What you will write:** one function in `starter/lab09_identity.cpp`: `is_operator(scoid)` (TODO 1).
**Files:** `starter/lab09_identity.cpp` (you edit this), `solution/lab09_identity.cpp` (peek only when stuck).

### Get the code

Every ZuriGen lab works on a copy of the ZuriGen repository:

```bash
git clone https://github.com/kephothoX/ZuriGen.git
cd ZuriGen
```

This lab's files are in [codelabs/09-client-identity](https://github.com/kephothoX/ZuriGen/tree/main/codelabs/09-client-identity). New to ZuriGen? Start with [Lab 00](https://github.com/kephothoX/ZuriGen/blob/main/codelabs/00-environment/README.md) and the [quick start](https://github.com/kephothoX/ZuriGen/blob/main/QUICK_START.md).

ZuriGen is a simulation: nothing in these labs controls a physical robot.

## Background: the kernel knows who sent a message
Duration: 13:00

Nothing inside a message can be trusted to say who sent it. The kernel can tell you: `MsgReceive` fills in an `_msg_info` whose `scoid` names the sender, and `ConnectClientInfo(scoid, &info, ngroups)` returns that sender's process id, user id, group id and supplementary groups. `zg-agent` asks this for every RESET. Only a process in the operator group may clear an emergency-stop latch. A RESET names the robots it clears (`robots=robot-02`), and only those are cleared. Anyone else gets `MsgError(rcvid, EPERM)`, which makes the client's `MsgSend` fail with `errno == EPERM`. The self-test checks that a non-operator can assert an E-STOP but cannot reset it, and that root without the operator group is refused too. Being root is not the same as being an operator.

## Read the program
Duration: 11:00

The server is a single-threaded loop around `MsgReceive` (the `name_open` handshake is handled the same way as in lab 01). The program forks three clients one after another:
| # | Client | Expected |
| --- | --- | --- |
| 1 | root, with group 3000 (the operator group) added | allowed |
| 2 | user and group 65534, no operator group | `EPERM` |
| 3 | root, with all supplementary groups removed | `EPERM` |
Each child exits 0 when it saw the outcome it expected, and the parent turns that into a check.

## Run it, with a script or from Momentics
Duration: 13:00

You need a running QNX VM (`targets/qnx/momentics/start-vm.ps1`; build the image with `-SshIdent <your public key>` so the script can log in). This lab is one program, so there is no server to start first.
**With the script.** It builds with the Momentics CMake command, copies `lab09_identity` to the VM, runs it as root and reads the last line:
```powershell
# your own code (starter/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 09 -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
# the finished program (solution/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 09 -Solution -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
```
**With Momentics.** Import the run configurations once (see `codelabs/momentics/README.md`), build the project, then run `ZG_Lab09_Identity` from **Run > Run Configurations > C/C++ QNX Application**. For the finished version use the `_Solution` configuration.

## Make it fail, then fix it
Duration: 10:00

The starter's `is_operator` returns true for everybody, which is what a server that never checks looks like. On the test VM it printed:
```
[PASS] name_attach(zg-lab09)
[FAIL] user 65534 is refused with EPERM  -- child exit 20
[FAIL] root without the operator group is refused with EPERM  -- child exit 20
ZG-LAB09 FAIL (2 failed check(s))
```
Write TODO 1: call `ConnectClientInfo(scoid, &ci, __NGROUPS_MAX)`; if it fails, answer false. Otherwise return true when `ci.cred.egid` or any of the first `ci.cred.ngroups` entries of `ci.cred.grouplist` equals the operator group (3000). The finished program prints `ZG-LAB09 PASS`.

## Think about it
Duration: 12:00

- Refusing when the identity cannot be read (`ConnectClientInfo` fails) is the safe default. Compare with `authorize_reset` in `libs/transport`, which `zg-agent` calls.
- In the real agent the operator group id comes from the `--operator-gid` option; without it every RESET is refused.
- Anyone may assert an emergency stop, but it names the robots it is for, and an unknown robot ID refuses the whole message. Why is it safe to leave stopping open to every client? The site-wide STOP is the stop that means "every robot" and names none, and the agent checks who clears it exactly as it checks a reset. Why must clearing it be restricted while asserting it is not?

## Done when
Duration: 2:00

`run-qnx-lab.ps1 -Lab 09` (or the Momentics configuration, run as root) prints `ZG-LAB09 PASS` for your starter code.
