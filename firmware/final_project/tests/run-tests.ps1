param([string]$Compiler = 'g++')
$ErrorActionPreference = 'Stop'

$repositoryPath = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..\..')).Path
$sourcePath = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\FinalProject')).Path
$buildPath = Join-Path $repositoryPath 'tmp\final-project-host-tests'
New-Item -ItemType Directory -Force -Path $buildPath | Out-Null
$commonArgs = @('-std=c++17', '-Wall', '-Wextra', '-Werror', '-pedantic', '-O2',
    '-I', (Join-Path $PSScriptRoot 'stubs'), '-I', $sourcePath)

# Compile the gesture logic without the wand's I2C hardware. The wand app test
# supplies imu_begin/imu_read at the component boundary instead.
$imuObject = Join-Path $buildPath 'imu_detector.o'
& $Compiler @commonArgs '-DBOPIT_ROLE_WAND=0' '-c' (Join-Path $sourcePath 'imu.cpp') '-o' $imuObject
if ($LASTEXITCODE -ne 0) { throw "Gesture test compilation failed (exit $LASTEXITCODE)." }

function Run-HostTest([string]$Name, [string[]]$Sources, [string[]]$ExtraArgs = @()) {
    $executablePath = Join-Path $buildPath "$Name.exe"
    $sourceFiles = @($Sources | ForEach-Object { Join-Path $sourcePath $_ })
    $compileArgs = $commonArgs + $ExtraArgs + @((Join-Path $PSScriptRoot "$Name.cpp")) +
        $sourceFiles + @('-o', $executablePath)
    & $Compiler @compileArgs
    if ($LASTEXITCODE -ne 0) { throw "$Name compilation failed (exit $LASTEXITCODE)." }
    & $executablePath
    if ($LASTEXITCODE -ne 0) { throw "$Name failed (exit $LASTEXITCODE)." }
}

Run-HostTest 'test_firmware' @('game.cpp', 'hall.cpp', 'force.cpp', 'button.cpp') @($imuObject)
Run-HostTest 'test_book_app' @('book.cpp', 'game.cpp', 'hall.cpp', 'button.cpp') @('-DBOPIT_ROLE_WAND=0')
Run-HostTest 'test_wand_app' @('wand.cpp', 'force.cpp', 'led.cpp') @('-DBOPIT_ROLE_WAND=1', '-DARDUINO_USB_CDC_ON_BOOT=1', $imuObject)
