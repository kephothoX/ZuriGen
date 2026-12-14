# ---------------------------------------------------------------------------
# run-qnx-lab.ps1 -- build a QNX codelab with the same CMake command Momentics
# uses, copy it to a running QNX VM over SSH, run the server and the checking
# client, and report whether the lab printed ZG-LABnn PASS.
#
#   pwsh codelabs/run-qnx-lab.ps1 -Lab 01 -Solution -SshPort 2222 -SshIdent $HOME\.ssh\id_ed25519
#   pwsh codelabs/run-qnx-lab.ps1 -Lab 02                 # your own code in starter/
#   pwsh codelabs/run-qnx-lab.ps1 -Lab 09 -Solution       # labs 07-11 and 13 are single programs (run as root)
#   pwsh codelabs/run-qnx-lab.ps1 -Lab 13 -Solution -Target Qsti    # the QSTI guest, reached from WSL
#
# -Target DevVm (default) is the lighter dev VM that start-vm.ps1 builds (Windows OpenSSH, root key).
# -Target Qsti is the QNX QSTI guest under WSL Ubuntu (for example 192.168.122.242, qnxuser): all ssh/scp work
# happens inside WSL from one generated bash script (sshpass -e, ssh -n, sudo -S); -DryRun only writes and
# prints that script (check it with: wsl -d Ubuntu --exec bash -n <file>) and connects to nothing.
#
# Without -Solution the starter programs (the ones you edit) are run.  The
# client/check program is the same in both cases: it grades whatever server
# is running.  Labs 07-11 are one program each: it starts its own threads or processes,
# so there is no separate server and client.  Exit code 0 means PASS; 1 means the lab FAILED or did not run.
#
# The VM must accept root SSH with your key (targets/qnx/momentics/start-vm.ps1
# -SshIdent <public key> builds such an image).  Windows OpenSSH needs the
# -oMACs=hmac-sha2-256 option for the QNX sshd; this script adds it.
# SIMULATION ONLY.
# ---------------------------------------------------------------------------
param(
    [Parameter(Mandatory)][ValidateSet('01', '02', '07', '08', '09', '10', '11', '13')][string]$Lab,
    [switch]$Solution,
    [int]   $SshPort  = 2222,
    [string]$SshIdent = '',
    [Alias('Host')][string]$HostName = '127.0.0.1',
    [string]$User     = 'root',
    [string]$BuildDir = (Join-Path $env:TEMP 'zg-momentics'),
    [string]$Toolchain = 'C:\QNX\qnxmomenticside\configuration\org.eclipse.osgi\65\0\.cp\cmake\x86_64.cmake',
    [int]   $TimeoutSec = 90,
    [switch]$SkipBuild,
    [Alias('Target')][ValidateSet('DevVm', 'Qsti')][string]$VmTarget = 'DevVm',   # -Target; the variable has another name because PowerShell variables are case-insensitive and $target is used below
    [string]$QstiHost     = '192.168.122.242',
    [string]$QstiUser     = 'qnxuser',
    [string]$QstiPassword = 'qnxuser',   # the documented default of the QSTI image
    [string]$QstiDistro   = 'Ubuntu',
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
if ($DryRun -and $VmTarget -ne 'Qsti') { throw '-DryRun is only for -Target Qsti' }
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

# What each lab runs.  `server` is started in the background, `client` grades it.
$labs = @{
    '01' = @{ server = 'lab01_server';        client = 'lab01_client'; ready = '/dev/name/local/zg-lab01'; marker = 'ZG-LAB01 PASS' }
    '02' = @{ server = 'lab02_status_resmgr'; client = 'lab02_check';  ready = '/dev/zglab/status';        marker = 'ZG-LAB02 PASS' }
    # Single-program labs: server is the only program, there is no client and nothing to wait for.
    '07' = @{ server = 'lab07_fixed_priority'; client = $null; ready = $null; marker = 'ZG-LAB07 PASS' }
    '08' = @{ server = 'lab08_watchdog';       client = $null; ready = $null; marker = 'ZG-LAB08 PASS' }
    '09' = @{ server = 'lab09_identity';       client = $null; ready = $null; marker = 'ZG-LAB09 PASS' }
    '10' = @{ server = 'lab10_slog2';          client = $null; ready = $null; marker = 'ZG-LAB10 PASS' }
    '11' = @{ server = 'lab11_latency';        client = $null; ready = $null; marker = 'ZG-LAB11 PASS' }
    '13' = @{ server = 'lab13_drive';          client = $null; ready = $null; marker = 'ZG-LAB13 PASS' }
}
$def = $labs[$Lab]
$suffix = if ($Solution) { '_solution' } else { '' }
$variant = if ($Solution) { 'solution' } else { 'starter' }
$localServer = "$($def.server)$suffix"
$single = -not $def.client
$localClient = if ($single) { $null } else { "$($def.client)$suffix" }
$programs = @(@($localServer, $localClient) | Where-Object { $_ })

# 1) Build with the Momentics-equivalent command.
if (-not $SkipBuild -and -not $DryRun) {
    if (-not (Test-Path $Toolchain)) { throw "Toolchain file not found: $Toolchain (pass -Toolchain)" }
    Write-Host "== build ($variant): $($programs -join ', ')  in $BuildDir"
    & cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$Toolchain" -G Ninja -S $root -B $BuildDir | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "cmake configure failed ($LASTEXITCODE)" }
    & cmake --build $BuildDir --target @programs 2>&1 | Where-Object { $_ -match 'error|FAILED' } | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
}
# 1b) -Target Qsti: everything after the build happens inside WSL, from one generated bash script.
if ($VmTarget -eq 'Qsti') {
    $localDirQ = Join-Path $BuildDir 'codelabs'
    if (-not $DryRun) {
        foreach ($f in $programs) {
            if (-not (Test-Path (Join-Path $localDirQ $f))) { throw "Missing build output: $(Join-Path $localDirQ $f)" }
        }
    }
    if ($QstiPassword.Contains("'")) { throw "-QstiPassword must not contain a single quote" }
    function ConvertTo-WslPath([string]$WinPath) {
        $full = [System.IO.Path]::GetFullPath($WinPath)
        if ($full -notmatch '^([A-Za-z]):\\(.*)$') { throw "Not a drive path: $full" }
        return '/mnt/' + $Matches[1].ToLower() + '/' + ($Matches[2] -replace '\\', '/')
    }
    $remoteDirQ = '/tmp/zg-lab'
    $names = @($def.server, $def.client) | Where-Object { $_ }
    $slay = ($names | ForEach-Object { "slay $_" }) -join '; '
    $copyLines = ''
    foreach ($pair in @(@($localServer, $def.server), @($localClient, $def.client)) | Where-Object { $_[0] }) {
        $copyLines += "sshpass -e scp `$OPTS `"`$SRC/$($pair[0])`" `"`$TARGET:`$REMOTE/$($pair[1])`" || { echo `"scp of $($pair[0]) failed`"; exit 5; }`n"
    }
    if ($single) {
        $runLines = "echo `"== run $($def.server) ($variant, SIMULATION ONLY)`"`n" +
                    "timeout $TimeoutSec sshpass -e ssh -n `$OPTS `"`$TARGET`" `"echo '`$SSHPASS' | sudo -S -p '' sh -c 'cd `$REMOTE && ./$($def.server)'`"`n"
    } else {
        $runLines = "echo `"== start $($def.server) (SIMULATION ONLY)`"`n" +
                    "rsudo `"cd `$REMOTE && nohup ./$($def.server) </dev/null >server.log 2>&1 & waitfor $($def.ready) 10`"`n" +
                    "echo `"== run $($def.client) ($variant server)`"`n" +
                    "timeout $TimeoutSec sshpass -e ssh -n `$OPTS `"`$TARGET`" `"echo '`$SSHPASS' | sudo -S -p '' sh -c 'cd `$REMOTE && ./$($def.client)'`"`n" +
                    "echo `"-- server log --`"; rsudo `"cat `$REMOTE/server.log`"`n"
    }
    $template = @'
#!/bin/bash
# Generated by codelabs/run-qnx-lab.ps1 -Target Qsti.  SIMULATION ONLY.
# Runs inside WSL.  The password is read from the environment variable SSHPASS (it is not stored here).
# Every ssh has -n so it cannot swallow this script's input.
OPTS="-oStrictHostKeyChecking=no -oUserKnownHostsFile=/dev/null -oConnectTimeout=10 -oLogLevel=ERROR"
TARGET='@@TARGET@@'
REMOTE='@@REMOTE@@'
SRC='@@SRC@@'
if ! command -v sshpass >/dev/null 2>&1; then echo "sshpass is not installed in WSL (sudo apt install sshpass)"; exit 4; fi
if [ -z "${SSHPASS:-}" ]; then echo "SSHPASS is not set"; exit 4; fi
rsh()   { sshpass -e ssh -n $OPTS "$TARGET" "$@"; }
rsudo() { sshpass -e ssh -n $OPTS "$TARGET" "echo '$SSHPASS' | sudo -S -p '' sh -c '$1'"; }
cleanup() { rsudo '@@SLAY@@' >/dev/null 2>&1; }
echo "== probe $TARGET"
rsh 'uname -s' || { echo "cannot reach $TARGET over ssh from WSL"; exit 3; }
trap cleanup EXIT
echo "== copy to $TARGET:$REMOTE"
rsudo "rm -rf $REMOTE; mkdir -p $REMOTE; chown @@USER@@ $REMOTE" || exit 5
@@COPY@@rsh "chmod 755 $REMOTE/*"
@@RUN@@
'@
    $script = $template.Replace('@@TARGET@@', "$QstiUser@$QstiHost").Replace('@@REMOTE@@', $remoteDirQ).
        Replace('@@SRC@@', (ConvertTo-WslPath $localDirQ)).Replace('@@SLAY@@', $slay).Replace('@@USER@@', $QstiUser).
        Replace('@@COPY@@', $copyLines).Replace('@@RUN@@', $runLines)
    $scriptFile = Join-Path $env:TEMP "zg-lab$Lab-qsti.sh"
    [System.IO.File]::WriteAllText($scriptFile, ($script -replace "`r`n", "`n"), [System.Text.UTF8Encoding]::new($false))
    if ($DryRun) {
        Write-Host "== dry run: generated script $scriptFile (nothing was run)"
        Write-Host $script
        Write-Host "check it with: wsl -d $QstiDistro --exec bash -n $(ConvertTo-WslPath $scriptFile)"
        exit 0
    }
    $q = 1
    $env:SSHPASS = $QstiPassword
    $oldWslEnv = $env:WSLENV
    $env:WSLENV = if ($oldWslEnv) { "SSHPASS:$oldWslEnv" } else { 'SSHPASS' }
    try {
        $text = (& wsl -d $QstiDistro --exec bash (ConvertTo-WslPath $scriptFile) 2>&1) -join "`n"
    } finally {
        $env:SSHPASS = $null
        $env:WSLENV = $oldWslEnv
    }
    Write-Host $text
    if ($text -match [regex]::Escape($def.marker)) {
        Write-Host "RESULT lab $Lab ($variant): PASS"
        $q = 0
    } else {
        Write-Host "RESULT lab $Lab ($variant): FAIL"
    }
    exit $q
}
$localDir = Join-Path $BuildDir 'codelabs'
foreach ($f in $programs) {
    if (-not (Test-Path (Join-Path $localDir $f))) { throw "Missing build output: $(Join-Path $localDir $f)" }
}

# 2) ssh / scp helpers (option list shared by both).
$common = @('-oMACs=hmac-sha2-256', '-oStrictHostKeyChecking=no', '-oUserKnownHostsFile=NUL',
            '-oBatchMode=yes', '-oConnectTimeout=10', '-oLogLevel=ERROR')
if ($SshIdent) { $common += @('-i', $SshIdent) }
$target = "$User@$HostName"

function Invoke-Remote([string]$Command, [int]$Timeout) {
    $psi = [System.Diagnostics.ProcessStartInfo]::new('ssh')
    foreach ($a in (@('-p', "$SshPort") + $common + @($target, $Command))) { $psi.ArgumentList.Add($a) }
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError  = $true
    $psi.RedirectStandardInput  = $true   # ssh must not read the caller's console
    $psi.UseShellExecute = $false
    $p = [System.Diagnostics.Process]::Start($psi)
    $p.StandardInput.Close()
    $outTask = $p.StandardOutput.ReadToEndAsync()
    $errTask = $p.StandardError.ReadToEndAsync()
    if (-not $p.WaitForExit($Timeout * 1000)) {
        $p.Kill($true)
        return [pscustomobject]@{ Code = 124; Text = "(timed out after $Timeout s)`n" + $outTask.Result + $errTask.Result }
    }
    return [pscustomobject]@{ Code = $p.ExitCode; Text = $outTask.Result + $errTask.Result }
}

$remoteDir = '/tmp/zg-lab'
$result = 1
try {
    $probe = Invoke-Remote 'uname -s' 20
    if ($probe.Code -ne 0) {
        throw "Cannot reach $target on port $SshPort over SSH:`n$($probe.Text)"
    }

    # 3) Copy the programs under their plain names (the _solution suffix is a build-side name only).
    Write-Host "== copy to ${target}:$remoteDir"
    [void](Invoke-Remote "slay $($def.server); rm -rf $remoteDir; mkdir -p $remoteDir" 20)
    foreach ($pair in @(@($localServer, $def.server), @($localClient, $def.client)) | Where-Object { $_[0] }) {
        & scp -P $SshPort @common (Join-Path $localDir $pair[0]) "${target}:$remoteDir/$($pair[1])" 2>&1 | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "scp of $($pair[0]) failed ($LASTEXITCODE)" }
    }
    [void](Invoke-Remote "chmod 755 $remoteDir/*" 20)

    if ($single) {
        # 4+5) One program does everything; run it and read its verdict.
        Write-Host "== run $($def.server) ($variant, SIMULATION ONLY)"
        $run = Invoke-Remote "cd $remoteDir && ./$($def.server)" $TimeoutSec
    } else {
        # 4) Start the server in the background and wait until it is reachable.
        Write-Host "== start $($def.server) (SIMULATION ONLY)"
        [void](Invoke-Remote "cd $remoteDir && nohup ./$($def.server) </dev/null >server.log 2>&1 & waitfor $($def.ready) 10" 30)
        # 5) Run the checking client and read its verdict.
        Write-Host "== run $($def.client) ($variant server)"
        $run = Invoke-Remote "cd $remoteDir && ./$($def.client)" $TimeoutSec
    }    Write-Host $run.Text
    if ($run.Text -match [regex]::Escape($def.marker)) {
        Write-Host "RESULT lab $Lab ($variant): PASS"
        $result = 0
    } else {
        Write-Host "RESULT lab $Lab ($variant): FAIL"
        $log = if ($single) { [pscustomobject]@{ Text = '' } } else { Invoke-Remote "cat $remoteDir/server.log" 20 }
        if ($log.Text.Trim()) { Write-Host "-- server log --`n$($log.Text)" }
    }
} catch {
    Write-Host "RESULT lab $Lab ($variant): FAIL ($($_.Exception.Message))"
    $result = 1
} finally {
    # Always stop the server, even after a failure or a hung client.
    [void](Invoke-Remote "slay $($def.server)$(if ($def.client) { "; slay $($def.client)" })" 20)
}
exit $result
