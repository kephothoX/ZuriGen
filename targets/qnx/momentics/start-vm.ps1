# ---------------------------------------------------------------------------
# start-vm.ps1 -- a QNX 8.0 x86_64 virtual machine that Momentics can use.
#
# Momentics cannot run its own QEMU VMs on Windows (mkqnximage's run step
# needs Linux bridge networking), so this script:
#   1. builds a standard x86_64 QEMU image with the SDP's mkqnximage
#      (only the first time, or with -Rebuild), and
#   2. boots it under QEMU/KVM in WSL, forwarding the guest's qconn port to
#      127.0.0.1:8000 and its SSH port to 127.0.0.1:2222 on Windows.
# In Momentics, add a QNX target with host 127.0.0.1 and port 8000.
#
#   pwsh targets/qnx/momentics/start-vm.ps1            # build if needed, boot
#   pwsh targets/qnx/momentics/start-vm.ps1 -Status
#   pwsh targets/qnx/momentics/start-vm.ps1 -Stop
#   pwsh targets/qnx/momentics/start-vm.ps1 -Rebuild   # fresh image, then boot
#   pwsh targets/qnx/momentics/start-vm.ps1 -Rebuild -SshIdent $HOME\.ssh\id_ed25519.pub
#                                          # ...and allow root SSH with that key
#
# Requirements: QNX SDP 8.0, a WSL2 distro with qemu-system-x86 installed.
# SIMULATION ONLY.
# ---------------------------------------------------------------------------
param(
    [string]$Sdp       = '',
    [string]$ImageDir  = (Join-Path $env:USERPROFILE 'zg-momentics-vm'),
    [string]$Distro    = 'Ubuntu-24.04',
    [int]   $QconnPort = 8000,
    [int]   $SshPort   = 2222,
    [string]$SshIdent  = 'none',   # public key for root SSH; 'none' = no root SSH
    [switch]$Rebuild,
    [switch]$Stop,
    [switch]$Status
)
$ErrorActionPreference = 'Stop'

# State (the running copy of the disk, console log, pid) lives inside WSL,
# one folder per port so a second VM on other ports does not collide.
$state = "/root/zg-momentics-vm-$QconnPort"

function Invoke-VmScript([string[]]$VmArgs) {
    $script = (wsl -d $Distro -- wslpath -a (($PSScriptRoot -replace '\\', '/') + '/qemu-vm.sh')).Trim()
    # Strip Windows line endings, then run as root for /dev/kvm.
    # --exec keeps PowerShell's argument list intact (no second shell parse).
    $quoted = ($VmArgs | ForEach-Object { "'$_'" }) -join ' '
    $inner  = "sed 's/\r`$//' '$script' > /tmp/zg-qemu-vm.sh && bash /tmp/zg-qemu-vm.sh $quoted"
    # Out-Host: show the output instead of returning it with the exit code.
    wsl -d $Distro -u root --exec bash -c $inner 2>&1 |
        Where-Object { $_ -notmatch 'Failed to start the systemd user session' } | Out-Host
    return $LASTEXITCODE
}

if ($Stop)   { exit (Invoke-VmScript @('stop',   $state)) }
if ($Status) { exit (Invoke-VmScript @('status', $state)) }

$output = Join-Path $ImageDir 'output'
if ($Rebuild -or -not (Test-Path (Join-Path $output 'ifs.bin'))) {
    . (Join-Path $PSScriptRoot '..\find-sdp.ps1')
    $Sdp = Find-QnxSdp $Sdp
    Write-Host "== building x86_64 QEMU image in $ImageDir  (SDP: $Sdp)"
    $env:QNX_HOST   = Join-Path $Sdp 'host\win64\x86_64'
    $env:QNX_TARGET = Join-Path $Sdp 'target\qnx'
    $env:PATH       = (Join-Path $env:QNX_HOST 'usr\bin') + ';' + $env:PATH
    New-Item -ItemType Directory -Force $ImageDir | Out-Null
    Push-Location $ImageDir
    try {
        # Momentics talks to qconn; root SSH is only possible with -SshIdent.
        $ident = if ($SshIdent -eq 'none') { 'none' } else { (Resolve-Path $SshIdent).Path -replace '\\', '/' }
        & (Join-Path $env:QNX_HOST 'usr\bin\bash.exe') "$($Sdp -replace '\\', '/')/host/common/bin/mkqnximage" `
            --noprompt --hostname=zgvm --type=qemu --arch=x86_64 "--ssh-ident=$ident" --build
        if ($LASTEXITCODE -ne 0) { throw "mkqnximage failed (exit $LASTEXITCODE)" }
    } finally { Pop-Location }
}

Write-Host "== booting the VM in WSL ($Distro)"
$wOut = (wsl -d $Distro -- wslpath -a ($output -replace '\\', '/')).Trim()
$rc = Invoke-VmScript @('start', $wOut, $state, "$QconnPort", "$SshPort")
exit $rc
