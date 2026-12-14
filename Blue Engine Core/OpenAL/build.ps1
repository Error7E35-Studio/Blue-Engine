# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
param(
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [ValidateSet('x64','Win32')][string]$Platform = 'x64',
    [ValidateSet('Build','Rebuild','Clean')][string]$Action = 'Build'
)
$ErrorActionPreference = 'Stop'
$openALRoot = $PSScriptRoot
$workspaceRoot = [IO.Path]::GetFullPath((Join-Path $openALRoot '..\..'))
$buildRoot = Join-Path $openALRoot "build\$Platform"
$outputRoot = Join-Path $workspaceRoot "$Platform\$Configuration"
# Keep nested MSBuild/CMake temporary files in this project's writable build tree.
$openALTemp = Join-Path $buildRoot '.tmp'
New-Item -ItemType Directory -Path $openALTemp -Force | Out-Null
$env:TEMP = $openALTemp
$env:TMP = $openALTemp
$cmakeExe = Join-Path $openALRoot '..\bgfx\source-build\tools\cmake-3.31.6-windows-x86_64\bin\cmake.exe'
if (!(Test-Path -LiteralPath $cmakeExe)) {
    $found = Get-Command cmake.exe -ErrorAction SilentlyContinue
    if (!$found) { throw 'CMake is missing. Install the VS C++ CMake tools or restore the bundled bgfx CMake.' }
    $cmakeExe = $found.Source
}
function Invoke-CMake([string[]]$Arguments) {
    & $cmakeExe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "OpenAL CMake failed: exit $LASTEXITCODE" }
}
if ($Action -eq 'Clean') {
    if (Test-Path -LiteralPath (Join-Path $buildRoot 'CMakeCache.txt')) {
        Invoke-CMake @('--build', $buildRoot, '--config', $Configuration, '--target', 'clean')
    }
    # Only this project's named artifacts are removed; no recursive deletion.
    foreach ($name in @('OpenAL32.dll','OpenAL32.lib','OpenAL32.pdb','OpenAL32.exp')) {
        $artifact = Join-Path $outputRoot $name
        if (Test-Path -LiteralPath $artifact) { Remove-Item -LiteralPath $artifact }
    }
    exit 0
}
Invoke-CMake @('-S',(Join-Path $openALRoot 'openal-soft-1.25.2'),'-B',$buildRoot,
    '-G','Visual Studio 17 2022','-A',$Platform,'-T','v143',
    '-DLIBTYPE=SHARED','-DALSOFT_UTILS=OFF','-DALSOFT_EXAMPLES=OFF','-DALSOFT_TESTS=OFF',
    '-DALSOFT_INSTALL=OFF','-DALSOFT_ENABLE_MODULES=OFF','-DALSOFT_BUILD_ROUTER=OFF',
    '-DALSOFT_UPDATE_BUILD_VERSION=OFF','-DFORCE_STATIC_VCRT=ON')
$buildArgs = @('--build',$buildRoot,'--config',$Configuration,'--target','OpenAL','--parallel','4')
if ($Action -eq 'Rebuild') { $buildArgs += '--clean-first' }
Invoke-CMake $buildArgs
$builtDLL = Join-Path $buildRoot "$Configuration\OpenAL32.dll"
if (!(Test-Path -LiteralPath $builtDLL)) { throw "OpenAL DLL was not generated: $builtDLL" }
New-Item -ItemType Directory -Path $outputRoot -Force | Out-Null
foreach ($name in @('OpenAL32.dll','OpenAL32.lib','OpenAL32.pdb','OpenAL32.exp')) {
    $built = Join-Path $buildRoot "$Configuration\$name"
    if (Test-Path -LiteralPath $built) { Copy-Item -LiteralPath $built -Destination (Join-Path $outputRoot $name) -Force }
}
Write-Host "[OpenAL] Built shared library: $(Join-Path $outputRoot 'OpenAL32.dll')"
