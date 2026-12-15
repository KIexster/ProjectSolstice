#requires -Version 5.1
<#
.SYNOPSIS
Packages a Project Solstice release: <OutputDirectory>\ProjectSolstice-<release>.zip.
.DESCRIPTION
Adapted from Project Rising's New-RisingRelease.ps1 (itself from Project Dawn's New-DawnRelease.ps1,
github.com/isinternets/Dawn, GPL-3.0). Takes the Release DLL, the installer scripts from tools\install and
the launcher from tools\launcher, the licenses from rising\licenses plus LICENSE and THIRD_PARTY_NOTICES.md, and writes release.json with each
payload file's size and SHA-256. Nothing is uploaded anywhere.
.EXAMPLE
.\New-SolsticeRelease.ps1 -Release 0.1.0
#>
param(
    [Parameter(Mandatory)] [ValidatePattern('^[0-9]+(\.[0-9]+){1,3}$')] [string] $Release,
    [string] $DllPath = 'F:\Compilaciones\ProjectSolstice\build\x64\Release\steam_api64.dll',
    # SolsticeLauncher.exe and SolsticeCheck.exe, built from tools\launcher.
    [string] $LauncherDirectory = 'F:\Compilaciones\ProjectSolstice\launcher\bin',
    [string] $OutputDirectory = 'F:\Compilaciones\ProjectSolstice\releases',
    [switch] $Nightly
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$utf8 = New-Object System.Text.UTF8Encoding($false)
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if (-not (Test-Path -LiteralPath $DllPath -PathType Leaf)) { throw "Build the Release DLL first: $DllPath" }
# The runtime keeps Sunrise's version resource so Sundial still recognises it.
if ((Get-Item -LiteralPath $DllPath).VersionInfo.FileVersion -ne '0.6.0.0') { throw 'Unexpected runtime version.' }
if (-not (Select-String -LiteralPath $DllPath -Pattern 'PROJECT SOLSTICE' -SimpleMatch -Encoding ascii -Quiet)) {
    throw 'The Release DLL is not a Project Solstice build.'
}

$name = "ProjectSolstice-$Release"
$folder = Join-Path $OutputDirectory $name
$zip = "$folder.zip"
if ((Test-Path -LiteralPath $folder) -or (Test-Path -LiteralPath $zip)) { throw "Release $Release already exists in $OutputDirectory." }
$payload = Join-Path $folder 'payload'
[IO.Directory]::CreateDirectory($payload) | Out-Null

$files = New-Object 'System.Collections.Generic.List[object]'
function Add-Payload([string] $Source, [string] $Relative) {
    $target = Join-Path $payload ($Relative.Replace('/', '\'))
    [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target)) | Out-Null
    Copy-Item -LiteralPath $Source -Destination $target
    $item = Get-Item -LiteralPath $target
    $files.Add([ordered]@{ path = $Relative; size = $item.Length; sha256 = (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash })
}

Add-Payload $DllPath 'bin/x64/steam_api64.dll'
foreach ($program in 'SolsticeLauncher.exe', 'SolsticeCheck.exe') {
    $path = Join-Path $LauncherDirectory $program
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Build the launcher first: $path" }
    Add-Payload $path ('.solstice/launcher/' + $program)
}
Add-Payload (Join-Path $repo 'LICENSE') '.solstice/licenses/Solstice-LICENSE.txt'
Add-Payload (Join-Path $repo 'THIRD_PARTY_NOTICES.md') '.solstice/licenses/Solstice-THIRD_PARTY_NOTICES.md'
foreach ($license in Get-ChildItem -LiteralPath (Join-Path $repo 'rising\licenses') -File) {
    Add-Payload $license.FullName ('.solstice/licenses/' + $license.Name)
}
foreach ($script in 'Install-Solstice.ps1', 'Install-Solstice.cmd', 'Update-Solstice.cmd', 'Restore-Solstice.cmd',
                    'Uninstall-Solstice.cmd', 'LEEME.txt') {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $script) -Destination (Join-Path $folder $script)
}
# Read both identities from the shipped files, even when packaging a previously built runtime.
$solsticeVersion = (Get-Item -LiteralPath (Join-Path $payload 'bin\x64\steam_api64.dll')).VersionInfo.ProductVersion
$launcherVersion = (Get-Item -LiteralPath (Join-Path $payload '.solstice\launcher\SolsticeLauncher.exe')).VersionInfo.ProductVersion
if ($solsticeVersion -cnotmatch '^\d+\.\d+\.\d+-([a-f0-9]{7,40})$') { throw 'Build a versioned Solstice DLL first.' }
$commit = $Matches[1]
if ($launcherVersion -notmatch '^\d+\.\d+\.\d+$') { throw 'Build a versioned launcher first.' }
$launcherSource = $runtimeSource = ''
if ($Nightly) {
    if ($Release -notmatch '^\d+\.\d+\.\d+\.[1-9]\d{0,8}$') { throw 'Nightly needs a positive build number.' }
    $launcherSource = git -C $repo rev-parse HEAD:tools/launcher
    $runtimeSource = git -C $repo rev-parse HEAD:Sunrise
    if ($launcherSource -notmatch '^[a-f0-9]{40}$' -or $runtimeSource -notmatch '^[a-f0-9]{40}$') { throw 'Missing source revisions.' }
}
$manifest = [ordered]@{
    nightly = [bool]$Nightly; launcherSource = $launcherSource; runtimeSource = $runtimeSource
    schema = 1; product = 'Project Solstice'; release = $Release; gameBuild = 86657
    solsticeVersion = $solsticeVersion; launcherVersion = $launcherVersion
    runtime = '0.6.0.0'; base = "Solstice $commit"; createdUtc = [DateTime]::UtcNow.ToString('o')
    files = $files.ToArray()
}
[IO.File]::WriteAllText((Join-Path $folder 'release.json'), (ConvertTo-Json -InputObject $manifest -Depth 10), $utf8)
Compress-Archive -Path (Join-Path $folder '*') -DestinationPath $zip
Write-Host "Release: $zip"
Write-Host "Folder:  $folder"
