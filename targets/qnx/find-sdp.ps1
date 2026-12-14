# ---------------------------------------------------------------------------
# find-sdp.ps1 -- locate the QNX SDP 8.0 install (dot-source, then call
# Find-QnxSdp).  Order: explicit -Sdp argument, $env:QNX_BASE, then the
# common QNX Software Center install folders under the user profile.
# ---------------------------------------------------------------------------
function Find-QnxSdp([string]$Explicit) {
    $candidates = @()
    if ($Explicit)        { $candidates += $Explicit }
    if ($env:QNX_BASE)    { $candidates += $env:QNX_BASE }
    $candidates += @(
        (Join-Path $env:USERPROFILE 'qnx800'),
        (Join-Path $env:USERPROFILE 'qnx800_2')
    )
    foreach ($c in $candidates) {
        if ($c -and (Test-Path (Join-Path $c 'qnxsdp-env.bat'))) {
            return (Resolve-Path $c).Path
        }
    }
    throw ("QNX SDP 8.0 not found (looked for qnxsdp-env.bat in: " +
           ($candidates -join ', ') + "). Pass -Sdp <path> or set QNX_BASE.")
}
