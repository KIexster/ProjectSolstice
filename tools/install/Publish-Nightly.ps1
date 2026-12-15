#requires -Version 7.4
param(
    [Parameter(Mandatory)] [string] $Directory,
    [Parameter(Mandatory)] [ValidatePattern('^[a-f0-9]{40}$')] [string] $Commit
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
Import-Module (Join-Path $PSScriptRoot 'SolsticeReleasePage.psm1') -Force
$repo = gh repo view --json nameWithOwner --jq .nameWithOwner
$m = Get-Content -Raw "$Directory/manifest.json" | ConvertFrom-Json
$v = $m.release
if (!$m.nightly -or $v -notmatch '^\d+\.\d+\.\d+\.[1-9]\d*$' -or
    $m.launcherSource -ne (git rev-parse HEAD:tools/launcher) -or $m.runtimeSource -ne (git rev-parse HEAD:Sunrise) -or
    (git rev-parse HEAD) -ne $Commit -or $m.solsticeVersion -notmatch '-([a-f0-9]{7,40})$' -or
    !$Commit.StartsWith($Matches[1])) { throw 'Unexpected build metadata' }

$setup = "ProjectSolstice-Setup-$v.exe"
$files = @(Get-Item "$Directory/$setup", "$Directory/$setup.sha256")
foreach ($kind in 'Launcher','Solstice') {
    $item = @(Get-ChildItem "$Directory/ProjectSolstice-$kind-$v-*.exe")
    if ($item.Count -ne 1) { throw "Expected one $kind" }
    $files += $item[0]
}
$hashes = @{}
foreach ($file in $files) {
    $hash = (Get-FileHash $file.FullName).Hash.ToLowerInvariant()
    $hashes[$file.Name] = "sha256:$hash"
    if ($file.Name -eq $setup) {
        if ((Get-Content -Raw "$Directory/$setup.sha256").Trim() -ne "$hash  $setup") { throw 'Bad checksum' }
    } elseif ($file.Extension -eq '.exe' -and !$file.Name.EndsWith("-$($file.Length)-$hash.exe")) {
        throw "Invalid component $file"
    }
}

function Test-CurrentMain {
    return (gh api "repos/$repo/commits/main" --jq .sha) -eq $Commit
}
if (!(Test-CurrentMain)) { Write-Host 'Superseded by a newer commit'; return }
$title = 'Project Solstice Nightly · Experimental build / Compilación experimental'
$downloads = Get-SolsticeDownloadSection -Repo $repo -Tag nightly -Release $v -Assets $files.Name -Nightly
$notes = "$Directory/notes.md"
@"
**Nightly $v** · Launcher $($m.launcherVersion) · Solstice $($m.solsticeVersion) · [Commit](https://github.com/$repo/commit/$Commit)

$downloads

### English
Run the installer to join Nightly. This rolling preview includes experimental New Light and Red War progression (Homecoming and Adieu). Check local scripts in Campaigns. Game content is not bundled. Campaign testing is still in progress.

**Character selection** — The three class symbols now use a consistent charcoal gray. The game draws them with their original transparency, so the Warlock’s particles can pass in front without cutting holes in the symbol. We checked all three classes at 1080p in SDR. The original framing is unchanged.

Back up your saves before testing. Select Stable in Settings and install the full update to return. Restoring binaries does not reverse save migrations.

### Español
Ejecuta el instalador para entrar en Nightly. Esta publicación se actualiza con avances experimentales de Nueva Luz y la Guerra Roja (Homecoming y Adieu). Revisa los guiones locales en Campañas. No incluye contenido del juego. Las campañas siguen en pruebas.

**Selección de personaje** — Los tres símbolos de clase ahora se ven en un mismo gris carbón. El juego conserva su transparencia original para que las partículas del Hechicero pasen por delante sin recortar el símbolo. Comprobamos las tres clases en SDR a 1080p. Se mantiene el encuadre original.

Guarda una copia de tus partidas antes de probar. Para volver, elige Stable en Ajustes e instala la actualización completa. Volver a la versión anterior no revierte las migraciones de las partidas.

<!-- solstice-nightly:$($v):$($m.launcherSource):$($m.runtimeSource) -->
"@ | Set-Content $notes -Encoding utf8NoBOM

$existing = gh release list --limit 100 --json tagName --jq '.[] | select(.tagName=="nightly") | .tagName'
if ($existing) {
    $previous = gh release view nightly --json isPrerelease,isDraft,body | ConvertFrom-Json
    if (!$previous.isPrerelease) { throw 'Refusing to change a stable release' }
    if (!$previous.isDraft) {
        if ($previous.body -notmatch 'solstice-nightly:([\d.]+):') { throw 'Unknown Nightly format' }
        if ([version]$Matches[1] -ge [version]$v) { Write-Host 'Already published or superseded'; return }
    }
} else {
    gh release create nightly --draft --prerelease --latest=false --target $Commit --title $title --notes-file $notes
}
# Only new build numbers are staged. The live marker still selects the previous set.
# The label is only the text on the release page; the launcher reads the file name.
$paths = foreach ($file in $files) {
    $label = Get-SolsticeAssetLabel -Name $file.Name -Release $v
    if ($label) { "$($file.FullName)#$label" } else { $file.FullName }
}
gh release upload nightly @paths --clobber
$remote = gh release view nightly --json assets,isDraft | ConvertFrom-Json
foreach ($file in $files) {
    $asset = @($remote.assets | Where-Object name -eq $file.Name)
    if ($asset.Count -ne 1 -or $asset[0].digest -ne $hashes[$file.Name] -or $asset[0].size -ne $file.Length) {
        throw "Upload mismatch for $file"
    }
}
if (!(Test-CurrentMain)) { Write-Host 'Superseded during upload'; return }
if (!$remote.isDraft) {
    gh api --method PATCH "repos/$repo/git/refs/tags/nightly" -f "sha=$Commit" -F force=false --silent
}
gh release edit nightly --target $Commit --prerelease --latest=false --draft=false --title $title --notes-file $notes
foreach ($asset in $remote.assets) {
    if ($asset.name -match '^ProjectSolstice-(Setup|Launcher|Solstice)-\d+\.\d+\.\d+\.\d+[-.].*exe(\.sha256)?$' -and
        !$hashes.ContainsKey($asset.name)) {
        gh release delete-asset nightly $asset.name --yes
    }
}
