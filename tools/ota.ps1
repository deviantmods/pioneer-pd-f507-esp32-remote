# Build the firmware and install it over Wi-Fi (no USB needed).
# Usage: powershell -ExecutionPolicy Bypass -File tools\ota.ps1 [-Board cdchanger.local | 192.168.1.50] [-NoBuild]
param([string]$Board = "cdchanger.local", [switch]$NoBuild)
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$bin = Join-Path $root "build\cdchanger.bin"

if (-not $NoBuild) {
    Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
    . C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1 *> $null
    idf.py build 2>&1 | Out-File -Encoding utf8 build-ota.log
    if (-not (Select-String -Path build-ota.log -Pattern "Project build complete" -Quiet) -or -not (Test-Path $bin)) {
        Get-Content build-ota.log -Tail 30; Write-Host "ota: BUILD FAILED (see build-ota.log)"; exit 1
    }
}

try { $before = Invoke-RestMethod -TimeoutSec 5 "http://$Board/api/info" }
catch { Write-Host "ota: can't reach http://$Board/ - is the board on?"; exit 1 }
Write-Host "ota: board is running $($before.version) from $($before.slot); uploading $([math]::Round((Get-Item $bin).Length/1KB)) KB..."

$out = & curl.exe -s -w "`n%{http_code}" -X POST -H "X-Confirm: update" -H "Content-Type: application/octet-stream" --data-binary "@$bin" "http://$Board/api/ota"
$code = ($out -split "`n")[-1]
if ($code -ne "200") { Write-Host "ota: upload refused ($code): $($out -split "`n" | Select-Object -First 1)"; exit 1 }
Write-Host "ota: installed; waiting for the board to restart..."

for ($i = 0; $i -lt 60; $i++) {
    Start-Sleep -Seconds 2
    try { $now = Invoke-RestMethod -TimeoutSec 3 "http://$Board/api/info" } catch { continue }
    if ($now.uptime_s -lt 120 -and $now.slot -ne $before.slot) {
        Write-Host "ota: OK - now running $($now.version) from $($now.slot) ($($now.slot_state))"
        exit 0
    }
    if ($now.uptime_s -lt 120 -and $now.slot -eq $before.slot) {
        Write-Host "ota: the new firmware didn't start properly; the board rolled back to $($now.version)"
        exit 2
    }
}
Write-Host "ota: the board hasn't come back after 2 minutes"
exit 3
