#requires -Version 5.1
<#
.SYNOPSIS
Packages a Project Rising release: build\releases\ProjectRising-<release>.zip.
.DESCRIPTION
Adapted from Project Dawn's New-DawnRelease.ps1 (github.com/isinternets/Dawn, GPL-3.0).
Takes the Release DLL from build\x64\Release, the installer scripts from rising\install and the
licenses from rising\licenses, and writes release.json with each payload file's size and SHA-256.
.EXAMPLE
.\New-RisingRelease.ps1 -Release 0.1.0
#>
param(
    [Parameter(Mandatory)] [ValidatePattern('^[0-9]+(\.[0-9]+){1,3}$')] [string] $Release
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$utf8 = New-Object System.Text.UTF8Encoding($false)
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$dll = Join-Path $repo 'build\x64\Release\steam_api64.dll'
if (-not (Test-Path -LiteralPath $dll -PathType Leaf)) { throw "Build the Release DLL first: $dll" }
if ((Get-Item -LiteralPath $dll).VersionInfo.FileVersion -ne '0.6.0.0') { throw 'Unexpected runtime version.' }
if (-not (Select-String -LiteralPath $dll -Pattern 'PROJECT RISING' -SimpleMatch -Encoding ascii -Quiet)) {
    throw 'The Release DLL is not a Project Rising build.'
}

$name = "ProjectRising-$Release"
$releases = Join-Path $repo 'build\releases'
$folder = Join-Path $releases $name
$zip = "$folder.zip"
if ((Test-Path -LiteralPath $folder) -or (Test-Path -LiteralPath $zip)) { throw "Release $Release already exists in $releases." }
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

Add-Payload $dll 'bin/x64/steam_api64.dll'
foreach ($license in Get-ChildItem -LiteralPath (Join-Path $repo 'rising\licenses') -File) {
    Add-Payload $license.FullName ('.rising/licenses/' + $license.Name)
}
foreach ($script in 'Install-Rising.ps1', 'Install-Rising.cmd', 'Update-Rising.cmd', 'Restore-Rising.cmd',
                    'Uninstall-Rising.cmd', 'LEEME.txt') {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $script) -Destination (Join-Path $folder $script)
}
$commit = (& git -C $repo rev-parse --short HEAD 2>$null)
$manifest = [ordered]@{
    schema = 1; product = 'Project Rising'; release = $Release; gameBuild = 86657
    runtime = '0.6.0.0'; base = "Sunrise $commit"; createdUtc = [DateTime]::UtcNow.ToString('o')
    files = $files.ToArray()
}
[IO.File]::WriteAllText((Join-Path $folder 'release.json'), (ConvertTo-Json -InputObject $manifest -Depth 10), $utf8)
Compress-Archive -Path (Join-Path $folder '*') -DestinationPath $zip
Write-Host "Release: $zip"
Write-Host "Folder:  $folder"
