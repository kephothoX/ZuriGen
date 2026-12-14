# ---------------------------------------------------------------------------
# prepare-demo.ps1 -- get everything ready before you press "record".
#
#   pwsh demo/prepare-demo.ps1              # build, start the dashboard, open the browser
#   pwsh demo/prepare-demo.ps1 -RunTarget   # also refresh the QNX results (3-5 minutes)
#   pwsh demo/prepare-demo.ps1 -Check       # only check that the demo material is in place
#                                           # (no build, no dashboard started or stopped)
#
# What it does:
#   1. builds the host programs (quietly) if anything changed
#   2. checks the QNX results in evidence/qnx-run/console.log are present and passing
#   3. starts zg-dashboard in its own window and loads the five-robot session
#      ("Five robots, three obstructed"), the one the video starts from
#   4. opens the dashboard in your browser and prints the recording checklist
# ---------------------------------------------------------------------------
param([switch]$RunTarget, [switch]$Check, [int]$Port = 8765)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Push-Location $root
try {
    if ($Check) {
        # Everything the video needs, without touching any running program.
        $problems = @()
        foreach ($p in 'demo/DEMO_SCRIPT.md', 'demo/narration.txt', 'demo/show-qnx-results.ps1', 'apps/zg-dashboard/web/index.html') {
            if (-not (Test-Path $p)) { $problems += "missing $p" }
        }
        $presets = Get-Content 'apps/zg-dashboard/src/dashboard_app.cpp' -Raw
        foreach ($id in 'five-robots-three-stopped', 'site-stop', 'estop-and-site-stop') {
            if ($presets -notmatch [regex]::Escape("`"$id`"")) { $problems += "dashboard has no preset $id" }
        }
        $web = Get-Content 'apps/zg-dashboard/web/index.html' -Raw
        foreach ($id in 'btn-site-stop', 'btn-site-clear', 'site-stop-banner') {
            if ($web -notmatch $id) { $problems += "dashboard page has no #$id" }
        }
        $log = 'evidence/qnx-run/console.log'
        if (-not (Test-Path $log) -or -not (Select-String -Path $log -Pattern 'ZG-BOOT RESULT: PASS' -Quiet)) {
            $problems += 'no passing QNX run in evidence/qnx-run/console.log'
        }
        $words = (Get-Content 'demo/narration.txt' -Raw -Encoding UTF8 | Measure-Object -Word).Words
        Write-Host ("narration: {0} words (about {1:N1} minutes at 150 words a minute)" -f $words, ($words / 150))
        if ($problems) { $problems | ForEach-Object { Write-Warning $_ }; throw "demo check failed" }
        Write-Host "DEMO CHECK OK"
        return
    }
    Write-Host "1/4 building host programs..."
    cmake --preset host-release *> "$env:TEMP\zg-demo-configure.log"
    cmake --build --preset host-release *> "$env:TEMP\zg-demo-build.log"
    if ($LASTEXITCODE -ne 0) { throw "build failed; see $env:TEMP\zg-demo-build.log" }

    if ($RunTarget) {
        Write-Host "2/4 refreshing the QNX run (3-5 minutes)..."
        pwsh -NoProfile -File targets/qnx/run-on-target.ps1 | Select-String 'ON-TARGET RESULT' | ForEach-Object Line
    } else {
        Write-Host "2/4 checking the last QNX run..."
    }
    $log = 'evidence/qnx-run/console.log'
    if (-not (Test-Path $log) -or -not (Select-String -Path $log -Pattern 'ZG-BOOT RESULT: PASS' -Quiet)) {
        Write-Warning "No passing QNX run on record. Run: pwsh demo/prepare-demo.ps1 -RunTarget"
    } else {
        $age = (Get-Date) - (Get-Item $log).LastWriteTime
        Write-Host ("    last QNX run passed, {0:N0} hours ago" -f $age.TotalHours)
    }

    Write-Host "3/4 starting the dashboard on port $Port..."
    # Only our own dashboard is stopped, so the port is free and the session is clean.
    Get-Process zg-dashboard -ErrorAction SilentlyContinue | Stop-Process
    $exe = Join-Path $root 'build\host-release\apps\zg-dashboard\zg-dashboard.exe'
    Start-Process -FilePath $exe -ArgumentList @('--port', "$Port") -WorkingDirectory $root
    $base = "http://127.0.0.1:$Port"
    $ready = $false
    foreach ($i in 1..20) {
        try { Invoke-RestMethod "$base/api/health" -TimeoutSec 2 | Out-Null; $ready = $true; break } catch { Start-Sleep -Milliseconds 300 }
    }
    if (-not $ready) { throw "dashboard did not start on $base" }
    Invoke-RestMethod -Method Post "$base/api/session?scenario=five-robots-three-stopped" -Headers @{ 'X-ZG-Request' = '1' } | Out-Null

    Write-Host "4/4 opening $base"
    Start-Process $base

    Write-Host ""
    Write-Host "Ready to record. Before you start:" -ForegroundColor Cyan
    Write-Host "  - browser zoom 90-100 %, window about 1600 x 1000, bookmarks bar hidden"
    Write-Host "  - a PowerShell window in this folder, font size 16+, cleared (cls)"
    Write-Host "  - follow demo/DEMO_SCRIPT.md; narration is in demo/narration.txt"
    Write-Host "  - the dashboard opens on Five robots, three obstructed; the site-wide STOP card is below the fault buttons"
    Write-Host "  - QNX scene: pwsh demo/show-qnx-results.ps1"
} finally {
    Pop-Location
}
