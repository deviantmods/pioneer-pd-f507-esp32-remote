# Build + flash the on-target Unity test app, then report results.
# Nothing may be connected to GPIO 4 while tests run.
param([string]$Port = "")
# Port: first USB-serial adapter found (CH340 / CP210x / FTDI / USB Serial) unless -Port is given.
if (-not $Port) {
    $dev = Get-CimInstance Win32_PnPEntity | Where-Object { $_.Name -match '\((COM\d+)\)' -and $_.Name -match 'CH34|CP210|FTDI|USB.?Serial|UART' } | Select-Object -First 1
    if ($dev -and $dev.Name -match '\((COM\d+)\)') { $Port = $Matches[1] } else { Write-Host "No ESP32 USB port found; plug it in or pass -Port COMx"; exit 1 }
    Write-Host "Using $Port"
}

$root = Split-Path -Parent $PSScriptRoot
$testDir = Join-Path $root "test"
$log = Join-Path $testDir "build-flash.log"
$bin = Join-Path $testDir "build\cdchanger_test.bin"

# idf.py refuses to run when started from an MSYS/Git Bash environment.
Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
. C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1 *> $null

# Never test a stale binary: remove it so a failed build cannot be flashed.
Remove-Item $bin -ErrorAction SilentlyContinue
& idf.py -C $testDir -p $Port build flash 2>&1 | Out-File -Encoding utf8 $log
$text = Get-Content $log -Raw
if (-not (Test-Path $bin) -or $text -notmatch "Hash of data verified") {
    Get-Content $log -Tail 40
    Write-Host "run_tests: BUILD/FLASH FAILED (full log: $log)"
    exit 4
}
& $env:IDF_PYTHON_ENV_PATH\Scripts\python.exe (Join-Path $PSScriptRoot "read_tests.py") $Port 120
exit $LASTEXITCODE
