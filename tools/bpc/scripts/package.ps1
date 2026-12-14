# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
param(
    [Parameter(Mandatory=$true)][string]$BuildDirectory,
    [Parameter(Mandatory=$true)][string]$QtDirectory,
    [ValidateSet('Release')][string]$Configuration='Release',
    [string]$OutputDirectory=''
)
$ErrorActionPreference='Stop'
$taskRoot=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\..'))
$taskBuild=[IO.Path]::GetFullPath((Join-Path $taskRoot $BuildDirectory))
$taskQt=[IO.Path]::GetFullPath((Join-Path $taskRoot $QtDirectory))
function Read-Machine([string]$File) {
    $stream=[IO.File]::OpenRead($File)
    try {
        $reader=[IO.BinaryReader]::new($stream)
        $stream.Position=0x3c
        $offset=$reader.ReadInt32()
        $stream.Position=$offset
        if($reader.ReadUInt32() -ne 0x4550) { throw "Not a PE executable: $File" }
        return $reader.ReadUInt16()
    } finally { $stream.Dispose() }
}
$taskExe=Join-Path $taskBuild "$Configuration\bpc.exe"
$taskMachine=Read-Machine $taskExe
if($taskMachine -eq 0x8664) { $taskArch='amd64' }
elseif($taskMachine -eq 0x14c) { $taskArch='x86' }
else { throw 'Only the validated Windows x86/AMD64 packages are supported here.' }
if((Read-Machine (Join-Path $taskQt 'bin\Qt5Core.dll')) -ne $taskMachine) { throw 'Qt and BPC architectures differ.' }
if((Read-Machine (Join-Path $taskBuild "$Configuration\bpc-cli.exe")) -ne $taskMachine) { throw 'GUI and CLI architectures differ.' }
$taskDestination=Join-Path $taskRoot "tools\bpc\dist\bpc-qt-$taskArch"
if($OutputDirectory) { $taskDestination=[IO.Path]::GetFullPath((Join-Path $taskRoot $OutputDirectory)) }
New-Item -ItemType Directory -Force -Path $taskDestination | Out-Null
foreach($name in @('bpc.exe','bpc-cli.exe')) {
    Copy-Item -LiteralPath (Join-Path $taskBuild "$Configuration\$name") -Destination (Join-Path $taskDestination $name) -Force
}
$taskDeploy=Join-Path $taskQt 'bin\windeployqt.exe'
if(Test-Path -LiteralPath $taskDeploy) {
    & $taskDeploy --release --no-translations --no-compiler-runtime --no-opengl-sw --no-system-d3d-compiler (Join-Path $taskDestination 'bpc.exe') (Join-Path $taskDestination 'bpc-cli.exe')
    if($LASTEXITCODE -ne 0) { throw "windeployqt failed: $LASTEXITCODE" }
} else {
    # The official minimal qtbase archive omits Qt Tools/windeployqt.
    # BPC links only these four modules and uses the raster Widgets frontend.
    foreach($name in @('Qt5Core.dll','Qt5Gui.dll','Qt5Widgets.dll','Qt5Xml.dll')) {
        $taskLibrary=Join-Path $taskQt "bin\$name"
        if((Read-Machine $taskLibrary) -ne $taskMachine) { throw "Architecture mismatch: $name" }
        Copy-Item -LiteralPath $taskLibrary -Destination (Join-Path $taskDestination $name) -Force
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $taskDestination 'platforms') | Out-Null
    Copy-Item -LiteralPath (Join-Path $taskQt 'plugins\platforms\qwindows.dll') -Destination (Join-Path $taskDestination 'platforms\qwindows.dll') -Force
}
"[Paths]`nPlugins=." | Set-Content -LiteralPath (Join-Path $taskDestination 'qt.conf') -Encoding ASCII
Copy-Item -LiteralPath (Join-Path $taskRoot 'tools\bpc\README.md') -Destination (Join-Path $taskDestination 'README.md') -Force
Copy-Item -LiteralPath (Join-Path $taskRoot 'tools\bpc\NATIVE.md') -Destination (Join-Path $taskDestination 'NATIVE.md') -Force
@"
BPC Qt development package: $taskArch
Minimum design target: Windows 7 SP1. Actual Windows 7 qualification is pending.
Qt 5.15.2 is dynamically linked. Qt licensing: https://www.qt.io/licensing/
This package requires a matching compatible MSVC runtime; no system runtime was copied automatically.
Do not substitute x86 and AMD64 DLLs or platform plugins.
"@ | Set-Content -LiteralPath (Join-Path $taskDestination 'PACKAGE.txt') -Encoding UTF8
Write-Output $taskDestination
