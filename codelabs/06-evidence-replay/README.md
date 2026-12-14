# Lab 06 — Evidence integrity and replay

**Goal:** understand the SHA-256 hash chain behind ZuriGen's evidence files: what tampering it
detects, where it reports the break, and what it can't detect.
**Level:** intermediate. **Time:** about 45 minutes. **Runs on:** the host. The QNX agent writes the same format,
and `zg-cli verify` checks it on the target.
**What you will write:** the `write_lines()` helper in `starter/lab06_evidence.cpp`. The tamper checks use it to
write damaged copies of a chain.
**Files:** `starter/lab06_evidence.cpp` (you edit this), `solution/lab06_evidence.cpp` (peek only when stuck).

## Background

Each evidence record is one line of canonical JSON, with keys sorted and no extra whitespace, so
hashing is deterministic. Each record carries two hashes:

```
previous_event_hash = event_hash of the record before it (64 zeros for the first record)
event_hash          = SHA-256(this record serialized without its event_hash field)
```

Changing any byte changes that record's hash. Every later record still points at the old hash,
so the verifier finds the **first** record that doesn't fit.

Correlation IDs (`action_id`, `decision_id`, `robot_id`, `mission_id`) link a proposal to its
decision and execution. Reports are built only from a chain that verifies.

## Step 1 — Build and run the starter

```powershell
cmake --build --preset host-release --target lab06_evidence
.\build\host-release\codelabs\lab06_evidence.exe
```

It ends with `ZG-LAB06 FAIL`. The hash and the untouched chain pass, but `write_lines()` writes nothing, so
the tampered copies do not exist and the verifier cannot find the breaks you expect.

## Step 2 — Write write_lines()

In `starter/lab06_evidence.cpp`, replace the empty body: open the file with `std::ofstream` and
`std::ios::trunc`, and write each line followed by `'\n'`. Rebuild and run; the four tamper checks should now pass.

## Step 3 — Read the tamper results

The program writes a 5-record chain, verifies it, and then damages **copies** of it:

```
[PASS] modified verdict in record 3 -> broken at index 2  -- ... wrong event_hash (possible tampering)
[PASS] deleted record 2 -> broken at index 1              -- ... wrong previous_event_hash
[PASS] swapped records 4 and 5 -> broken at index 3       -- ... wrong previous_event_hash
[PASS] truncated last record -> broken at index 4         -- ... failed is_valid() check
```

## Step 4 — Know the limit

The last part of the program removes the **last** record. The shorter file still verifies, because nothing after it points
at the missing hash. Someone who can rewrite the whole file can also recompute every hash. That is
why ZuriGen calls the chain **tamper-evident, not tamper-proof**. A deployment would anchor the latest
hash outside the machine, for example in a signed log or a second system.

## Step 5 — Replay a recorded scenario

```powershell
$cli = ".\build\host-release\apps\zg-cli\zg-cli.exe"
& $cli run-scenario person-in-path --ticks 5 --out $env:TEMP\lab06.jsonl
& $cli verify $env:TEMP\lab06.jsonl
& $cli replay $env:TEMP\lab06.jsonl
& $cli report $env:TEMP\lab06.jsonl --format html --out $env:TEMP\lab06.html
```

`replay` re-runs the deterministic scenario and compares verdicts and reason codes with the recording.
The dashboard's **Replay check** does the same for an interactive session, including every fault you injected.

## Check your work

```powershell
pwsh codelabs/assess.ps1                # grades your starter code
pwsh codelabs/assess.ps1 -Solutions     # grades the shipped solution
```

## Done when

Your starter ends with `ZG-LAB06 PASS`, and `zg-cli verify` and `zg-cli replay` both pass on your recording. The unmodified starter ends with `ZG-LAB06 FAIL`.
