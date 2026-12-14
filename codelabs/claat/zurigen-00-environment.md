id: zurigen-00-environment
title: ZuriGen Lab 00: Prepare the development environment
summary: Confirm every tool the other labs need is installed, then build and test the project once.
categories: Robotics & Medical, Getting Started
tags: beginner
platforms: Windows, Linux
published: 2026-12-14
featured: false
status: published
authors: Kephotho Solutions
feedback_link: https://github.com/kephothoX/ZuriGen/issues

# ZuriGen Lab 00: Prepare the development environment

## Overview
Duration: 3:00

**Goal:** confirm every tool the other labs need is installed, then build and test the project once.
**Level:** newbie. **Time:** about 15 minutes (plus downloads). **Runs on:** the host.
**What you will do:** install the tools, run one script that checks them, and build and test the project once.
There is no code to write in this lab. The script is the starter and the grader.

### Get the code

Every ZuriGen lab works on a copy of the ZuriGen repository:

```bash
git clone https://github.com/kephothoX/ZuriGen.git
cd ZuriGen
```

This lab's files are in [codelabs/00-environment](https://github.com/kephothoX/ZuriGen/tree/main/codelabs/00-environment). New to ZuriGen? Start with [Lab 00](https://github.com/kephothoX/ZuriGen/blob/main/codelabs/00-environment/README.md) and the [quick start](https://github.com/kephothoX/ZuriGen/blob/main/QUICK_START.md).

ZuriGen is a simulation: nothing in these labs controls a physical robot.

## What you need (the declared environment)
Duration: 5:00

| Tool                                     | Used for                | Tested version      |
| ---------------------------------------- | ----------------------- | ------------------- |
| Windows 11                               | host                    | Windows 11 Pro      |
| MSYS2 UCRT64 GCC + Ninja                 | host build and tests    | GCC 16.2.0          |
| CMake ≥ 3.25                             | all builds              | 4.3.1               |
| QNX SDP 8.0 (QNX Everywhere)             | cross-compiling for QNX | SDP 8.0, qcc 12.2.0 |
| WSL2 Ubuntu 24.04 with `qemu-system-x86` | running the QNX target  | QEMU 8.2.2 with KVM |
| (optional) Node.js                       | dashboard UI tests      | any current LTS     |

Install hints:

```powershell
# MSYS2 UCRT64 toolchain (run in an MSYS2 shell)
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
# QEMU inside WSL
wsl -d Ubuntu-24.04 -u root -- apt-get install -y qemu-system-x86
```

Get QNX SDP 8.0 from QNX Everywhere and install it with the QNX Software Center. The scripts look for
it in `%USERPROFILE%\qnx800` or `%USERPROFILE%\qnx800_2`. If yours is elsewhere, set `$env:QNX_BASE`.

## Run the environment check
Duration: 2:00

```powershell
pwsh codelabs/00-environment/check-environment.ps1
```

The script checks each tool and prints `[PASS]` or `[FAIL]` with what it found. For example:

```
[PASS] QNX SDP found (qnxsdp-env.bat)  -- C:\Users\you\qnx800
[PASS] qcc offers gcc_ntox86_64 (QEMU target)
[PASS] KVM available (fast, representative timing)
```

It then configures, builds and tests the host preset. The last line must be `ZG-LAB00 PASS`.

## Understand what you just checked
Duration: 3:00

- **Two builds, one source tree.** The host build (MSYS2 GCC) runs the simulator, tests, dashboard
  and labs 03–06. The QNX build (`qcc`) produces the same portable libraries plus the QNX-only programs.
  The policy code compiled for QNX is exactly the code you tested on the host.
- **`qcc -V` targets.** `gcc_ntox86_64` runs in QEMU on your PC. `gcc_ntoaarch64le` is for a Raspberry Pi 5.
- **KVM.** Without KVM, QEMU emulates every instruction and timings are about 20× slower.
  The latency numbers in this project are only meaningful with KVM, and are still virtualized.

## Build and run on QNX once
Duration: 2:00

```powershell
pwsh targets/qnx/run-on-target.ps1
```

This cross-compiles for QNX 8.0 x86_64, builds a bootable image with `mkqnximage`, boots it under
QEMU and runs every on-target check. It takes about 3–5 minutes. Expect:

```
ZG-SELFTEST RESULT: PASS (111 passed, 0 failed)
ZG-BOOT RESULT: PASS
ON-TARGET RESULT: PASS
```

The serial console is saved to `evidence/qnx-run/console.log`. Labs 01 and 02 are graded from it.

## Troubleshooting
Duration: 3:00

| Symptom                                       | Fix                                                                                                                                                       |
| --------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `g++.exe - broken` or `Entry Point Not Found` | Another program on PATH (for example PostgreSQL) ships older GCC DLLs. Delete the build folder and reconfigure; the build puts MSYS2 first automatically. |
| `QNX SDP 8.0 not found`                       | Set `$env:QNX_BASE` to the folder that contains `qnxsdp-env.bat`.                                                                                         |
| `KVM available` fails                         | Enable virtualization in the BIOS and WSL2. Labs still pass, slowly.                                                                                      |

## Done when
Duration: 2:00

`check-environment.ps1` ends with `ZG-LAB00 PASS`, and `run-on-target.ps1` ends with `ON-TARGET RESULT: PASS`.
