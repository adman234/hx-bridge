<#
Guided session that maps settings changed on the Stomp itself, through the bridge's log (no USB
capture, no cable swap). Steps come from docs\sessions\<Session>.txt ("label | what to do").

  .\tools\settings_map.ps1 -Session settings-map [-Bridge <bridge address>]

After each step it reads the bridge's /log and shows the settings that changed (notification 22,
logged as "setting <id> <name> = <value>"), so you see at once that it worked.
  Enter/d = done, next step   s = skip   r = redo   n = add a note   q = stop
Everything goes to captures\<date>-<session>\settings.jsonl (one line per step).
#>
param([Parameter(Mandatory)][string]$Session, [string]$Bridge = 'hx-bridge.local')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$file = Join-Path $root "docs\sessions\$Session.txt"
if (-not (Test-Path $file)) { Write-Host "No session file $file" -ForegroundColor Red; exit 1 }
$steps = Get-Content $file -Encoding utf8 | Where-Object { $_.Trim() -and -not $_.TrimStart().StartsWith('#') } | ForEach-Object {
    $l, $what = $_ -split '\|', 2
    [pscustomobject]@{ Label = $l.Trim(); What = $what.Trim() }
}
$dir = Join-Path $root ("captures\{0}-{1}" -f (Get-Date -Format 'yyyyMMdd-HHmmss'), $Session)
New-Item -ItemType Directory -Force $dir | Out-Null
$out = Join-Path $dir 'settings.jsonl'

# Log lines look like "   123.45  setting 73 SnapshotEdits = 0" (seconds since the bridge started).
$script:lastT = -1.0
function Get-NewLines {
    try { $log = (Invoke-WebRequest -UseBasicParsing -TimeoutSec 5 "http://$Bridge/log").Content }
    catch { Write-Host "  could not read http://$Bridge/log ($_)" -ForegroundColor Red; return @() }
    $new = @()
    foreach ($line in $log -split "`n") {
        if ($line -match '^\s*(\d+\.\d+)\s+(.*)$') {
            $t = [double]$Matches[1]
            if ($t -gt $script:lastT) { $new += [pscustomobject]@{ t = $t; text = $Matches[2].TrimEnd() } }
        }
    }
    if ($new) { $script:lastT = ($new | Measure-Object t -Maximum).Maximum }
    return $new
}
function Save-Step($label, $note, $lines) {
    $o = [ordered]@{ label = $label; time = (Get-Date -Format o) }
    if ($note) { $o.note = $note }
    $o.settings = @($lines | Where-Object { $_.text -like 'setting *' } | ForEach-Object { $_.text })
    $o.other = @($lines | Where-Object { $_.text -like 'notify *' -and $_.text -notlike 'notify 22:*' } | ForEach-Object { $_.text })
    ($o | ConvertTo-Json -Compress -Depth 4) | Add-Content $out -Encoding utf8
    # Show what changed: per setting, the values in order.
    $seen = [ordered]@{}
    foreach ($s in $o.settings) {
        if ($s -match '^setting (\d+) (\S+) = (\S+)') {
            $k = "$($Matches[1]) $($Matches[2])"
            if (-not $seen.Contains($k)) { $seen[$k] = @() }
            $seen[$k] += $Matches[3]
        }
    }
    if ($seen.Count) { foreach ($k in $seen.Keys) { Write-Host ("  saw {0}: {1}" -f $k, ($seen[$k] -join ' > ')) -ForegroundColor Green } }
    elseif ($o.other.Count) { Write-Host "  saw $($o.other.Count) other notification(s), no setting changes" -ForegroundColor Yellow }
    else { Write-Host '  saw no changes' -ForegroundColor Yellow }
}

[void](Get-NewLines)  # start from now
Write-Host "Saving into $dir" -ForegroundColor Green
Write-Host "Enter/d = done   s = skip   r = redo   n = note   q = stop`n" -ForegroundColor DarkGray
$i = 0
while ($i -lt $steps.Count) {
    $s = $steps[$i]
    Write-Host ("[{0}/{1}] " -f ($i + 1), $steps.Count) -NoNewline -ForegroundColor Cyan
    Write-Host $s.What
    $note = $null
    $next = $false
    while (-not $next) {
        $k = (Read-Host '  ').Trim().ToLower()
        switch ($k) {
            { $_ -in '', 'd' } { Save-Step $s.Label $note (Get-NewLines); $next = $true; $i++ }
            's' { Save-Step "$($s.Label) (skipped)" $note (Get-NewLines); $next = $true; $i++ }
            'r' { [void](Get-NewLines); Write-Host '  cleared - do it again now' -ForegroundColor DarkGray }
            'n' { $note = (($note, (Read-Host '  note')) | Where-Object { $_ }) -join ' / '; Write-Host '  noted' -ForegroundColor DarkGray }
            'q' { Save-Step "$($s.Label) (stopped)" $note (Get-NewLines); $next = $true; $i = $steps.Count }
            default { Write-Host '  Enter/d = done, s = skip, r = redo, n = note, q = stop' -ForegroundColor DarkGray }
        }
    }
}
Write-Host "Done: $dir" -ForegroundColor Green
