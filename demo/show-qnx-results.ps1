# ---------------------------------------------------------------------------
# show-qnx-results.ps1 -- present the last QNX target run, for the demo video.
#
#   pwsh demo/show-qnx-results.ps1            # paced for recording (about 30 s)
#   pwsh demo/show-qnx-results.ps1 -Pause 0   # all at once
#
# Everything shown is read from evidence/qnx-run/console.log, the real serial
# console of the last `pwsh targets/qnx/run-on-target.ps1`.  Run that first
# (it takes 3-5 minutes) so the video shows a fresh result.
# ---------------------------------------------------------------------------
param([double]$Pause = 2.5)
$ErrorActionPreference = 'Stop'
$log = Join-Path $PSScriptRoot '..\evidence\qnx-run\console.log'
if (-not (Test-Path $log)) { throw "No console log yet. Run: pwsh targets/qnx/run-on-target.ps1" }
$lines = Get-Content $log

function First([string]$pattern) { ($lines | Select-String -Pattern $pattern | Select-Object -First 1).Line }
function Section([string]$title) {
    Start-Sleep -Seconds $Pause
    Write-Host ""
    Write-Host "  $title" -ForegroundColor Cyan
}
function Show([string]$text, [string]$color = 'Gray') { if ($text) { Write-Host "    $text" -ForegroundColor $color } }
function Drive([string]$scenario, [string]$label) {
    # The boot script drives each several-robot scenario through the agent with zg-drive.
    $hit = First "^ZG-BOOT drive ${scenario}: ZG-DRIVE RESULT"
    if ($hit -match 'robots=(\d+) arrived=(\d+).*reason=(\S+) site_stop=(\d)') {
        $stopped = [int]$Matches[1] - [int]$Matches[2]
        Show ("{0,-30} {1} robots, {2} arrived, {3} held back (last reason {4}, site_stop={5})" -f $label, $Matches[1], $Matches[2], $stopped, $Matches[3], $Matches[4]) Green
    }
    else { Show "----  $label (not in this log)" DarkGray }
}
function Check([string]$pattern, [string]$label) {
    $hit = First $pattern
    if ($hit -and $hit -match '^\[PASS\]') { Show "PASS  $label" Green }
    elseif ($hit) { Show "FAIL  $label" Red }
    else { Show "----  $label (not in this log)" DarkGray }
}

$stamp = (Get-Item $log).LastWriteTime.ToString('yyyy-MM-dd HH:mm')
Write-Host ""
Write-Host "  ZuriGen on QNX 8.0  -  results of the last on-target run ($stamp)" -ForegroundColor White
Write-Host "  SIMULATION ONLY - no physical robot" -ForegroundColor DarkYellow

Section "The target"
Show ((First '^QNX ') -replace '\s+', ' ')
$ready = First 'ready name=zg-agent'
if ($ready -match 'policy=(\S+) prio=(\d+) watchdog=(\S+)') {
    Show "zg-agent running: $($Matches[1]) priority $($Matches[2]), watchdog $($Matches[3])"
}

Section "Safety decisions over native QNX message passing"
Check 'clear corridor -> PERMIT'           'clear corridor            -> PERMIT'
Check 'person in path -> STOP_REQUESTED'   'person in the way         -> STOP'
Check 'stale perception -> INDETERMINATE'  'camera frame too old      -> INDETERMINATE'
Check 'restricted zone -> REJECT'          'route into restricted zone -> REJECT'

Section "Hostile or broken input never crashes it"
Check 'bad CRC rejected'                   'corrupted message (bad checksum)'
Check 'short message \(16 B\) rejected'    'truncated message'
Check 'agent still alive after malformed'  'still answering afterwards'
Check 'silent controller -> STOP_REQUESTED' 'controller goes silent    -> watchdog latches the stop'

Section "Only an operator may release the emergency stop"
Check 'non-operator \(uid 65534\) can assert E-STOP' 'ordinary user: may press E-STOP, reset refused'
Check 'root without the operator group'    'root outside the operator group: refused'
Check 'operator reset clears the latch'    'operator: reset accepted'

Section "Several robots: a stop reaches only the robots it applies to"
Drive 'five-robots-three-stopped' 'five robots, three obstructed'
Check 'non-operator \(uid 65534\) can e-stop robot-c' 'ordinary user: may e-stop one robot, reset refused'

Section "The site-wide STOP: one message, every robot, operator clears it"
Drive 'site-stop'                'site-wide STOP, both robots'
Check 'robot-a under the site-wide STOP'            'every robot under it     -> STOP (SITE_STOP_ACTIVE)'
Check 'a robot first seen while the site-wide STOP' 'a robot that arrives late -> STOP too'
Check 'non-operator \(uid 65534\) can assert the site-wide STOP' 'ordinary user: may assert it, clear refused'
Check 'operator clear of the site-wide STOP accepted' 'operator: clear accepted'
Check 'latch survives the site clear'             'a robot''s own e-stop survives the clear'
Drive 'estop-and-site-stop'      'e-stop, site-wide STOP, clear'

Section "Real-time behaviour (QEMU virtual machine; not a hardware guarantee)"
$prio = First '^ZG-PRIO'
if ($prio -match 'agent=(\d+) serving min=(\d+) max=(\d+)') {
    $served = if ($Matches[2] -eq $Matches[3]) { $Matches[2] } else { "$($Matches[2])-$($Matches[3])" }
    Show "every decision served at priority $served (agent priority $($Matches[1])), for clients at 10 and 45" Green
}
foreach ($kind in 'idle', 'loaded') {
    $b = First "^ZG-BENCH $kind "
    if ($b -match 'n=(\d+).*p50=([\d.]+).*p99=([\d.]+)') {
        $label = if ($kind -eq 'loaded') { 'with 4 CPU-hog threads' } else { 'idle machine' }
        Show ("{0,-24} {1} requests: typical {2:N0} us, 99th percentile {3:N0} us" -f $label, $Matches[1], [double]$Matches[2], [double]$Matches[3])
    }
}
$miss = First '^AGENT_DEADLINE_MISSES='
if ($miss) {
    $n = [int]($miss -replace '.*=', '')
    Show ("decisions slower than 5 ms: $n") ($(if ($n -eq 0) { 'Green' } else { 'Yellow' }))
}

Section "Evidence and overall result"
$chain = First 'chain intact, \d{3,} events'
if ($chain -match 'intact, (\d+) events') { Show "evidence written on QNX verified: $($Matches[1]) hash-chained records intact" Green }
$self = First '^ZG-SELFTEST RESULT'
$boot = First '^ZG-BOOT RESULT'
Show $self ($(if ($self -match 'PASS') { 'Green' } else { 'Red' }))
Show $boot ($(if ($boot -match 'PASS') { 'Green' } else { 'Red' }))
Write-Host ""
