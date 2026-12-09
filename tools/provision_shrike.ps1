param(
    # Python with mpremote installed. Defaults to the repo .venv; override to
    # use any other environment (e.g. an existing MCUXpresso/SPSDK venv).
    [string]$PythonExe = (Join-Path $PSScriptRoot "..\.venv\Scripts\python.exe")
)

$ErrorActionPreference = "Stop"
$Root = Join-Path $PSScriptRoot ".."

if (-not (Test-Path $PythonExe)) {
    throw "Python not found: $PythonExe. Create .venv (see README) or pass -PythonExe <path>."
}

function Invoke-Mpremote {
    param([string[]]$ArgsList)
    $out = & $PythonExe -m mpremote @ArgsList 2>&1
    if ($LASTEXITCODE -ne 0) { throw "mpremote failed: $($ArgsList -join ' ')`n$out" }
    return ($out | Out-String)
}

Write-Host "=== Checking board filesystem ==="
$listing = Invoke-Mpremote @("fs", "ls")
Write-Host $listing

$hasMain = $listing -match "(?m)^\s*\d+\s+main\.py\s*$"
$hasBak  = $listing -match "(?m)^\s*\d+\s+main\.py\.bak\s*$"

if ($hasMain -and $hasBak) {
    throw "Board already has main.py AND main.py.bak - refusing to overwrite either. Resolve manually (rename/remove one on the board), then re-run."
}
if ($hasMain) {
    Write-Host "=== Existing main.py found: backing it up to main.py.bak (nothing is overwritten) ==="
    Invoke-Mpremote @("exec", "import os; os.rename('main.py', 'main.py.bak'); print('BACKED UP main.py -> main.py.bak')") | Write-Host
} else {
    Write-Host "=== No existing main.py: nothing to back up ==="
}

$Bitstream = Join-Path $Root "upstream\shrike\examples\shrike_picorv32\bitstream\shrike_picorv32.bin"
if (-not (Test-Path $Bitstream)) {
    throw "FPGA bitstream not found at $Bitstream - run: git submodule update --init upstream/shrike"
}

Write-Host "=== Installing els_job_runner.py, main.py launcher, bitstream (from upstream/shrike submodule) ==="
Invoke-Mpremote @("fs", "cp", (Join-Path $Root "shrike\els_job_runner.py"), ":els_job_runner.py") | Write-Host
Invoke-Mpremote @("fs", "cp", (Join-Path $Root "shrike\main.py"), ":main.py") | Write-Host
Invoke-Mpremote @("fs", "cp", $Bitstream, ":shrike_picorv32.bin") | Write-Host

Write-Host "=== Verifying ==="
$listing = Invoke-Mpremote @("fs", "ls")
Write-Host $listing
foreach ($name in @("main.py", "els_job_runner.py", "shrike_picorv32.bin")) {
    if ($listing -notmatch [regex]::Escape($name)) { throw "Missing on board after install: $name" }
}
Write-Host "Provisioning complete. Power-cycle the Shrike, then move its cable to the NXP J11."
