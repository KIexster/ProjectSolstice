#requires -Version 7.4
# Text of the download section and asset labels on GitHub release pages.
# Asset names stay unchanged: the launcher reads the version, minimum peer, size and SHA-256 of each
# update package from its file name (tools/launcher/src/update_client.cpp). A label only changes the
# text shown on the release page; the download URL keeps the file name.

$script:Component = '^ProjectSolstice-(Launcher|Solstice)-([0-9.]+)-([0-9]{1,6}\.[0-9]{1,6}\.[0-9]{1,6})(-[a-f0-9]{7,40})?-min([0-9]{1,6}\.[0-9]{1,6}\.[0-9]{1,6})-([1-9][0-9]{0,8})-([0-9a-f]{64})\.exe$'
$script:Start = '<!-- solstice-downloads -->'
$script:End = '<!-- /solstice-downloads -->'

function Get-SolsticeAssetLabel {
    [OutputType([string])]
    param([Parameter(Mandatory)] [string] $Name, [Parameter(Mandatory)] [string] $Release)
    if ($Name -eq "ProjectSolstice-Setup-$Release.exe") {
        return "ProjectSolstice-Setup-$Release.exe · Download this / Descarga esto"
    }
    if ($Name -eq "ProjectSolstice-$Release.zip") {
        return "ProjectSolstice-$Release.zip · Manual installation / Instalación manual"
    }
    if ($Name -cmatch $script:Component -and $Matches[2] -eq $Release) {
        $version = $Matches[3] + $Matches[4]
        return "$($Matches[1]) $version · Update package for the launcher / Paquete de actualización del launcher"
    }
    return ''
}

function Get-SolsticeDownloadSection {
    [OutputType([string])]
    param(
        [Parameter(Mandatory)] [string] $Repo,
        [Parameter(Mandatory)] [string] $Tag,
        [Parameter(Mandatory)] [string] $Release,
        [Parameter(Mandatory)] [string[]] $Assets,
        [switch] $Nightly
    )
    $setup = "ProjectSolstice-Setup-$Release.exe"
    if ($Assets -notcontains $setup) { throw "Missing $setup" }
    $url = "https://github.com/$Repo/releases/download/$Tag/$setup"
    $en, $es = if ($Nightly) {
        'Installs this Nightly build or moves an existing installation to it.',
        'Instala esta Nightly o cambia a ella una instalación existente.'
    } else {
        'Installs Project Solstice or updates an existing installation.',
        'Instala Project Solstice o actualiza una instalación existente.'
    }
    $rows = @(
        '| File · Archivo | English | Español |'
        '|---|---|---|'
        "| **[$setup]($url)** | **Download this.** $en | **Descarga esto.** $es |"
    )
    if ($Assets -contains "ProjectSolstice-$Release.zip") {
        $rows += "| ProjectSolstice-$Release.zip | The same files, for a manual installation. | Los mismos archivos, para instalar a mano. |"
    }
    if ($Assets -contains "$setup.sha256") {
        $rows += "| $setup.sha256 | SHA-256 checksum to verify the installer. | Suma SHA-256 para comprobar el instalador. |"
    }
    $parts = @($Assets | ForEach-Object { if ($_ -cmatch $script:Component -and $Matches[2] -eq $Release) { $Matches[1] } } | Sort-Object -Unique)
    if ($parts.Count) {
        $names = $parts -join ' · '
        $rows += "| $names update packages · Paquetes de actualización | The launcher downloads them by itself from **Builds**. You don't need them. | El launcher los descarga solo desde **Versiones**. No hace falta descargarlos. |"
    }
    return (@($script:Start, '### Download · Descarga', '') + $rows + @('', $script:End)) -join "`n"
}

function Set-SolsticeDownloadSection {
    [OutputType([string])]
    param([Parameter(Mandatory)] [AllowEmptyString()] [string] $Body, [Parameter(Mandatory)] [string] $Section)
    $text = $Body -replace "`r`n", "`n"
    $from = $text.IndexOf($script:Start)
    if ($from -ge 0) {
        $to = $text.IndexOf($script:End, $from)
        if ($to -lt 0) { throw 'Unterminated download section' }
        return $text.Substring(0, $from) + $Section + $text.Substring($to + $script:End.Length)
    }
    # New section goes first, so the installer is the first thing on the page.
    return "$Section`n`n---`n`n$($text.TrimStart())"
}

function Get-SolsticeNightlyDescription {
    [OutputType([string])]
    param([Parameter(Mandatory)] [string] $Body)
    # Only the header, downloads and launcher marker belong to the publisher.
    $parts = $Body -csplit [regex]::Escape($script:End)
    if ($parts.Count -ne 2) { throw 'Missing or duplicate download boundary' }
    $tail = $parts[1] -csplit '<!-- solstice-nightly:'
    if ($tail.Count -ne 2 -or $tail[1] -cnotmatch '^[0-9.]+:[a-f0-9]{40}:[a-f0-9]{40} -->\s*$' -or
        !$tail[0].Trim()) { throw 'Unexpected Nightly description or marker' }
    return $tail[0].Trim()
}

Export-ModuleMember -Function Get-SolsticeNightlyDescription, Get-SolsticeAssetLabel, Get-SolsticeDownloadSection, Set-SolsticeDownloadSection
