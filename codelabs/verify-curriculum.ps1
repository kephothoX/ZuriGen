# ---------------------------------------------------------------------------
# verify-curriculum.ps1 -- maintainer check for the codelabs.
#
#   pwsh codelabs/verify-curriculum.ps1 -HostOnly
#
# For every lab in curriculum.json that has programs:
#   * the SOLUTION must print "ZG-LABnn PASS" and exit 0;
#   * the STARTER must print "ZG-LABnn FAIL" and exit non-zero (a starter that passes teaches nothing).
# -HostOnly checks the labs that run on the host and skips QNX-only labs.  Without it, QNX labs
# are checked with codelabs/run-qnx-lab.ps1 when that script exists (-SshPort / -SshIdent reach the VM,
# -Target Qsti runs them on the QSTI guest through WSL instead).
# Lab 13 also gets an identity check: its two solution files must be byte-identical to the product files
# zg-drive is built from (targets/qnx/drive/src/agent_exchange.cpp, libs/drive/src/permit_gate.cpp).
# ---------------------------------------------------------------------------
param(
    [switch]$HostOnly,
    [int]$SshPort = 2222,
    [string]$SshIdent = '',
    [string]$BuildDir = '',
    [ValidateSet('DevVm', 'Qsti')][string]$Target = 'DevVm',
    [string]$QnxBuildDir = ''   # build folder for the QNX labs (default: run-qnx-lab.ps1's own)   # passed to run-qnx-lab.ps1 for the QNX labs
)
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (-not $BuildDir) { $BuildDir = Join-Path $root 'build/host-release' }
$curriculum = Get-Content (Join-Path $PSScriptRoot 'curriculum.json') -Raw | ConvertFrom-Json
Push-Location $root
$wanted = @()
foreach ($lab in $curriculum.labs) {
    if ($lab.runs_on -contains 'host') { $wanted += @($lab.starter_targets) + @($lab.solution_targets) }
}
if (-not (Test-Path (Join-Path $BuildDir 'CMakeCache.txt'))) {
    cmake --preset host-release -B $BuildDir *> "$env:TEMP\zg-verify-configure.log"
}
cmake --build $BuildDir --target @wanted *> "$env:TEMP\zg-verify-build.log"
if ($LASTEXITCODE -ne 0) { Write-Host "Build failed; see $env:TEMP\zg-verify-build.log"; Pop-Location; exit 2 }
$bad = 0
$identity = @(
    @('codelabs/13-run-and-drive/solution/agent_exchange.cpp', 'targets/qnx/drive/src/agent_exchange.cpp'),
    @('codelabs/13-run-and-drive/solution/permit_gate.cpp',    'libs/drive/src/permit_gate.cpp')
)
foreach ($pair in $identity) {
    $same = (Test-Path (Join-Path $root $pair[0])) -and (Test-Path (Join-Path $root $pair[1])) -and
             ((Get-FileHash (Join-Path $root $pair[0])).Hash -eq (Get-FileHash (Join-Path $root $pair[1])).Hash)
    Write-Host ("  lab 13 identity: {0} == {1}: {2}" -f $pair[0], $pair[1], $(if ($same) { 'identical' } else { 'DIFFERENT' }))
    if (-not $same) { $bad++; Write-Host '      problem: the lab 13 solution file differs from the product file' }
}
function Run-Host([string]$target, [string]$marker) {
    $exe = Join-Path $BuildDir "codelabs/$target.exe"
    if (-not (Test-Path $exe)) { $exe = Join-Path $BuildDir "codelabs/$target" }
    $out = & $exe 2>&1
    return [pscustomobject]@{ Exit = $LASTEXITCODE; Text = ($out -join "`n") }
}
Write-Host "`nZuriGen curriculum check"
Write-Host '------------------------------------------------------------------'
foreach ($lab in $curriculum.labs) {
    $tag = "{0} {1}" -f $lab.id, $lab.title
    $ok = $true; $why = ''
    if ($lab.runs_on -contains 'host' -and $lab.solution_targets.Count -gt 0) {
        $id = "ZG-LAB$($lab.id)"
        $sol = Run-Host $lab.solution_targets[0] $lab.marker
        if ($sol.Exit -ne 0 -or $sol.Text -notmatch [regex]::Escape($lab.marker)) { $ok = $false; $why += ' solution did not PASS;' }
        $st = Run-Host $lab.starter_targets[0] $lab.marker
        if ($st.Exit -eq 0 -or $st.Text -notmatch "$id FAIL") { $ok = $false; $why += ' starter did not FAIL;' }
        Write-Host ("  {0,-52} starter {1}  solution {2}" -f $tag, $(if ($st.Text -match "$id FAIL" -and $st.Exit -ne 0) { 'FAIL(ok)' } else { 'WRONG' }),
                    $(if ($sol.Exit -eq 0 -and $sol.Text -match [regex]::Escape($lab.marker)) { 'PASS(ok)' } else { 'WRONG' }))
    }
    elseif ($lab.runs_on -contains 'host') {
        Write-Host ("  {0,-52} script lab (checked by assess.ps1)" -f $tag)
    }
    elseif ($HostOnly) {
        Write-Host ("  {0,-52} skipped (QNX only)" -f $tag)
    }
    elseif (-not (Test-Path (Join-Path $PSScriptRoot 'run-qnx-lab.ps1'))) {
        Write-Host ("  {0,-52} skipped (run-qnx-lab.ps1 not present yet)" -f $tag)
    }
    else {
        foreach ($mode in 'solution', 'starter') {
            $a = @('-Lab', $lab.id, '-SshPort', $SshPort, '-Target', $Target)
            if ($QnxBuildDir) { $a += @('-BuildDir', $QnxBuildDir) }
            if ($SshIdent) { $a += @('-SshIdent', $SshIdent) }
            if ($mode -eq 'solution') { $a += '-Solution' }
            $out = (& pwsh -NoProfile -File (Join-Path $PSScriptRoot 'run-qnx-lab.ps1') @a 2>&1) -join "`n"
            $passed = $out -match [regex]::Escape($lab.marker)
            if (($mode -eq 'solution') -ne $passed) { $ok = $false; $why += " QNX $mode wrong;" }
        }
        Write-Host ("  {0,-52} {1}" -f $tag, $(if ($ok) { 'QNX ok' } else { 'WRONG' }))
    }
    if (-not $ok) { $bad++; Write-Host "      problem:$why" }
}
Pop-Location
Write-Host '------------------------------------------------------------------'
if ($bad -eq 0) { Write-Host 'CURRICULUM OK'; exit 0 } else { Write-Host "CURRICULUM PROBLEMS: $bad"; exit 1 }
