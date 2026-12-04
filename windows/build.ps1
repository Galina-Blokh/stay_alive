[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$outputDir = Join-Path (Split-Path $PSScriptRoot -Parent) 'build'
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $locator = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $locator)) {
        throw 'Install Visual Studio C++ Build Tools with the Windows SDK, or run from an x64 developer shell.'
    }
    $install = & $locator -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $install) { throw 'The x64 Visual C++ toolchain was not found.' }
    Import-Module (Join-Path $install 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $install -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
}
if (-not (Get-Command rc.exe -ErrorAction SilentlyContinue)) { throw 'The Windows SDK resource compiler is required.' }

New-Item -ItemType Directory -Path $outputDir -Force | Out-Null
Push-Location $PSScriptRoot
try {
    $resource = Join-Path $outputDir 'StayAlive.res'
    $object = Join-Path $outputDir 'StayAlive.obj'
    $exe = Join-Path $outputDir 'StayAlive.exe'
    & rc.exe /nologo /fo $resource StayAlive.rc
    if ($LASTEXITCODE) { throw 'Resource compilation failed.' }
    & cl.exe /nologo /std:c++17 /O1 /MT /W4 /WX /utf-8 /DUNICODE /D_UNICODE "/Fo$object" "/Fe$exe" StayAlive.cpp $resource /link /SUBSYSTEM:WINDOWS /MACHINE:X64 /MANIFEST:NO /INCREMENTAL:NO /OPT:REF /OPT:ICF user32.lib gdi32.lib comctl32.lib shcore.lib shell32.lib wtsapi32.lib
    if ($LASTEXITCODE) { throw 'Windows build failed. Use an x64 toolchain.' }
    Write-Output $exe
} finally {
    Pop-Location
}
