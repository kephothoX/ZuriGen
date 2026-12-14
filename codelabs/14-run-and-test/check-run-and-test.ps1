# ---------------------------------------------------------------------------
# check-run-and-test.ps1 -- the checker for Lab 14 "Run and test ZuriGen".
#
#   pwsh codelabs/14-run-and-test/check-run-and-test.ps1
#
# It looks at what you produced while following the lab; it doesn't build or
# run anything itself.  Each check prints [PASS] or [FAIL] with a hint, and the
# last line is "ZG-LAB14 PASS" only when every required check passes.
#
#   1. the build exists           (zg-cli, zg-dashboard, the test programs)
#   2. the full test suite passed (ctest's own log of the last run)
#   3. your scenario evidence     codelabs/14-run-and-test/work/person.jsonl:
#                                 exists, verifies, and contains a STOP
#   4. your report                codelabs/14-run-and-test/work/person.html
#   Optional (reported, never required): the QNX run in evidence/qnx-run/console.log
#
# -SkipBuild is accepted for codelabs/assess.ps1 and ignored: nothing is built.
# SIMULATION ONLY.
# ---------------------------------------------------------------------------
param([switch]$SkipBuild, [string]$BuildDir = '')

$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $BuildDir) { $BuildDir = Join-Path $root 'build\host-release' }
$work = Join-Path $PSScriptRoot 'work'
$failed = 0

function Check([string]$name, [bool]$ok, [string]$hint) {
    if ($ok) { Write-Host "[PASS] $name" }
    else     { Write-Host "[FAIL] $name"; Write-Host "       hint: $hint"; $script:failed++ }
}
function Find-Exe([string]$rel) {
    foreach ($p in @("$rel.exe", $rel)) {
        $full = Join-Path $BuildDir $p
        if (Test-Path $full) { return $full }
    }
    return $null
}

Write-Host 'ZG-LAB14 checking your run of ZuriGen (SIMULATION ONLY)'

# 1. The build
$cli  = Find-Exe 'apps\zg-cli\zg-cli'
$dash = Find-Exe 'apps\zg-dashboard\zg-dashboard'
Check 'the build exists (zg-cli and zg-dashboard)' ($null -ne $cli -and $null -ne $dash) `
      'run "cmake --preset host-release" then "cmake --build --preset host-release" (step 4)'

# 2. The tests: ctest writes Testing/Temporary/LastTest.log on every run.
$log    = Join-Path $BuildDir 'Testing\Temporary\LastTest.log'
$failed_log = Join-Path $BuildDir 'Testing\Temporary\LastTestsFailed.log'
$passedCount = 0; $failedCount = 0; $finished = $false
if (Test-Path $log) {
    $text = Get-Content $log -Raw
    $passedCount = ([regex]::Matches($text, 'Test Passed')).Count
    $failedCount = ([regex]::Matches($text, 'Test Failed')).Count
    $finished    = $text -match 'End testing'
    # A LastTestsFailed.log newer than LastTest.log means the last run had failures.
    if ((Test-Path $failed_log) -and (Get-Item $failed_log).LastWriteTime -ge (Get-Item $log).LastWriteTime) {
        $failedCount = [Math]::Max($failedCount, 1)
    }
}
Check "the full test suite ran and passed ($passedCount passed, $failedCount failed)" `
      ($finished -and $failedCount -eq 0 -and $passedCount -ge 200) `
      'run "ctest --test-dir build/host-release" with no -R filter, and fix any failures first (step 5)'

# 3. Your scenario evidence
$ev = Join-Path $work 'person.jsonl'
$verified = $false; $hasStop = $false
if ((Test-Path $ev) -and $cli) {
    & $cli verify $ev *> $null
    $verified = ($LASTEXITCODE -eq 0)
    $hasStop  = [bool](Select-String -Path $ev -Pattern 'STOP_REQUESTED' -List -Quiet)
}
Check 'work\person.jsonl exists' (Test-Path $ev) `
      'run the person-in-path scenario with --out codelabs\14-run-and-test\work\person.jsonl (step 7)'
Check 'its evidence chain verifies' $verified 'run "zg-cli verify" on it; if it fails, run the scenario again (step 7)'
Check 'it records a STOP for the person in the path' $hasStop `
      'make sure you ran the person-in-path scenario, not another one (step 7)'

# 4. Your report
$rep = Join-Path $work 'person.html'
Check 'work\person.html report exists' ((Test-Path $rep) -and (Get-Item $rep -ErrorAction SilentlyContinue).Length -gt 0) `
      'run "zg-cli report ... --format html --out codelabs\14-run-and-test\work\person.html" (step 7)'

# Optional: QNX
$console = Join-Path $root 'evidence\qnx-run\console.log'
if ((Test-Path $console) -and (Select-String -Path $console -Pattern 'ZG-BOOT RESULT: PASS' -Quiet)) {
    Write-Host '[info] QNX: evidence\qnx-run\console.log shows ZG-BOOT RESULT: PASS (optional step 8 done)'
} else {
    Write-Host '[info] QNX: not run yet. Step 8 is optional, so this does not count against you.'
}

if ($failed -eq 0) { Write-Host 'ZG-LAB14 PASS (0 failed check(s))'; exit 0 }
Write-Host "ZG-LAB14 FAIL ($failed failed check(s))"
exit 1
