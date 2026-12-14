# ---------------------------------------------------------------------------
# Lab 00 -- check-environment.ps1
#
# Verifies the declared environment (Windows 11 + MSYS2 UCRT64 GCC + CMake +
# QNX SDP 8.0 + WSL2 with QEMU), then builds the host preset and runs the tests.
#
#   pwsh codelabs/00-environment/check-environment.ps1 [-SkipBuild]
#
# Last line: "ZG-LAB00 PASS" or "ZG-LAB00 FAIL".
# ---------------------------------------------------------------------------
param([switch]$SkipBuild, [string]$Distro = 'Ubuntu-24.04')
$ErrorActionPreference = 'Continue'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$script:failed = 0

function Check([string]$What, [bool]$Ok, [string]$Detail = '') {
    $tag = if ($Ok) { 'PASS' } else { 'FAIL'; $script:failed++ }
    if ($Detail) { Write-Host "[$tag] $What  -- $Detail" } else { Write-Host "[$tag] $What" }
}

Write-Host "`n== Host tools"
$os = (Get-CimInstance Win32_OperatingSystem -ErrorAction SilentlyContinue).Caption
Check 'Windows host' ($IsWindows -or $env:OS -eq 'Windows_NT') $os

$cmake = Get-Command cmake -ErrorAction SilentlyContinue
$cmakeVer = if ($cmake) { ((cmake --version) | Select-Object -First 1) -replace 'cmake version ', '' } else { '' }
Check 'CMake >= 3.25 on PATH' ($cmake -and [version]($cmakeVer -replace '[^0-9.].*$', '') -ge [version]'3.25') $cmakeVer

$gxx = 'C:\msys64\ucrt64\bin\g++.exe'
$gxxVer = if (Test-Path $gxx) {
    # Run with MSYS2 first on PATH so g++ loads its own DLLs (see QUICK_START troubleshooting).
    $old = $env:PATH; $env:PATH = "C:\msys64\ucrt64\bin;$old"
    ((& $gxx --version) | Select-Object -First 1); $env:PATH = $old
} else { '' }
Check 'MSYS2 UCRT64 g++ (C++20)' ($gxxVer -match '\d+\.\d+') $gxxVer
Check 'Ninja (MSYS2)' (Test-Path 'C:\msys64\ucrt64\bin\ninja.exe')

Write-Host "`n== QNX SDP 8.0"
. (Join-Path $root 'targets\qnx\find-sdp.ps1')
$sdp = $null
try { $sdp = Find-QnxSdp '' } catch { }
Check 'QNX SDP found (qnxsdp-env.bat)' ($null -ne $sdp) "$sdp"
if ($sdp) {
    $targets = cmd /c "call `"$sdp\qnxsdp-env.bat`" >nul 2>&1 && qcc -V 2>&1"
    Check 'qcc offers gcc_ntox86_64 (QEMU target)' (($targets -join ' ') -match 'gcc_ntox86_64')
    Check 'qcc offers gcc_ntoaarch64le (Raspberry Pi 5)' (($targets -join ' ') -match 'gcc_ntoaarch64le')
    Check 'mkqnximage available' (Test-Path "$sdp\host\common\bin\mkqnximage")
}

Write-Host "`n== QEMU target host (WSL2)"
$distros = (wsl -l -q 2>$null) -replace "`0", '' | Where-Object { $_ }
Check "WSL distro $Distro" ($distros -contains $Distro)
if ($distros -contains $Distro) {
    $qemu = (wsl -d $Distro -- sh -c 'command -v qemu-system-x86_64; test -e /dev/kvm && echo kvm') 2>$null
    Check 'qemu-system-x86_64 installed' (($qemu -join ' ') -match 'qemu-system-x86_64')
    Check 'KVM available (fast, representative timing)' (($qemu -join ' ') -match 'kvm')
}

if (-not $SkipBuild) {
    Write-Host "`n== Host build and tests"
    Push-Location $root
    cmake --preset host-release *> "$env:TEMP\zg-lab00-configure.log"
    Check 'cmake --preset host-release' ($LASTEXITCODE -eq 0) "log: $env:TEMP\zg-lab00-configure.log"
    cmake --build --preset host-release *> "$env:TEMP\zg-lab00-build.log"
    Check 'cmake --build --preset host-release' ($LASTEXITCODE -eq 0) "log: $env:TEMP\zg-lab00-build.log"
    $summary = (ctest --test-dir build/host-release -j8 2>&1) | Select-String 'tests passed'
    Check 'ctest: all tests pass' ($LASTEXITCODE -eq 0) "$summary"
    Pop-Location
}

Write-Host ""
if ($script:failed -eq 0) { Write-Host 'ZG-LAB00 PASS (0 failed check(s))'; exit 0 }
Write-Host "ZG-LAB00 FAIL ($script:failed failed check(s))"; exit 1
