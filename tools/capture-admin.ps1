# Runs elevated (started by capture.ps1). Captures every USBPcap root hub at once,
# one USBPcapCMD per hub, each to its own .pcap, until the stop file appears.
# If a hub's USBPcapCMD exits early it is logged and restarted into hubN-2.pcap, -3 ...
# (on 2026-12-11 every hub stopped writing 86 s into a session, unnoticed).
# Writes a heartbeat to .alive every second so capture.ps1 can warn when this script is gone.
param([Parameter(Mandatory)][string]$OutDir)
$ErrorActionPreference = 'Stop'
$exe = 'C:\Program Files\USBPcap\USBPcapCMD.exe'
$stop = Join-Path $OutDir '.stop'
$alive = Join-Path $OutDir '.alive'
$log = Join-Path $OutDir 'capture-admin.log'
function Log([string]$m) { "$(Get-Date -Format 'HH:mm:ss.fff') $m" | Add-Content $log }
"started $(Get-Date -Format o)" | Set-Content $log

try {
    # Ask tshark which USBPcap control devices exist (probing \\.\USBPcapN for
    # missing N leaves USBPcapCMD running and printing errors).
    $hubs = & 'C:\Program Files\Wireshark\tshark.exe' -D 2>$null |
        ForEach-Object { if ($_ -match '\\\\\.\\USBPcap(\d+)') { [int]$Matches[1] } } | Sort-Object -Unique

    function Start-Hub([int]$i, [int]$part) {
        # Never overwrite: a second run of this script into the same folder (a restart from
        # capture.ps1) continues with the next free part number.
        do {
            $suffix = if ($part -gt 1) { "-$part" } else { '' }
            $out = Join-Path $OutDir ("hub{0}{1}.pcap" -f $i, $suffix)
            $part++
        } while (Test-Path $out)
        $p = Start-Process $exe -PassThru -WindowStyle Hidden -ArgumentList @('-d', "\\.\USBPcap$i", '-o', "`"$out`"", '-A', '--inject-descriptors', '-b', '16777216')
        Start-Sleep -Milliseconds 300
        if ($p.HasExited) { Log "hub $i part $part failed to start (exit $($p.ExitCode))"; return $null }
        Log "hub $i capturing -> $out (pid $($p.Id))"
        return $p
    }

    $run = @{}   # hub -> @{ p = process; part = n }
    foreach ($i in $hubs) {
        $p = Start-Hub $i 1
        if ($p) { $run[$i] = @{ p = $p; part = 1 } }
    }
    if (-not $run.Count) { Log 'no USBPcap hubs found (reboot after installing USBPcap?)'; exit 1 }
    'ready' | Set-Content (Join-Path $OutDir '.ready')

    $tick = 0
    while (-not (Test-Path $stop)) {
        Start-Sleep -Milliseconds 300
        if (++$tick % 3 -eq 0) { (Get-Date -Format o) | Set-Content $alive }
        foreach ($i in @($run.Keys)) {
            $h = $run[$i]
            if ($h.p.HasExited) {
                Log "hub $i USBPcapCMD exited early (code $($h.p.ExitCode)); restarting"
                $h.part++
                $p = Start-Hub $i $h.part
                if ($p) { $h.p = $p } elseif ($h.part -gt 5) { Log "hub $i given up"; $run.Remove($i) }
            }
        }
    }
    foreach ($h in $run.Values) { if (-not $h.p.HasExited) { Stop-Process -Id $h.p.Id -Force } }
    "stopped $(Get-Date -Format o)" | Add-Content $log
    Remove-Item $stop -ErrorAction SilentlyContinue
} catch {
    Log "ERROR: $_"
    throw
} finally {
    Log 'admin script exiting'
    Remove-Item $alive -ErrorAction SilentlyContinue
}
