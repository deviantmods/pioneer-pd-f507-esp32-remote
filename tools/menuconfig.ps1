# Open ESP-IDF menuconfig for this project (set Wi-Fi under "CD Changer").
# Run: powershell -ExecutionPolicy Bypass -File tools\menuconfig.ps1
Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
. C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1 *> $null
Set-Location (Split-Path -Parent $PSScriptRoot)
idf.py menuconfig
