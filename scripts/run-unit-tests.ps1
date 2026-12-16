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
    'Sunrise\src\client\hooks\graphics\renderer\select_key_light_math.cpp',
    'Sunrise\src\solstice\compatibility\client_identity.cpp',
    'Sunrise\src\core\settings\steam\persona_name.cpp',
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
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# The fixture creates its own Solstice/scripts and Sunrise/campaigns.ini beside the test binary.
$campaign = Join-Path $OutputDirectory ('red-war-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $campaign | Out-Null
$source = Join-Path $repo 'Sunrise\src'
$test = Join-Path $repo 'tests\unit\red_war_tests.cpp'
$sqlite = Join-Path $repo 'Sunrise\vendor\sqlite'
$database = Join-Path $repo 'Sunrise\resources\database'
Push-Location $campaign
try {
    $command = "call `"$vcvars`" >nul && cl /nologo /c /w `"$sqlite\sqlite3.c`" && " +
        "cl /nologo /std:c++20 /EHsc /W4 /WX /permissive- /utf-8 /I`"$sqlite`" /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I`"$source`" " +
        "`"$source\state\investment\investment_account_store.cpp`" " +
        "`"$source\state\investment\investment_inventory_store.cpp`" " +
        "`"$source\state\investment\investment_settings_store.cpp`" " +
        "`"$source\state\account\account_state.cpp`" `"$source\state\account\settings\settings_state.cpp`" " +
        "`"$source\state\account\inventory\inventory_state.cpp`" " +
        "`"$source\state\runtime\state_account_roster_runtime.cpp`" " +
        "`"$source\state\investment\investment_database.cpp`" " +
        "`"$test`" `"$source\client\activity\red_war.cpp`" " +
        "`"$source\core\filesystem\path.cpp`" /Fe:red_war_tests.exe sqlite3.obj /link /STACK:8388608"
    cmd /c $command
    if ($LASTEXITCODE -ne 0) { throw "Campaign test compilation failed ($LASTEXITCODE)." }
    & .\red_war_tests.exe $database
    if ($LASTEXITCODE -ne 0) { throw "Campaign tests failed ($LASTEXITCODE)." }
} finally {
    Pop-Location
}

# Exercise the content verifier and the real SHA-256 updater separately in disposable folders.
$launcher = Join-Path $repo 'tools\launcher'
foreach ($suite in @(
    @{ Test = 'campaign_content_test'; Source = 'campaign_content' },
    @{ Test = 'component_updates_test'; Source = 'update_client' },
    @{ Test = 'player_name_test'; Source = 'player_name game_language'; Defines = '/DUNICODE /D_UNICODE' }
)) {
    $scratch = Join-Path $OutputDirectory ($suite.Test + '-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory $scratch | Out-Null
    Push-Location $scratch
    try {
        $testPath = Join-Path $launcher ("tests\{0}.cpp" -f $suite.Test)
        $unitPaths = ($suite.Source -split ' ' | ForEach-Object { '"' + (Join-Path $launcher ("src\{0}.cpp" -f $_)) + '"' }) -join ' '
        $command = 'call "{0}" >nul && cl /nologo /std:c++20 /EHsc /W4 /WX /permissive- /utf-8 /DNOMINMAX /DWIN32_LEAN_AND_MEAN {3} "{1}" {2} /Fe:check.exe /link bcrypt.lib winhttp.lib' -f $vcvars, $testPath, $unitPaths, $suite.Defines
        cmd /c $command
        if ($LASTEXITCODE -ne 0) { throw "Build failed for $($suite.Test)." }
        & .\check.exe
        if ($LASTEXITCODE -ne 0) { throw "Test failed for $($suite.Test)." }
    } finally {
        Pop-Location
    }
}
