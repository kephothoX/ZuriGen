# ---------------------------------------------------------------------------
# assess.ps1 -- automated assessment for the codelabs.
#
#   pwsh codelabs/assess.ps1             grade YOUR code: builds and runs the starter programs
#   pwsh codelabs/assess.ps1 -Solutions  grade the shipped solutions instead
#   pwsh codelabs/assess.ps1 -RunTarget  also grade the QNX labs on a running QNX VM
#                                        (-SshPort / -SshIdent say how to reach it;
#                                        -Target Qsti uses the QSTI guest through WSL instead)
#
# The labs are listed in codelabs/curriculum.json.  A lab passes only when its program printed the
# lab's marker (for example "ZG-LAB03 PASS").  An unmodified starter reports FAIL: that is the
# point of a starter.  Lab 00 is graded by 00-environment/check-environment.ps1.
#
# A QNX-only lab is reported SKIPPED when it cannot be graded in this run.  SKIPPED is never PASS.
# ---------------------------------------------------------------------------
param(
    [switch]$Solutions,
    [switch]$RunTarget,
    [int]$SshPort = 2222,
    [string]$SshIdent = '',
    [string]$BuildDir = '',
    [ValidateSet('DevVm', 'Qsti')][string]$Target = 'DevVm',
    [string]$QnxBuildDir = ''   # build folder for the QNX labs (default: run-qnx-lab.ps1's own)
)
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (-not $BuildDir) { $BuildDir = Join-Path $root 'build/host-release' }
$curriculum = Get-Content (Join-Path $PSScriptRoot 'curriculum.json') -Raw | ConvertFrom-Json
Push-Location $root
# Build every host target the curriculum names for this run (one build, quiet).
$wanted = @()
foreach ($lab in $curriculum.labs) {
    if ($lab.runs_on -contains 'host') { $wanted += @(if ($Solutions) { $lab.solution_targets } else { $lab.starter_targets }) }
}
if ($wanted.Count -gt 0) {
    if (-not (Test-Path (Join-Path $BuildDir 'CMakeCache.txt'))) {
        cmake --preset host-release -B $BuildDir *> "$env:TEMP\zg-assess-configure.log"
    }
    cmake --build $BuildDir --target @wanted *> "$env:TEMP\zg-assess-build.log"
    if ($LASTEXITCODE -ne 0) { Write-Host "Build failed; see $env:TEMP\zg-assess-build.log" }
}
$rows = @()
foreach ($lab in $curriculum.labs) {
    $name = "{0} {1}" -f $lab.id, $lab.title
    $state = 'FAIL'
    if ($lab.id -eq '00') {
        $out = & pwsh -NoProfile -File (Join-Path $PSScriptRoot $lab.script) -SkipBuild 2>&1
        $state = if (($out -join "`n") -match [regex]::Escape($lab.marker)) { 'PASS' } else { 'FAIL' }
    }
    elseif ($lab.runs_on -contains 'host') {
        $targets = @(if ($Solutions) { $lab.solution_targets } else { $lab.starter_targets })
        $exe = Join-Path $BuildDir "codelabs/$($targets[0]).exe"
        if (-not (Test-Path $exe)) { $exe = Join-Path $BuildDir "codelabs/$($targets[0])" }
        if (Test-Path $exe) {
            $out = & $exe 2>&1
            $state = if (($out -join "`n") -match [regex]::Escape($lab.marker)) { 'PASS' } else { 'FAIL' }
        }
    }
    else {
        $runner = Join-Path $PSScriptRoot 'run-qnx-lab.ps1'
        if (-not (Test-Path $runner)) { $state = 'SKIPPED-NOT-BUILT-YET' }
        elseif (-not $RunTarget) { $state = 'SKIPPED (add -RunTarget)' }
        else {
            $a = @('-Lab', $lab.id, '-SshPort', $SshPort, '-Target', $Target)
            if ($QnxBuildDir) { $a += @('-BuildDir', $QnxBuildDir) }
            if ($SshIdent) { $a += @('-SshIdent', $SshIdent) }
            if ($Solutions) { $a += '-Solution' }
            $out = & pwsh -NoProfile -File $runner @a 2>&1
            $state = if (($out -join "`n") -match [regex]::Escape($lab.marker)) { 'PASS' } else { 'FAIL' }
        }
    }
    $rows += [pscustomobject]@{ Lab = $name; Level = $lab.level; State = $state }
}
Pop-Location
Write-Host ("`nZuriGen codelab assessment ({0})" -f $(if ($Solutions) { 'solutions' } else { 'your starter code' }))
Write-Host '------------------------------------------------------------------'
foreach ($r in $rows) { Write-Host ("  {0,-52} {1,-13} {2}" -f $r.Lab, $r.Level, $r.State) }
$graded  = @($rows | Where-Object { $_.State -in 'PASS', 'FAIL' })
$passed  = @($graded | Where-Object { $_.State -eq 'PASS' }).Count
$skipped = $rows.Count - $graded.Count
Write-Host '------------------------------------------------------------------'
Write-Host "$passed / $($graded.Count) graded labs passed ($skipped skipped)"
exit ([int]($passed -ne $graded.Count))
