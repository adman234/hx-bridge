# Runs elevated (started by capture.ps1). Captures every USBPcap root hub at once,
# one USBPcapCMD per hub, each to its own .pcap, until the stop file appears.
param([Parameter(Mandatory)][string]$OutDir)
$ErrorActionPreference = 'Stop'
$exe = 'C:\Program Files\USBPcap\USBPcapCMD.exe'
$stop = Join-Path $OutDir '.stop'
$log = Join-Path $OutDir 'capture-admin.log'
"started $(Get-Date -Format o)" | Set-Content $log

# Ask tshark which USBPcap control devices exist (probing \\.\USBPcapN for
# missing N leaves USBPcapCMD running and printing errors).
$hubs = & 'C:\Program Files\Wireshark\tshark.exe' -D 2>$null |
    ForEach-Object { if ($_ -match '\\\\\.\\USBPcap(\d+)') { [int]$Matches[1] } } | Sort-Object -Unique
$procs = @()
foreach ($i in $hubs) {
    $dev = "\\.\USBPcap$i"
    $out = Join-Path $OutDir ("hub{0}.pcap" -f $i)
    $p = Start-Process $exe -PassThru -WindowStyle Hidden -ArgumentList @('-d', $dev, '-o', "`"$out`"", '-A', '--inject-descriptors', '-b', '16777216')
    Start-Sleep -Milliseconds 300
    if ($p.HasExited) { "hub $i failed to start (exit $($p.ExitCode))" | Add-Content $log; continue }
    $procs += $p
    "hub $i capturing -> $out (pid $($p.Id))" | Add-Content $log
}
if (-not $procs) { "no USBPcap hubs found (reboot after installing USBPcap?)" | Add-Content $log; exit 1 }
"ready" | Set-Content (Join-Path $OutDir '.ready')

while (-not (Test-Path $stop)) { Start-Sleep -Milliseconds 300 }
foreach ($p in $procs) { if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force } }
"stopped $(Get-Date -Format o)" | Add-Content $log
Remove-Item $stop -ErrorAction SilentlyContinue
