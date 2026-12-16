#requires -Version 5.1
<#
.SYNOPSIS
Builds SolsticeSetup.exe: one program that installs or updates Project Solstice and its launcher.
.DESCRIPTION
Builds the launcher and the console check, packages the release with New-SolsticeRelease.ps1 (the runtime DLL
must already be built), and embeds that ZIP in SolsticeSetup.exe. Writes
<BuildRoot>\releases\ProjectSolstice-Setup-<release>.exe. Everything is built under BuildRoot.
Writes <setup>.sha256 and separate Launcher and Solstice installers. Nothing is uploaded anywhere.
.EXAMPLE
.\New-SolsticeSetup.ps1 -Release 0.2.0
#>
param(
    [Parameter(Mandatory)] [ValidatePattern('^[0-9]+(\.[0-9]+){1,3}$')] [string] $Release,
    [string] $BuildRoot = 'F:\Compilaciones\ProjectSolstice',
    [string] $MSBuild = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\MSBuild\Current\Bin\amd64\MSBuild.exe',
    [string] $DllPath,
    # A SunriseMissions clone. Default: <BuildRoot>\SunriseMissions, cloned from GitHub when absent.
    [string] $MissionsDirectory,
    [ValidatePattern('^\d+\.\d+\.\d+$')] [string] $MinimumLauncher = '1.0.0',
    [ValidatePattern('^\d+\.\d+\.\d+$')] [string] $MinimumSolstice = '0.2.8',
    [switch] $Nightly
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
if (-not $MissionsDirectory) { $MissionsDirectory = Join-Path $BuildRoot 'SunriseMissions' }
& (Join-Path $PSScriptRoot 'New-SolsticeRelease.ps1') -Release $Release -Nightly:$Nightly -DllPath $DllPath -LauncherDirectory $launcherBin -OutputDirectory $releases -MissionsDirectory $MissionsDirectory | Out-Null
$zip = Join-Path $releases "ProjectSolstice-$Release.zip"
if (-not (Test-Path -LiteralPath $zip)) { throw "Release ZIP missing: $zip" }

$package = Get-Content -Raw -LiteralPath (Join-Path $releases "ProjectSolstice-$Release\release.json") | ConvertFrom-Json
function New-SetupAsset([string] $Kind, [string] $ZipPath, [string] $Version, [string] $Peer) {
    $generated = Join-Path $BuildRoot "setup\$Kind\generated"
    [IO.Directory]::CreateDirectory($generated) | Out-Null
    Set-Content -LiteralPath (Join-Path $generated 'setup_release.h') -Encoding ascii -Value @(
        '#pragma once', "#define SETUP_NIGHTLY $([int]$Nightly.IsPresent)", "#define SETUP_COMPONENT `"$Kind`"", "#define SOLSTICE_SETUP_RELEASE `"$Release`"",
        "#define SETUP_SOLSTICE_VERSION `"$($package.solsticeVersion)`"",
        "#define SETUP_LAUNCHER_VERSION `"$($package.launcherVersion)`"")
    Set-Content -LiteralPath (Join-Path $generated 'setup_release.rc2') -Encoding ascii -Value @(
        "IDR_SETUP_RELEASE RCDATA `"$($ZipPath.Replace('\', '\\'))`"")

    $setupBin = Join-Path $BuildRoot "setup\$Kind\bin"
    Invoke-Build 'SolsticeSetup.vcxproj' $setupBin (Join-Path $BuildRoot "setup\$Kind\obj") @("/p:SetupGenerated=$generated")
    $exe = Get-Item (Join-Path $setupBin 'SolsticeSetup.exe')
    $hash = (Get-FileHash -LiteralPath $exe.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($Kind -ne 'Setup') {
        # The GitHub asset name binds version, minimum peer, byte count and digest to the HTTPS response.
        $name = "ProjectSolstice-$Kind-$Release-$Version-min$Peer-$($exe.Length)-$hash.exe"
        Copy-Item -LiteralPath $exe.FullName -Destination (Join-Path $releases $name)
        Write-Host "Component: $name"
        return
    }
    $output = Join-Path $releases "ProjectSolstice-Setup-$Release.exe"
    Copy-Item -LiteralPath (Join-Path $setupBin 'SolsticeSetup.exe') -Destination $output -Force
    # The launcher downloads the setup and checks it against this file before running it.
    Set-Content -LiteralPath "$output.sha256" -Encoding ascii -Value "$hash  $(Split-Path -Leaf $output)"
    Write-Host "Setup: $output"
}

New-SetupAsset Setup $zip '' ''
foreach ($kind in 'Launcher','Solstice') {
    $part = Join-Path $BuildRoot "packages\$Release\$kind"
    $peer = if ($kind -eq 'Launcher') { $MinimumSolstice } else { $MinimumLauncher }
    $version = if ($kind -eq 'Launcher') { $package.launcherVersion } else { $package.solsticeVersion }
    $subset = Get-Content -Raw -LiteralPath (Join-Path $releases "ProjectSolstice-$Release\release.json") | ConvertFrom-Json
    $subset | Add-Member NoteProperty component $kind
    $subset | Add-Member NoteProperty minimumPeer $peer
    # Campaign scripts ship only with the full package.
    $subset.PSObject.Properties.Remove('campaign')
    $subset.files = @($package.files | Where-Object {
        if ($kind -eq 'Launcher') { $_.path -like '.solstice/launcher/*' } else { $_.path -eq 'bin/x64/steam_api64.dll' }
    })
    foreach ($entry in $subset.files) {
        $target = Join-Path $part "payload\$($entry.path)"
        [IO.Directory]::CreateDirectory((Split-Path $target)) | Out-Null
        Copy-Item -LiteralPath (Join-Path $releases "ProjectSolstice-$Release\payload\$($entry.path)") -Destination $target
    }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Install-Solstice.ps1') -Destination $part
    Copy-Item -LiteralPath (Join-Path $releases "ProjectSolstice-$Release\payload\.solstice\licenses") -Destination $part -Recurse
    $subset | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath "$part\release.json" -Encoding ascii
    Compress-Archive -Path "$part\*" -DestinationPath "$part.zip"
    New-SetupAsset $kind "$part.zip" $version $peer
}
