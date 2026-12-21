# Build and flash the firmware. Usage: powershell -ExecutionPolicy Bypass -File tools\flash.ps1 [-Port COMx]
param([string]$Port = "")
# Port: first USB-serial adapter found (CH340 / CP210x / FTDI / USB Serial) unless -Port is given.
if (-not $Port) {
    $dev = Get-CimInstance Win32_PnPEntity | Where-Object { $_.Name -match '\((COM\d+)\)' -and $_.Name -match 'CH34|CP210|FTDI|USB.?Serial|UART' } | Select-Object -First 1
    if ($dev -and $dev.Name -match '\((COM\d+)\)') { $Port = $Matches[1] } else { Write-Host "No ESP32 USB port found; plug it in or pass -Port COMx"; exit 1 }
    Write-Host "Using $Port"
}

$root = Split-Path -Parent $PSScriptRoot
Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
. C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1 *> $null
Set-Location $root
idf.py -p $Port build flash 2>&1 | Out-File -Encoding utf8 build-flash.log
$text = Get-Content build-flash.log -Raw
if ($text -notmatch "Hash of data verified") {
    Get-Content build-flash.log -Tail 30
    Write-Host "flash: FAILED (see build-flash.log)"
    exit 1
}
Write-Host "flash: OK"
