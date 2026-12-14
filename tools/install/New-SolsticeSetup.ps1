#requires -Version 5.1
<#
.SYNOPSIS
Builds SolsticeSetup.exe: one program that installs or updates Project Solstice and its launcher.
.DESCRIPTION
Builds the launcher and the console check, packages the release with New-SolsticeRelease.ps1 (the runtime DLL
must already be built), and embeds that ZIP in SolsticeSetup.exe. Writes
<BuildRoot>\releases\ProjectSolstice-Setup-<release>.exe. Everything is built under BuildRoot.
Also writes <setup>.sha256, which the launcher's updates require. Nothing is uploaded anywhere.
.EXAMPLE
.\New-SolsticeSetup.ps1 -Release 0.2.0
#>
param(
    [Parameter(Mandatory)] [ValidatePattern('^[0-9]+(\.[0-9]+){1,3}$')] [string] $Release,
    [string] $BuildRoot = 'F:\Compilaciones\ProjectSolstice',
    [string] $MSBuild = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\MSBuild\Current\Bin\amd64\MSBuild.exe',
    [string] $DllPath
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$launcherProjects = Join-Path $PSScriptRoot '..\launcher'

function Invoke-Build([string] $Project, [string] $OutDir, [string] $IntDir, [string[]] $Extra = @()) {
    & $MSBuild (Join-Path $launcherProjects $Project) /p:Configuration=Release /p:Platform=x64 /p:PreferredToolArchitecture=x64 `
        /m:2 "/p:OutDir=$OutDir\" "/p:IntDir=$IntDir\" /v:m /nologo @Extra
    if ($LASTEXITCODE -ne 0) { throw "Build failed: $Project" }
}

$launcherBin = Join-Path $BuildRoot 'launcher\bin'
Invoke-Build 'SolsticeLauncher.vcxproj' $launcherBin (Join-Path $BuildRoot 'launcher\obj\SolsticeLauncher')
Invoke-Build 'SolsticeCheck.vcxproj' $launcherBin (Join-Path $BuildRoot 'launcher\obj\SolsticeCheck')

if (-not $DllPath) { $DllPath = Join-Path $BuildRoot 'build\x64\Release\steam_api64.dll' }
$releases = Join-Path $BuildRoot 'releases'
& (Join-Path $PSScriptRoot 'New-SolsticeRelease.ps1') -Release $Release -DllPath $DllPath -LauncherDirectory $launcherBin -OutputDirectory $releases | Out-Null
$zip = Join-Path $releases "ProjectSolstice-$Release.zip"
if (-not (Test-Path -LiteralPath $zip)) { throw "Release ZIP missing: $zip" }

$package = Get-Content -Raw -LiteralPath (Join-Path $releases "ProjectSolstice-$Release\release.json") | ConvertFrom-Json
$generated = Join-Path $BuildRoot 'setup\generated'
[IO.Directory]::CreateDirectory($generated) | Out-Null
Set-Content -LiteralPath (Join-Path $generated 'setup_release.h') -Encoding ascii -Value @(
    '#pragma once', "#define SOLSTICE_SETUP_RELEASE `"$Release`"",
    "#define SETUP_SOLSTICE_VERSION `"$($package.solsticeVersion)`"",
    "#define SETUP_LAUNCHER_VERSION `"$($package.launcherVersion)`"")
Set-Content -LiteralPath (Join-Path $generated 'setup_release.rc2') -Encoding ascii -Value @(
    "IDR_SETUP_RELEASE RCDATA `"$($zip.Replace('\', '\\'))`"")

$setupBin = Join-Path $BuildRoot 'setup\bin'
Invoke-Build 'SolsticeSetup.vcxproj' $setupBin (Join-Path $BuildRoot 'setup\obj') @("/p:SetupGenerated=$generated")
$output = Join-Path $releases "ProjectSolstice-Setup-$Release.exe"
Copy-Item -LiteralPath (Join-Path $setupBin 'SolsticeSetup.exe') -Destination $output -Force
# The launcher downloads the setup and checks it against this file before running it.
$hash = (Get-FileHash -LiteralPath $output -Algorithm SHA256).Hash.ToLowerInvariant()
Set-Content -LiteralPath "$output.sha256" -Encoding ascii -Value "$hash  $(Split-Path -Leaf $output)"
Write-Host "Setup: $output"
