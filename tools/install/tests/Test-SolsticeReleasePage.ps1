#requires -Version 7.4
# Offline checks for the release page text and asset labels. Makes no network requests.
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '..\SolsticeReleasePage.psm1') -Force
function Assert-Result($Name, $Condition) {
    if (!$Condition) { throw "FAIL $Name" }
    Write-Host "PASS $Name"
}

$launcherName = 'ProjectSolstice-Launcher-0.2.8.2-1.0.1-min0.2.8-1781248-28a785104c90cfe964c34121baf332e9f2537de3a663166e07c5c64ee2e87d6b.exe'
$solsticeName = 'ProjectSolstice-Solstice-0.2.8.2-0.2.8-134b2aa-min1.0.0-21060608-91533de1f8ec3f1adaf2e56fdd7cf70c6ad046384430b3310780b4c7031099e9.exe'
$assets = 'ProjectSolstice-0.2.8.2.zip', $launcherName, 'ProjectSolstice-Setup-0.2.8.2.exe', 'ProjectSolstice-Setup-0.2.8.2.exe.sha256', $solsticeName

# The module must recognise update packages exactly as the launcher does.
$source = Get-Content -Raw (Join-Path $PSScriptRoot '..\..\launcher\src\update_client.cpp')
Assert-Result 'launcher pattern found' ($source -match 'component\(\s*R"\((ProjectSolstice-\(Launcher\|Solstice\)[^"]+)\)"\);')
$launcherPattern = "^$($Matches[1])$"
Assert-Result 'module uses the launcher pattern' ((Get-Content -Raw (Join-Path $PSScriptRoot '..\SolsticeReleasePage.psm1')).Contains("'$launcherPattern'"))
Assert-Result 'update packages keep matching names' (($launcherName -cmatch $launcherPattern) -and ($solsticeName -cmatch $launcherPattern))

Assert-Result 'setup label' ((Get-SolsticeAssetLabel $assets[2] '0.2.8.2') -eq 'ProjectSolstice-Setup-0.2.8.2.exe · Download this / Descarga esto')
Assert-Result 'launcher label' ((Get-SolsticeAssetLabel $launcherName '0.2.8.2').StartsWith('Launcher 1.0.1 · '))
Assert-Result 'solstice label' ((Get-SolsticeAssetLabel $solsticeName '0.2.8.2').StartsWith('Solstice 0.2.8-134b2aa · '))
Assert-Result 'checksum keeps its name' ((Get-SolsticeAssetLabel $assets[3] '0.2.8.2') -eq '')
Assert-Result 'other release ignored' ((Get-SolsticeAssetLabel $launcherName '0.2.8.1') -eq '')

$section = Get-SolsticeDownloadSection -Repo 'KIexster/ProjectSolstice' -Tag 'v0.2.8.2' -Release '0.2.8.2' -Assets $assets
Assert-Result 'setup link' ($section.Contains('(https://github.com/KIexster/ProjectSolstice/releases/download/v0.2.8.2/ProjectSolstice-Setup-0.2.8.2.exe)'))
Assert-Result 'both languages, English first' ($section.IndexOf('Download this.') -lt $section.IndexOf('Descarga esto.') -and $section.Contains('instalar a mano'))
Assert-Result 'packages explained' ($section.Contains('Launcher · Solstice update packages'))
$old = Get-SolsticeDownloadSection -Repo 'r/r' -Tag 'v0.2.8' -Release '0.2.8' -Assets 'ProjectSolstice-Setup-0.2.8.exe'
Assert-Result 'rows only for present files' (!$old.Contains('.zip') -and !$old.Contains('update packages'))

$body = "## English`r`n`r`nText`r`n`r`n<!-- solstice-nightly:0.2.9.39:$('a' * 40):$('b' * 40) -->"
$once = Set-SolsticeDownloadSection -Body $body -Section $section
$twice = Set-SolsticeDownloadSection -Body $once -Section $section
Assert-Result 'section first' ($once.StartsWith('<!-- solstice-downloads -->'))
Assert-Result 'idempotent' ($once -eq $twice)
Assert-Result 'nightly marker kept' ($twice.Contains("solstice-nightly:0.2.9.39:$('a' * 40):"))
$newer = Set-SolsticeDownloadSection -Body $once -Section $old
Assert-Result 'section replaced' ($newer.Contains('v0.2.8/') -and !$newer.Contains('v0.2.8.2/') -and $newer.Contains('## English'))
$manual = '### English' + [char]10 + 'Custom notes · Español · ' + [char]96 + 'config' + [char]96
$marker = $body.Substring($body.IndexOf('<!-- solstice-nightly:'))
$page = @('Header', $section, $manual, $marker) -join [char]10
$updated = Set-SolsticeDownloadSection $page $old
Assert-Result 'manual notes survive download changes' ((Get-SolsticeNightlyDescription $updated) -ceq $manual)
foreach ($bad in @($body, ($page + 'extra text'), ($page + $section), $section)) {
    $failed = $false
    try { Get-SolsticeNightlyDescription $bad | Out-Null } catch { $failed = $true }
    Assert-Result 'reject unsafe replacement' $failed
}
