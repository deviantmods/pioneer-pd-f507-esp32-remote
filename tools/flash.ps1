# Build and flash the firmware. Usage: powershell -ExecutionPolicy Bypass -File tools\flash.ps1 [-Port COM11]
param([string]$Port = "COM11")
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
