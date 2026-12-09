param(
    [string]$Example = (Join-Path $PSScriptRoot "..\nxp_firmware"),
    [string]$BuildDir = (Join-Path $PSScriptRoot "..\nxp_firmware\build"),
    [string]$Config = "debug",
    [string]$Sdk = "",
    [string]$ArmGccDir = "",
    [string]$CMakeExe = "",
    [string]$NinjaExe = ""
)

$ErrorActionPreference = "Stop"
$ToolsRoot = Join-Path $env:USERPROFILE ".mcuxpressotools"

if (-not $Sdk) {
    $Sdk = $env:MCUX_SDK_PATH
    if (-not $Sdk) { $Sdk = Join-Path $env:USERPROFILE "NXP\frdm_mcxn236\mcuxsdk" }
}
function Find-One($Pattern) {
    $hit = Get-ChildItem -Path $ToolsRoot -Directory -Filter $Pattern -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($hit) { return $hit.FullName }
}
if (-not $ArmGccDir) { $ArmGccDir = Find-One "arm-gnu-toolchain-*" }
if (-not $CMakeExe) {
    $d = Find-One "cmake-*"
    if ($d) { $CMakeExe = Join-Path $d "bin\cmake.exe" }
}
if (-not $NinjaExe) {
    $d = Find-One "ninja-*"
    if ($d) { $NinjaExe = Join-Path $d "ninja.exe" }
}
foreach ($p in @($Sdk, $ArmGccDir, $CMakeExe, $NinjaExe)) {
    if (-not $p -or -not (Test-Path $p)) {
        throw "Missing tool/path: '$p'. Pass -Sdk/-ArmGccDir/-CMakeExe/-NinjaExe or set MCUX_SDK_PATH."
    }
}
$Sdk = $Sdk -replace '\\', '/'
$Board = "frdmmcxn236"
$env:ARMGCC_DIR = ($ArmGccDir -replace '\\', '/')
$env:SdkRootDirPath = $Sdk
$env:BOARD = $Board

Write-Host "=== Configuring ==="
& $CMakeExe -S $Example -B $BuildDir -G Ninja `
    "-DCMAKE_TOOLCHAIN_FILE=$Sdk/cmake/toolchain/armgcc.cmake" `
    "-Dboard=$Board" `
    "-DSdkRootDirPath=$Sdk" `
    "-DCONFIG_TOOLCHAIN=armgcc" `
    "-DCMAKE_BUILD_TYPE=$Config" `
    "-DARMGCC_DIR=$($ArmGccDir -replace '\\','/')" `
    "-Dboard_root=examples/_boards" `
    "-DPrjRootDirPath=$Example" `
    "-DCMAKE_MAKE_PROGRAM=$($NinjaExe -replace '\\','/')"
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }

Write-Host "=== Building ==="
& $CMakeExe --build $BuildDir
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

Get-ChildItem -Path $BuildDir -Filter "*.elf" | Select-Object FullName, Length
Get-ChildItem -Path $BuildDir -Filter "*.bin" | Select-Object FullName, Length
