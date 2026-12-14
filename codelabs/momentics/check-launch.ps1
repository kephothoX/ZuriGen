# ---------------------------------------------------------------------------
# check-launch.ps1 -- structural check of the shared Momentics run configurations.
#
# Parses every *.launch file in this folder as XML and verifies that
#   - it is a QNX application launch (type com.qnx.tools.ide.qde.ui.QDELaunch),
#   - PROGRAM_NAME is set, auto_pick_program is false, and the project is ZuriGen,
#   - the program file exists after a build.
#
# Momentics builds into <repo>\build\cmake.run.qnx.x86_64.8.0.0.127_0_0_1.  To check against a
# different build folder (for example one made with the Momentics-equivalent cmake command in
# $env:TEMP\zg-momentics), pass it as -BuildDir; the program file name is then looked up in
# <BuildDir>\codelabs\ (the labs) or <BuildDir>\targets\qnx\drive\ (zg-drive).
#
# The newer files (lab 13, zg-drive) write PROGRAM_NAME as ${workspace_loc:/ZuriGen}\build\...; this script
# expands ${workspace_loc:/ZuriGen} to the repository root, so no personal path is stored in the files.
# Whether Momentics itself expands that variable in PROGRAM_NAME is not checked here.
#
#   pwsh codelabs/momentics/check-launch.ps1
#   pwsh codelabs/momentics/check-launch.ps1 -BuildDir $env:TEMP\zg-momentics
#
# Exit code 0 when every file passes.
# ---------------------------------------------------------------------------
param(
    [string]$BuildDir = ''
)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$files = Get-ChildItem -Path $PSScriptRoot -Filter *.launch | Sort-Object Name
if (-not $files) { Write-Host 'FAIL: no .launch files found'; exit 1 }

function Get-Attr([xml]$doc, [string]$key) {
    $node = $doc.launchConfiguration.ChildNodes | Where-Object { $_.GetAttribute('key') -eq $key } | Select-Object -First 1
    if ($node) { $node.GetAttribute('value') } else { $null }
}

$bad = 0
foreach ($f in $files) {
    $problems = @()
    try { [xml]$doc = Get-Content -Raw -LiteralPath $f.FullName } catch { Write-Host "[FAIL] $($f.Name): not valid XML"; $bad++; continue }
    if ($doc.launchConfiguration.type -ne 'com.qnx.tools.ide.qde.ui.QDELaunch') { $problems += 'type is not QDELaunch' }
    if ((Get-Attr $doc 'auto_pick_program') -ne 'false') { $problems += 'auto_pick_program is not false' }
    if ((Get-Attr $doc 'org.eclipse.cdt.launch.PROJECT_ATTR') -ne 'ZuriGen') { $problems += 'PROJECT_ATTR is not ZuriGen' }
    $program = Get-Attr $doc 'org.eclipse.cdt.launch.PROGRAM_NAME'
    if (-not $program) {
        $problems += 'PROGRAM_NAME is empty'
    } else {
        $program = $program.Replace('${workspace_loc:/ZuriGen}', $repoRoot)
        if ($BuildDir) {
            $leaf = Split-Path $program -Leaf
            $inDrive = $program -like '*\targets\qnx\drive\*'
            $program = (Join-Path $BuildDir $(if ($inDrive) { 'targets\qnx\drive' } else { 'codelabs' })) + '\' + $leaf
        }
        if (-not (Test-Path -LiteralPath $program)) { $problems += "program not found: $program" }
    }
    if ($problems) {
        $bad++
        Write-Host "[FAIL] $($f.Name): $($problems -join '; ')"
    } else {
        Write-Host "[PASS] $($f.Name) -> $(Split-Path $program -Leaf)"
    }
}
if ($bad) { Write-Host "CHECK-LAUNCH FAIL ($bad of $($files.Count) files)"; exit 1 }
Write-Host "CHECK-LAUNCH OK ($($files.Count) files)"
exit 0
