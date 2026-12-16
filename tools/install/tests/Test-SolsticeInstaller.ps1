#requires -Version 7
<#
.SYNOPSIS
Exercises Install-Solstice.ps1 against a disposable copy of a game folder. Never touches the real game.
.DESCRIPTION
Builds a release with New-SolsticeRelease.ps1, creates <WorkDirectory>\game with a copy of destiny2.exe,
a stand-in bin\x64\steam_api64.dll and root steam_api64.dll, then checks: -WhatIf changes nothing,
install places the DLL and moves the root copy aside, Sunrise data is kept, -Restore undoes the latest
transaction, -Uninstall returns the original files, bin\x64\Sunrise\scripts (with a stand-in .git) moves
whole to bin\x64\Solstice\scripts and back on restore, the SunriseMissions scripts are added only where
missing (an empty or custom script is kept, and an empty one triggers the warning), and a tampered
payload or campaign script is refused.
.EXAMPLE
.\Test-SolsticeInstaller.ps1 -GameExe 'F:\Games\Destiny 2\destiny2.exe' -PreviousDll 'F:\Games\Destiny 2\bin\x64\steam_api64.dll'
#>
param(
    [Parameter(Mandatory)] [string] $GameExe,
    [Parameter(Mandatory)] [string] $PreviousDll,
    [string] $DllPath = 'F:\Compilaciones\ProjectSolstice\build\x64\Release\steam_api64.dll',
    [string] $WorkDirectory = 'F:\Compilaciones\ProjectSolstice\installer-test',
    [string] $LauncherDirectory = 'F:\Compilaciones\ProjectSolstice\launcher\bin',
    [string] $MissionsDirectory = 'F:\Compilaciones\ProjectSolstice\SunriseMissions'
)
$ErrorActionPreference = 'Stop'
$failures = 0
function Check([string] $Name, [bool] $Condition) {
    if ($Condition) { Write-Host "ok   $Name" } else { Write-Host "FAIL $Name" -ForegroundColor Red; $script:failures++ }
}
function Hash([string] $Path) { if (Test-Path -LiteralPath $Path) { (Get-FileHash -LiteralPath $Path).Hash } else { '' } }

if (Test-Path -LiteralPath $WorkDirectory) { Remove-Item -LiteralPath $WorkDirectory -Recurse -Force }
$game = Join-Path $WorkDirectory 'game'
New-Item -ItemType Directory -Force (Join-Path $game 'bin\x64\Sunrise'), (Join-Path $WorkDirectory 'rel') | Out-Null
Copy-Item -LiteralPath $GameExe -Destination $game
Copy-Item -LiteralPath $PreviousDll -Destination (Join-Path $game 'bin\x64\steam_api64.dll')
[IO.File]::WriteAllBytes((Join-Path $game 'steam_api64.dll'), [byte[]](1..64))
'{"keep":"me"}' | Set-Content -LiteralPath (Join-Path $game 'bin\x64\Sunrise\settings.json')
$legacy = Join-Path $game 'bin\x64\Sunrise\scripts'
$scripts = Join-Path $game 'bin\x64\Solstice\scripts'
New-Item -ItemType Directory -Force (Join-Path $legacy 'lib'), (Join-Path $legacy '.git') | Out-Null
[IO.File]::WriteAllBytes((Join-Path $legacy 'lib\flow.lua'), [byte[]]@())
'ref: refs/heads/main' | Set-Content -LiteralPath (Join-Path $legacy '.git\HEAD')
$flow = Join-Path $scripts 'lib\flow.lua'
function Lua([string] $Folder) { @(Get-ChildItem -LiteralPath $Folder -Recurse -File -Filter '*.lua').Count }
$binDll = Join-Path $game 'bin\x64\steam_api64.dll'
$rootDll = Join-Path $game 'steam_api64.dll'
$prevBin = Hash $binDll; $prevRoot = Hash $rootDll; $solstice = Hash $DllPath

& (Join-Path $PSScriptRoot '..\New-SolsticeRelease.ps1') -Release 0.0.1 -DllPath $DllPath -LauncherDirectory $LauncherDirectory -OutputDirectory (Join-Path $WorkDirectory 'rel') -MissionsDirectory $MissionsDirectory | Out-Null
$extract = Join-Path $WorkDirectory 'extract'
Expand-Archive -LiteralPath (Join-Path $WorkDirectory 'rel\ProjectSolstice-0.0.1.zip') -DestinationPath $extract
$installer = Join-Path $extract 'Install-Solstice.ps1'
function Run([string[]] $Arguments, [string] $Script = $installer) {
    $output = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $Script -GameRoot $game @Arguments 2>&1
    return [pscustomobject]@{ Code = $LASTEXITCODE; Text = ($output -join "`n") }
}

$manifest = Get-Content -Raw -LiteralPath (Join-Path $extract 'release.json') | ConvertFrom-Json
$launchpad = $manifest.campaign.files | Where-Object path -eq 'mission_launchpad/mission_launchpad.lua'
$r = Run @('-WhatIf');      Check 'WhatIf exits cleanly' ($r.Code -eq 0); Check 'WhatIf changes nothing' ((Hash $binDll) -eq $prevBin -and (Hash $rootDll) -eq $prevRoot)
Check 'WhatIf neither moves nor adds scripts' ((Lua $legacy) -eq 1 -and -not (Test-Path -LiteralPath $scripts))
$r = Run @();               Check 'install exits cleanly' ($r.Code -eq 0)
Check 'install moves the script folder whole, git clone included' (-not (Test-Path -LiteralPath $legacy) -and
    (Get-Content -LiteralPath (Join-Path $scripts '.git\HEAD')) -eq 'ref: refs/heads/main')
Check 'install adds the campaign scripts' ((Hash (Join-Path $scripts 'mission_launchpad\mission_launchpad.lua')) -eq $launchpad.sha256 -and
    (Lua $scripts) -eq @($manifest.campaign.files).Count)
Check 'install keeps an existing script' ((Get-Item -LiteralPath $flow).Length -eq 0)
Check 'an empty script still triggers the warning' ($r.Text -match 'Campaign scripts missing or empty' -and $r.Text -match 'lib/flow.lua' -and
    $r.Text -notmatch 'mission_launchpad/mission_launchpad.lua')
Check 'install places the Solstice DLL' ((Hash $binDll) -eq $solstice)
Check 'install moves the root DLL aside' (-not (Test-Path -LiteralPath $rootDll))
Check 'install keeps bin\x64\Sunrise' ((Get-Content -LiteralPath (Join-Path $game 'bin\x64\Sunrise\settings.json')) -eq '{"keep":"me"}')
Check 'install writes the receipt' (Test-Path -LiteralPath (Join-Path $game '.solstice\release.json'))
$launcher = Join-Path $game '.solstice\launcher\SolsticeLauncher.exe'
Check 'install places the launcher' (Test-Path -LiteralPath $launcher)
$receipt = Get-Content -Raw -LiteralPath (Join-Path $game '.solstice\release.json') | ConvertFrom-Json
Check 'package release stays numeric' ($receipt.release -eq '0.0.1')
Check 'launcher version matches executable' ($receipt.launcherVersion -match '^\d+\.\d+\.\d+$' -and
    $receipt.launcherVersion -eq (Get-Item $launcher).VersionInfo.ProductVersion)
Check 'Solstice version matches the DLL including Git revision' ($receipt.solsticeVersion -cmatch '^\d+\.\d+\.\d+-[0-9a-f]{7,40}$' -and
    $receipt.solsticeVersion -ceq (Get-Item $binDll).VersionInfo.ProductVersion)
$r = Run @('-Restore');     Check 'restore returns the previous files' ($r.Code -eq 0 -and (Hash $binDll) -eq $prevBin -and (Hash $rootDll) -eq $prevRoot)
Check 'restore moves the script folder back' (-not (Test-Path -LiteralPath (Join-Path $game 'bin\x64\Solstice')) -and
    (Lua $legacy) -eq @($manifest.campaign.files).Count -and (Test-Path -LiteralPath (Join-Path $legacy '.git\HEAD')))
$r = Run @();               Check 'reinstall moves it again' ($r.Code -eq 0 -and -not (Test-Path -LiteralPath $legacy) -and (Test-Path -LiteralPath $flow))
Set-Content -LiteralPath $flow -Value '-- custom'
$custom = Hash $flow
Remove-Item -LiteralPath (Join-Path $scripts 'mission_journey\mission_journey.lua')
$r = Run @('-Update');      Check 'update over an installation' ($r.Code -eq 0 -and (Hash $binDll) -eq $solstice)
Check 'update restores a deleted script and keeps a custom one' ((Test-Path -LiteralPath (Join-Path $scripts 'mission_journey\mission_journey.lua')) -and
    (Hash $flow) -eq $custom)
Check 'complete scripts silence the warning' ($r.Text -notmatch 'Campaign scripts missing')
$r = Run @('-Uninstall');   Check 'uninstall returns the original files' ($r.Code -eq 0 -and (Hash $binDll) -eq $prevBin -and (Hash $rootDll) -eq $prevRoot)
Check 'uninstall removes the launcher' (-not (Test-Path -LiteralPath $launcher))
Check 'uninstall keeps the scripts in the legacy folder' ((Hash (Join-Path $legacy 'mission_launchpad\mission_launchpad.lua')) -eq $launchpad.sha256 -and
    (Hash (Join-Path $legacy 'lib\flow.lua')) -eq $custom -and -not (Test-Path -LiteralPath $scripts))

$bad = Join-Path $WorkDirectory 'bad'
Copy-Item -LiteralPath $extract -Destination $bad -Recurse
Copy-Item -LiteralPath $PreviousDll -Destination (Join-Path $bad 'payload\bin\x64\steam_api64.dll') -Force
$r = Run @() (Join-Path $bad 'Install-Solstice.ps1')
Check 'tampered payload is refused' ($r.Code -ne 0 -and $r.Text -match 'missing or changed')
Check 'refusal leaves the game untouched' ((Hash $binDll) -eq $prevBin)
$badScripts = Join-Path $WorkDirectory 'bad-scripts'
Copy-Item -LiteralPath $extract -Destination $badScripts -Recurse
Add-Content -LiteralPath (Join-Path $badScripts 'campaign\scripts\lib\campaign.lua') -Value '-- changed'
$r = Run @() (Join-Path $badScripts 'Install-Solstice.ps1')
Check 'tampered campaign script is refused' ($r.Code -ne 0 -and $r.Text -match 'Campaign script is missing or changed' -and (Hash $binDll) -eq $prevBin)

Remove-Item -LiteralPath $WorkDirectory -Recurse -Force
Write-Host "$failures failure(s)"
exit $failures
