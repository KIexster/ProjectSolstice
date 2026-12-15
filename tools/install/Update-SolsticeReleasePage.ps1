#requires -Version 7.4
<#
.SYNOPSIS
Adds or refreshes the download section of a published release and labels its assets.

.DESCRIPTION
Run it after publishing a Stable release (Publish-Nightly.ps1 already does this for Nightly). It rewrites
only the block between the solstice-downloads markers and the display label of each asset. Asset names,
files and the Nightly marker stay unchanged, so installed launchers keep finding their update packages.
#>
[CmdletBinding(SupportsShouldProcess)]
param(
    [Parameter(Mandatory)] [ValidatePattern('^(v\d+(\.\d+){1,3}|nightly)$')] [string] $Tag,
    [string] $Repo
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
# gh writes UTF-8. Decoding it with the console code page would damage accents in the notes.
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
Import-Module (Join-Path $PSScriptRoot 'SolsticeReleasePage.psm1') -Force
if (!$Repo) { $Repo = gh repo view --json nameWithOwner --jq .nameWithOwner }

$info = gh api "repos/$Repo/releases/tags/$Tag" | ConvertFrom-Json
if ("$($info.body)".Contains([char]0xFFFD)) { throw 'Release notes were not read as UTF-8' }
$nightly = $Tag -eq 'nightly'
if ($nightly) {
    if ($info.body -notmatch 'solstice-nightly:([\d.]+):') { throw 'Unknown Nightly format' }
    $release = $Matches[1]
} else {
    $release = $Tag.Substring(1)
}
$names = @($info.assets.name)
$section = Get-SolsticeDownloadSection -Repo $Repo -Tag $Tag -Release $release -Assets $names -Nightly:$nightly
$body = Set-SolsticeDownloadSection -Body ([string]$info.body) -Section $section
if ($nightly -and $body -notmatch "solstice-nightly:$([regex]::Escape($release)):") { throw 'Nightly marker lost' }

if ($body -ne ($info.body -replace "`r`n", "`n") -and $PSCmdlet.ShouldProcess($Tag, 'Update release notes')) {
    $file = New-TemporaryFile
    try {
        Set-Content -LiteralPath $file -Value $body -Encoding utf8NoBOM -NoNewline
        gh release edit $Tag --repo $Repo --notes-file $file | Out-Null
    } finally {
        Remove-Item -LiteralPath $file
    }
}
foreach ($asset in $info.assets) {
    $label = Get-SolsticeAssetLabel -Name $asset.name -Release $release
    if ($label -and $asset.label -ne $label -and $PSCmdlet.ShouldProcess($asset.name, "Label '$label'")) {
        gh api --method PATCH "repos/$Repo/releases/assets/$($asset.id)" -f "label=$label" --silent
    }
}
