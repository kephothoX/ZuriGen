# ---------------------------------------------------------------------------
# run-on-target.ps1 -- one command: cross-compile for QNX 8.0 x86_64, build a
# bootable QEMU image, boot it under KVM (WSL2) and run the on-target suite.
#
#   pwsh targets/qnx/run-on-target.ps1
#
# Result: evidence/qnx-run/console.log; exit code 0 only on "ZG-BOOT RESULT: PASS".
#
# Requirements: QNX SDP 8.0 (QNX Everywhere), CMake >= 3.25, WSL2 distro with
# qemu-system-x86 installed (`sudo apt install qemu-system-x86`).
# ---------------------------------------------------------------------------
param(
    [string]$Sdp      = '',
    [string]$ImageDir = (Join-Path $env:USERPROFILE 'zg-qnx-image'),
    [string]$Distro   = 'Ubuntu-24.04',
    [int]   $TimeoutS = 300
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'find-sdp.ps1')
$Sdp = Find-QnxSdp $Sdp
$root  = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$build = Join-Path $root 'build\qnx-x86_64'
$make  = "$Sdp/host/win64/x86_64/usr/bin/make.exe" -replace '\\', '/'

Write-Host "== 1/3 cross-compile (QNX 8.0 x86_64)  SDP: $Sdp"
# CMake caches the compiler path; if the SDP moved, the old cache is unusable.
$cache = Join-Path $build 'CMakeCache.txt'
if (Test-Path $cache) {
    $sdpFwd = ($Sdp -replace '\\', '/').TrimEnd('/') + '/'
    $cxx = (Select-String -Path $cache -Pattern '^CMAKE_CXX_COMPILER:[A-Z]+=(.*)$').Matches |
           ForEach-Object { $_.Groups[1].Value } | Select-Object -First 1
    if ($cxx -and -not $cxx.StartsWith($sdpFwd, [StringComparison]::OrdinalIgnoreCase)) {
        Write-Host "   cached compiler '$cxx' is not under the current SDP; reconfiguring from scratch"
        Remove-Item -Recurse -Force $build
    }
}
$cfg = "call `"$Sdp\qnxsdp-env.bat`" >nul 2>&1 && cmake -S `"$root`" -B `"$build`" -G `"Unix Makefiles`" " +
       "-DCMAKE_MAKE_PROGRAM=$make -DCMAKE_TOOLCHAIN_FILE=`"$root/targets/qnx/toolchain-qnx8-x86_64.cmake`" " +
       "-DCMAKE_BUILD_TYPE=Release -DZURIGENMEDASSIST_QNX_TARGET=ON -DZURIGENMEDASSIST_BUILD_TESTS=OFF " +
       "-DZURIGENMEDASSIST_BUILD_UI=OFF && cmake --build `"$build`" --parallel"
cmd /c $cfg
if ($LASTEXITCODE -ne 0) { throw "QNX build failed" }

Write-Host "== 2/3 build QEMU image"
& (Join-Path $PSScriptRoot 'image\build-image.ps1') -Sdp $Sdp -ImageDir $ImageDir -BuildDir $build

Write-Host "== 3/3 boot under QEMU and run on-target suite"
$out = Join-Path $root 'evidence\qnx-run'
New-Item -ItemType Directory -Force $out | Out-Null
$toWsl = { param($p) (wsl -d $Distro -- wslpath -a ($p -replace '\\', '/')).Trim() }
$wRoot = & $toWsl $root
$wImg  = & $toWsl $ImageDir
# root is only needed for /dev/kvm access; QEMU still runs unprivileged otherwise.
# --exec matters: plain "wsl -- bash -c ..." runs the line through a Linux shell
# first, which expands $? and $rc too early and turned every failure into exit 0.
$inner = "sed 's/\r`$//' '$wRoot/targets/qnx/image/run-qemu.sh' > /tmp/zg-run-qemu.sh && " +
         "bash /tmp/zg-run-qemu.sh '$wImg' /tmp/zg-console.log $TimeoutS; rc=`$?; " +
         "cp /tmp/zg-console.log '$wRoot/evidence/qnx-run/console.log'; exit `$rc"
wsl -d $Distro -u root --exec bash -c $inner
$rc = $LASTEXITCODE

# Belt and braces: the console itself must say PASS.
$console = Get-Content (Join-Path $out 'console.log') -Raw -ErrorAction SilentlyContinue
if ($rc -eq 0 -and ($null -eq $console -or $console -notmatch 'ZG-BOOT RESULT: PASS')) { $rc = 1 }

Get-Content (Join-Path $out 'console.log') |
    Select-String 'ZG-BENCH|ZG-SELFTEST RESULT|ZG-BOOT RESULT|\[FAIL\]' | ForEach-Object Line
if ($rc -ne 0) { Write-Host "ON-TARGET RESULT: FAIL (see evidence/qnx-run/console.log)"; exit 1 }
Write-Host "ON-TARGET RESULT: PASS"
