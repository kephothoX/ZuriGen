# Lab 11 — Latency and deadlines under CPU load
**Goal:** measure message round-trip time on an idle and a busy machine, report percentiles and count deadline misses.
**Level:** advanced. **Time:** about 60 minutes. **Runs on:** the QNX 8.0 target (a QEMU VM), as root.
**What you will write:** two small functions in `starter/lab11_latency.cpp`: `percentile` (TODO 1) and `count_misses` (TODO 2).
**Files:** `starter/lab11_latency.cpp` (you edit this), `solution/lab11_latency.cpp` (peek only when stuck).
## Background: why percentiles
An average hides the slow cases, and a safety decision is judged by its slow cases. `zg-agent` therefore reports `p50`, `p99` and `max` latency and a **deadline miss** counter in `/dev/zg/status` (`cat /dev/zg/status` on the target). The miss counter increases when a decision takes longer than the configured deadline (5000 microseconds by default).
This lab does the same measurement in miniature. A server thread at priority 50 answers a client thread at priority 30. First the machine is idle; then four busy-loop threads at priority 10 keep the CPUs occupied. Because the client and server both run above the hogs, the loaded numbers should stay close to the idle ones. That is what priorities are for.
## Step 1 — Read the program
It measures 500 round trips twice and prints a `ZG-BENCH` line for each, in microseconds, with `p50`, `p90`, `p99`, `max` and the number of misses over the deadline. The deadline in this lab is 20 ms, much looser than the agent's, because a QEMU VM is a noisy machine and the lab must not fail by chance.
The program first runs your two functions on known numbers, so a wrong implementation is caught before any timing is involved.
## Step 2 — Run it, with a script or from Momentics
You need a running QNX VM (`targets/qnx/momentics/start-vm.ps1`; build the image with `-SshIdent <your public key>` so the script can log in). This lab is one program, so there is no server to start first.
**With the script.** It builds with the Momentics CMake command, copies `lab11_latency` to the VM, runs it as root and reads the last line:
```powershell
# your own code (starter/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 11 -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
# the finished program (solution/)
pwsh codelabs/run-qnx-lab.ps1 -Lab 11 -Solution -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
```
**With Momentics.** Import the run configurations once (see `codelabs/momentics/README.md`), build the project, then run `ZG_Lab11_Latency` from **Run > Run Configurations > C/C++ QNX Application**. For the finished version use the `_Solution` configuration.
## Step 3 — Make it fail, then fix it
The starter's functions return 0. On the test VM it printed:
```
[FAIL] percentile(1..100, 50) is 50
[FAIL] percentile(1..100, 90) is 90
[FAIL] percentile(1..100, 99) is 99
[FAIL] count_misses counts only samples above the deadline
ZG-BENCH idle n=500 rtt_us p50=0.0 p90=0.0 p99=0.0 max=338.6 misses(>20000 us)=0
[FAIL] loaded p99 is positive and below the deadline
ZG-LAB11 FAIL (5 failed check(s))
```
- TODO 1, nearest-rank percentile: with `n` sorted values, the rank is `ceil(p / 100 * n)` and the answer is element `rank - 1`.
- TODO 2: count the samples that are strictly greater than the deadline.
The finished program printed this on the test VM (your numbers will differ; the microsecond values change from run to run):
```
ZG-BENCH idle n=500 rtt_us p50=3.3 p90=46.7 p99=152.6 max=400.6 misses(>20000 us)=0
ZG-BENCH loaded n=500 rtt_us p50=3.3 p90=4.6 p99=9.2 max=140.2 misses(>20000 us)=0
ZG-LAB11 PASS (0 failed check(s))
```
## Step 4 — Think about it
- In the run shown above, the idle `p99` (152.6) was higher than the loaded `p99` (9.2). Occasional slow samples come from the VM, not from your code. That is why the lab asserts a generous deadline and zero misses rather than a tight number.
- Change a hog to priority 40 (above the client at 30) and run again. Predict the result first, then look at the `loaded` line.
## Done when
`run-qnx-lab.ps1 -Lab 11` (or the Momentics configuration, run as root) prints `ZG-LAB11 PASS` for your starter code.