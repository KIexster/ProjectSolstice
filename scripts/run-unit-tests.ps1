# Builds and runs the Solstice Core unit tests with the MSVC toolset from Build Tools 18.
# Output goes outside the repository (default F:\Compilaciones\ProjectSolstice\tests).
param(
    [string]$OutputDirectory = 'F:\Compilaciones\ProjectSolstice\tests'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -version '[18.0,19.0)' -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if (-not $vs) { throw 'Visual Studio / Build Tools 18 with the C++ toolset was not found.' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
New-Item -ItemType Directory -Force $OutputDirectory | Out-Null

$sources = @(
    'tests\unit\solstice_core_tests.cpp',
    'Sunrise\src\solstice\core\module_registry.cpp',
    'Sunrise\src\solstice\config\solstice_config.cpp',
    'Sunrise\src\solstice\compatibility\client_identity.cpp',
    'Sunrise\src\core\json\json_reader_number.cpp',
    'Sunrise\src\core\json\json_reader_scalar.cpp',
    'Sunrise\src\core\json\json_reader_structure.cpp'
) | ForEach-Object { '"' + (Join-Path $repo $_) + '"' }

$exe = Join-Path $OutputDirectory 'solstice_core_tests.exe'
$installer = Split-Path -Parent $vswhere
$command = "set `"PATH=%PATH%;$installer`" && `"$vcvars`" >nul && cl /nologo /std:c++20 /EHsc /W4 /WX /permissive- /utf-8 /O2 " +
    "/Fo`"$OutputDirectory\\`" /Fe`"$exe`" $($sources -join ' ')"
cmd /c $command
if ($LASTEXITCODE -ne 0) { throw "Compilation failed ($LASTEXITCODE)." }
& $exe
exit $LASTEXITCODE
