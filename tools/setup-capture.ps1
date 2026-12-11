# One-time setup for USB capture. Run elevated (it re-launches itself as admin).
# - Adds USBPcapCMD to Wireshark's extcap folder so Wireshark lists USBPcap interfaces.
# - Initialises USBPcap's NonStandardHWIDs key (needed to capture on USB 3 root hubs).
# - Creates the Python venv with msgpack for decode.py.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    # Admin part runs in its own elevated window; venv part runs here as the normal user.
    Start-Process powershell.exe -Verb RunAs -Wait -ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-File',"`"$PSCommandPath`"",'-AdminOnly')
}

if ($args -contains '-AdminOnly' -or $isAdmin) {
    $src = 'C:\Program Files\USBPcap\USBPcapCMD.exe'
    $dst = 'C:\Program Files\Wireshark\extcap\USBPcapCMD.exe'
    if (-not (Test-Path $src)) { throw "USBPcap is not installed ($src missing)" }
    Copy-Item $src $dst -Force
    & $src -I | Out-Null
    "extcap + NonStandardHWIDs done" | Set-Content (Join-Path $root 'captures\.setup-admin-ok')
    if ($args -contains '-AdminOnly') { exit 0 }
}

$venv = Join-Path $root '.venv'
if (-not (Test-Path "$venv\Scripts\python.exe")) { py -3.13 -m venv $venv }
& "$venv\Scripts\python.exe" -m pip install --quiet --disable-pip-version-check msgpack
"venv ready: $venv"
if (Test-Path (Join-Path $root 'captures\.setup-admin-ok')) { "admin part ok" } else { "admin part did NOT run (UAC declined?)" }
