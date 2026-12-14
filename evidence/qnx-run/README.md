# QNX 8.0 on-target run — evidence

> **SIMULATION ONLY — NO PHYSICAL ROBOT IS CONTROLLED.**
> All timings below are from QEMU (virtualized). They are not hardware real-time guarantees.

`console.log` in this folder is the raw serial console from the latest run of:

```powershell
pwsh targets/qnx/run-on-target.ps1
```

## Environment (as executed 2026-12-09)

| Item     | Value                                                                   |
| -------- | ----------------------------------------------------------------------- |
| OS       | QNX 8.0.0 (`uname`: `QNX noname 8.0.0 2026/10/30 x86pc x86_64`)         |
| SDP      | QNX SDP 8.0 (QNX Everywhere), qcc 12.2.0 `gcc_ntox86_64_gpp`            |
| Image    | `mkqnximage --type=qemu --arch=x86_64` (stock image + ZuriGen binaries) |
| Emulator | QEMU 8.2.2 in WSL2 Ubuntu 24.04, **KVM on**, 2 vCPU, 1 GB               |
| Host     | Windows 11, x86_64                                                      |

## What runs on the target

`zg-boot.sh` (auto-run at end of start-up) does the following:

1. Starts `zg-agent`. It registers `/dev/name/local/zg-agent` (`name_attach`) and `/dev/zg/status` (resource manager).
2. Runs `zg-selftest`, which talks to the agent over native `MsgSend`/`MsgReceive`.
3. Stops the agent with SIGTERM and verifies the SHA-256 evidence chain it wrote, using `zg-cli verify` (QNX build).
4. Runs the five host scenarios natively on QNX with `zg-cli run-scenario` and verifies each chain, then the seven several-robot scenarios with `zg-cli run-multi`.
   It also drives the seven several-robot scenarios through the running agent with `zg-drive` and checks each robot's result (`ZG-BOOT drive ...` lines). Three of them are about stops: `site-stop` (the site-wide STOP, every robot ends with `SITE_STOP_ACTIVE` and `site_stop=1`), `estop-and-site-stop` (a robot's own latch survives the site-wide clear) and `five-robots-three-stopped` (only the three obstructed robots stop, the other two arrive).
5. Before all of that, it runs codelab 01 (`lab01_server`/`lab01_client`, native IPC) and codelab 02
   (`lab02_status_resmgr`/`lab02_check`, resource manager). Both print `ZG-LAB0n PASS`.

## Results (latest run)

`ZG-SELFTEST RESULT: PASS (111 passed, 0 failed)` and `ZG-BOOT RESULT: PASS`. The self-test is run with `--forget-after-ms 3000` on both sides, which adds the checks that a silent robot is forgotten.

| Group                         | Checks                                                                                                                                                                                                                                            |
| ----------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Policy over IPC               | clear → PERMIT; person / cart in envelope → STOP_REQUESTED; restricted zone, speed, map bounds, localization, mission, duplicate sequence → REJECT; stale / low-confidence / missing observation → INDETERMINATE                                  |
| Emergency latch               | E-stop latches across retries; cleared only by operator reset. An E-STOP names the robots it applies to and latches only those                                                                                                                  |
| Site-wide STOP                | One message that names no robot stops every robot (`STOP_REQUESTED` with `SITE_STOP_ACTIVE`), including a robot that registers later. Anyone can assert it. Its clear is operator-only: a non-operator and root outside the group get `EPERM`. It is independent of the per-robot latches (15 checks). Status shows `site_stop=0 site_stops=1 site_clears=1 site_clears_refused=1` |
| Several robots                | Registration by ping; separate permit sequences for each robot ID; E-STOP and RESET scoped to the robots they name; unknown or malformed IDs refused with nothing changed; a per-robot watchdog; a full table (16 robots) refuses the next robot and never PERMITs; silent robots are forgotten, latched ones never |
| Malformed input (fail closed) | bad magic, bad version, bad CRC, oversize `payload_len`, 16-byte and 1-byte messages, unknown kind, garbage, non-numeric field, unknown key, duplicate key, truncated payload → all INDETERMINATE + INVALID_REQUEST; agent still alive afterwards |
| Lifecycle                     | disconnect → reconnect; SIGTERM shutdown flushes evidence                                                                                                                                                                                         |
| Watchdog                      | controller silent 800 ms (> 500 ms window) → emergency latch → STOP_REQUESTED; recovers after reset                                                                                                                                               |
| Operator reset (1.2) | agent started with `--operator-gid 3000`. A non-operator child (uid/gid 65534) can assert E-STOP, but its RESET gets `EPERM`. Root outside the group also gets `EPERM`. The latch stays set until the operator resets it. Status shows `resets_refused=2`. |
| Priority isolation | the agent's channel is fixed-priority. Requests from a client at priority 10 and one at 45 are both served at the agent's priority 50 (`serving_prio min=50 max=50`). Before the change they were served at 10 and 45. |
| Resource manager              | `/dev/zg/status` readable; agent reports `sched=SCHED_FIFO prio=50`; open-for-write refused (EROFS) even for root                                                                                                                                 |
| Evidence                      | 5,633-event chain intact; `evidence_dropped=0`                                                                                                                                                                                                    |

### Latency (round trip from `MsgSend` to reply received, client at SCHED_FIFO 45)

Method: 200 warm-up requests, then 2,000 measured PERMIT-path proposals. In the "loaded" run, 4 CPU-hog threads at SCHED_RR 5 saturate both vCPUs.

| Run (release 1.1, quiet host) | p50   | p90    | p99    | max      |
| ----------------------------- | ----- | ------ | ------ | -------- |
| idle                          | 69 µs | 156 µs | 309 µs | 1,124 µs |
| loaded (4 hogs)               | 53 µs | 87 µs  | 219 µs | 340 µs   |

**Deadline misses (> 5 ms): 0. Evidence records dropped: 0.**

The latest run in `console.log` was taken on a busy host: idle p50 148 µs and p99 11.9 ms, loaded p50 139 µs and p99 12.0 ms (2,000 requests each, all answered correctly), with 131 deadline misses counted by the agent. Treat it as the busy-host case described below, not as a replacement for the quiet-host table.

On a **busy** host, with compilers running in WSL alongside QEMU, the same benchmark measured
idle p99 9.7 ms and max 16.6 ms. The guest's virtual CPUs were descheduled by the host. That run
shows why QEMU numbers can't be treated as real-time guarantees; only hardware can show those.

The loaded run is not slower than the idle one. The decision thread pre-empts the lower-priority hogs, which is the priority-isolation behaviour QNX is meant to provide. Expect run-to-run variance of roughly ±50% in p99 under QEMU. Without KVM (software emulation), p50 is about 1.5 ms.

### Measured design trade-off

A 5 ms evidence-logger drain period raised p99 to about 2.4 ms and caused 6 deadline misses. Many small disk writes trap into QEMU's emulated IDE controller. The agent now drains every 20 ms into an 8,192-entry lock-free queue. This gave 0 drops and 0 misses in the same benchmark.

## Known limitations

- Not yet run on hardware. The AArch64 binaries (`build/qnx-aarch64`, Raspberry Pi 5 target) cross-compile but are unexecuted.
- The stock image's console shows unrelated start-up messages (no ACPI MCFG and no PCID under QEMU).
- The agent uses a built-in demo policy (`libs/policy/include/zg/policy/demo_policy.hpp`). It does not load JSON policy on the target.
