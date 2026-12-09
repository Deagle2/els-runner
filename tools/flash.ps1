param(
    [string]$Elf = (Join-Path $PSScriptRoot "..\nxp_firmware\build\host_cdc_bm.elf"),
    [string]$Target = "mcxn236vdf",
    [string]$PyOcd = ""
)

$ErrorActionPreference = "Stop"
$env:PYTHONIOENCODING = "utf8"

if (-not $PyOcd) {
    $venv = Get-ChildItem -Path (Join-Path $env:USERPROFILE ".mcuxpressotools") `
        -Directory -Filter ".mcux-venv-*" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($venv) { $PyOcd = Join-Path $venv.FullName "Scripts\pyocd.exe" }
}
if (-not $PyOcd -or -not (Test-Path $PyOcd)) {
    throw "pyocd.exe not found. Pass -PyOcd <path> (install pyOCD in your MCUXpresso Python env)."
}
if (-not (Test-Path $Elf)) { throw "ELF not found: $Elf (build first with tools\build.ps1)" }

Write-Host "=== Flashing $Elf ==="
& $PyOcd flash -t $Target $Elf
if ($LASTEXITCODE -ne 0) { throw "Flash failed" }

Write-Host "=== Resetting ==="
& $PyOcd reset -t $Target
Write-Host "Flash complete. Open the MCU-Link VCom serial port at 115200 baud to see the boot log."
