<#
Capture HX Edit <-> HX Stomp USB traffic.

Guided (recommended): steps come from docs\sessions\<Session>.txt.
  .\tools\capture.ps1 -Session blocks
Each step is shown on screen and marked in the capture as it appears. Do it, then:
  Enter or d = done, next step     s = skip this step     r = redo (marks it again)
  n = add a note (e.g. "couldn't find that option")     q = stop early
  c = restart the capture if it says it has stopped (it checks before every step)

Free-form: type your own labels.
  .\tools\capture.ps1 -Name something

One UAC prompt starts the capture. Afterwards it prints the decode command.
#>
param([string]$Session, [string]$Name)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

$steps = $null
if ($Session) {
    $file = Join-Path $root "docs\sessions\$Session.txt"
    if (-not (Test-Path $file)) {
        Write-Host "No session file $file. Available:" -ForegroundColor Red
        Get-ChildItem (Join-Path $root 'docs\sessions') -Filter *.txt | ForEach-Object { '  ' + $_.BaseName }
        exit 1
    }
    # Lines: "label | what to do". Blank lines and lines starting with # are ignored.
    $steps = Get-Content $file -Encoding utf8 | Where-Object { $_.Trim() -and -not $_.TrimStart().StartsWith('#') } | ForEach-Object {
        $l, $what = $_ -split '\|', 2
        [pscustomobject]@{ Label = $l.Trim(); What = $(if ($what) { $what.Trim() } else { $l.Trim() }) }
    }
    if (-not $Name) { $Name = $Session }
}
if (-not $Name) { Write-Host 'Give -Session <name> (guided) or -Name <label> (free-form).' -ForegroundColor Red; exit 1 }

$safe = ($Name -replace '[^\w\-]+', '-').Trim('-')
$dir = Join-Path $root ("captures\{0}-{1}" -f (Get-Date -Format 'yyyyMMdd-HHmmss'), $safe)
New-Item -ItemType Directory -Force $dir | Out-Null
$markers = Join-Path $dir 'markers.jsonl'

function Start-Capture {
    Remove-Item "$dir\.ready", "$dir\.alive" -ErrorAction SilentlyContinue
    Start-Process powershell.exe -Verb RunAs -WindowStyle Hidden -ArgumentList @(
        '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSScriptRoot\capture-admin.ps1`"", '-OutDir', "`"$dir`"")
    $t = 0
    while (-not (Test-Path "$dir\.ready")) {
        Start-Sleep -Milliseconds 300; $t++
        if ($t -gt 50) { Write-Host "Capture did not start. See $dir\capture-admin.log" -ForegroundColor Red; return $false }
    }
    $t = 0  # the first heartbeat follows .ready by about a second
    while (-not (Test-Path "$dir\.alive") -and $t -lt 20) { Start-Sleep -Milliseconds 200; $t++ }
    return $true
}

# The capture is alive when the admin script's heartbeat is fresh and the .pcap files keep growing
# (the Stomp streams audio all the time, so its hub file always grows).
$script:lastBytes = 0
function Test-Capture {
    $a = Get-Item "$dir\.alive" -ErrorAction SilentlyContinue
    $bytes = (Get-ChildItem $dir -Filter *.pcap | Measure-Object Length -Sum).Sum
    $grew = $bytes -gt $script:lastBytes
    $script:lastBytes = $bytes
    $fresh = $a -and ((Get-Date) - $a.LastWriteTime).TotalSeconds -lt 5
    if ($fresh -and $grew) {
        Write-Host ("  (capture running, {0:N0} MB)" -f ($bytes / 1MB)) -ForegroundColor DarkGray
        return $true
    }
    Write-Host '  THE CAPTURE HAS STOPPED.' -ForegroundColor Red
    Write-Host '  Press c to restart it (one UAC prompt), then redo this step.' -ForegroundColor Red
    Add-Marker 'capture died'
    return $false
}

if (-not (Start-Capture)) { exit 1 }
Write-Host "Capturing into $dir" -ForegroundColor Green

function Add-Marker([string]$label, [string]$note) {
    $o = [ordered]@{ t = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds() / 1000.0; label = $label }
    if ($note) { $o.note = $note }
    ($o | ConvertTo-Json -Compress) | Add-Content $markers -Encoding utf8
}
Add-Marker 'capture start'

if ($steps) {
    Write-Host "Enter/d = done   s = skip   r = redo   n = note   q = stop`n" -ForegroundColor DarkGray
    $i = 0
    while ($i -lt $steps.Count) {
        $s = $steps[$i]
        [void](Test-Capture)
        Add-Marker $s.Label
        Write-Host ("[{0}/{1}] " -f ($i + 1), $steps.Count) -NoNewline -ForegroundColor Cyan
        Write-Host $s.What
        $next = $false
        while (-not $next) {
            $k = (Read-Host '  ').Trim().ToLower()
            switch ($k) {
                'c' {
                    if (Start-Capture) { Add-Marker 'capture restarted'; Add-Marker "$($s.Label) (redo)"; Write-Host '  capture restarted - do this step again now' -ForegroundColor Green }
                }
                { $_ -in '', 'd' } { $next = $true; $i++ }
                's' { Add-Marker "$($s.Label) (skipped)"; $next = $true; $i++ }
                'r' { Add-Marker "$($s.Label) (redo)"; Write-Host '  marked again - do it now' -ForegroundColor DarkGray }
                'n' { $note = Read-Host '  note'; Add-Marker "$($s.Label) (note)" $note; Write-Host '  noted' -ForegroundColor DarkGray }
                'q' { $next = $true; $i = $steps.Count }
                default { Write-Host '  Enter/d = done, s = skip, r = redo, n = note, c = restart capture, q = stop' -ForegroundColor DarkGray }
            }
        }
    }
    Write-Host 'All steps done.' -ForegroundColor Green
} else {
    while ($true) {
        $l = Read-Host 'label (q = stop)'
        if ($l -eq 'q') { break }
        if ($l) { Add-Marker $l; Write-Host '  marked - do it now' -ForegroundColor DarkGray }
    }
}

[void](Test-Capture)
Add-Marker 'capture stop'
New-Item -ItemType File "$dir\.stop" | Out-Null
$t = 0; while ((Test-Path "$dir\.stop") -and $t -lt 30) { Start-Sleep -Milliseconds 300; $t++ }
Remove-Item "$dir\.ready" -ErrorAction SilentlyContinue
Write-Host "Done: $dir" -ForegroundColor Green
Write-Host "Tell Claude the folder name, or decode it yourself with:"
Write-Host "  .\.venv\Scripts\python.exe tools\decode.py `"$dir`""
