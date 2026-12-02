# Build + flash the on-target Unity test app, then report results.
# Nothing may be connected to GPIO 4 while tests run.
param([string]$Port = "COM11")
$root = Split-Path -Parent $PSScriptRoot
. C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1 *> $null
$log = Join-Path $root "test\build-flash.log"
New-Item -ItemType Directory -Force (Join-Path $root "test") | Out-Null
& idf.py -C (Join-Path $root "test") -p $Port build flash *> $log
if ($LASTEXITCODE -ne 0) {
    Get-Content $log -Tail 40
    Write-Host "run_tests: BUILD/FLASH FAILED (full log: $log)"
    exit 4
}
& $env:IDF_PYTHON_ENV_PATH\Scripts\python.exe (Join-Path $PSScriptRoot "read_tests.py") $Port 120
exit $LASTEXITCODE
