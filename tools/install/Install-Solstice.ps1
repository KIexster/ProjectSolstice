#requires -Version 5.1
<#
.SYNOPSIS
Installs, updates, restores or uninstalls a Project Solstice release over Destiny 2 build 86657.
.DESCRIPTION
Adapted from Project Rising's installer, itself adapted from Project Dawn's release installer
(github.com/isinternets/Dawn, GPL-3.0).

Project Solstice unifies Project Sunrise 0.6 and Project Dawn in one runtime. Its runtime keeps Sunrise's
folder, so an installation replaces only:
  - bin\x64\steam_api64.dll   the Project Solstice runtime;
  - steam_api64.dll           a root copy is moved aside (never replaced): it loads before
                              bin\x64 and would hide Project Solstice;
  - .solstice\release.json, .solstice\licenses and .solstice\launcher (the launcher, from release 0.2).
The bin\x64\Sunrise folder (account, mods, settings), the Dawn folders and the
display preferences are never replaced. Mission scripts live in bin\x64\Solstice\scripts: installing the
runtime moves an existing bin\x64\Sunrise\scripts folder there whole (a git clone included), and
restoring that installation moves it back. A full package then adds the SunriseMissions campaign
scripts that are absent; existing scripts, custom or not, are kept, and -Restore and -Uninstall leave
the added scripts in place.

Every run stages and hashes the release first, then moves each target through a persistent
journal under .solstice\release-backups, so an interrupted run can be rolled back with -Restore.
-Uninstall undoes every Project Solstice installation, newest first, returning the files that were
there before the first one.
.EXAMPLE
.\Install-Solstice.ps1 -GameRoot 'F:\Games\Destiny 2'
.EXAMPLE
.\Install-Solstice.ps1 -GameRoot 'F:\Games\Destiny 2' -WhatIf
.EXAMPLE
.\Install-Solstice.ps1 -GameRoot 'F:\Games\Destiny 2' -Restore
.EXAMPLE
.\Install-Solstice.ps1 -GameRoot 'F:\Games\Destiny 2' -Uninstall
#>
[CmdletBinding(SupportsShouldProcess = $true)]
param(
    [string] $GameRoot,
    [switch] $Update,
    [switch] $Restore,
    [switch] $Uninstall,
    [string] $BackupPath
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$script:Utf8 = New-Object System.Text.UTF8Encoding($false)
$script:GameVersion = '86657.20.08.23.1800.d2_rc'
$script:RuntimeVersion = '0.6.0.0'
$script:Marker = 'PROJECT SOLSTICE'
$script:Targets = @('bin/x64/steam_api64.dll', 'steam_api64.dll', '.solstice/release.json', '.solstice/licenses', '.solstice/launcher')
# Journals written before the launcher joined the release list only the first four targets.
$script:LegacyTargetCount = 4
# Mission scripts. The runtime and the launcher read the legacy folder only while the new one is absent.
$script:ScriptsPath = 'bin/x64/Solstice/scripts'
$script:LegacyScriptsPath = 'bin/x64/Sunrise/scripts'
# Targets an installation empties without placing anything new.
$script:MovedAside = @('steam_api64.dll')

function Join-SafePath([string] $Root, [string] $Relative) {
    if ([string]::IsNullOrWhiteSpace($Relative) -or $Relative -match '(^[\\/]|:|(^|[\\/])\.\.?([\\/]|$))') {
        throw "Unsafe relative path: $Relative"
    }
    $prefix = [IO.Path]::GetFullPath($Root).TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
    $path = [IO.Path]::GetFullPath((Join-Path $Root $Relative))
    if (-not $path.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) { throw "Path escapes $Root" }
    return $path
}

function Assert-PlainPath([string] $Path) {
    $probe = [IO.Path]::GetFullPath($Path)
    while ($probe) {
        if (Test-Path -LiteralPath $probe) {
            if ((Get-Item -LiteralPath $probe -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "Links and junctions are not supported here: $probe"
            }
        }
        $parent = [IO.Path]::GetDirectoryName($probe.TrimEnd('\', '/'))
        if ($parent -eq $probe -or [string]::IsNullOrEmpty($parent)) { break }
        $probe = $parent
    }
}

function Get-PlainFiles([string] $Root) {
    Assert-PlainPath $Root
    $pending = New-Object 'System.Collections.Generic.Stack[string]'
    $pending.Push($Root)
    while ($pending.Count) {
        foreach ($item in Get-ChildItem -LiteralPath $pending.Pop() -Force) {
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Linked entry: $($item.FullName)" }
            if ($item.PSIsContainer) { $pending.Push($item.FullName) } else { $item }
        }
    }
}

# .NET hashing: Get-FileHash honours -WhatIf and returns nothing in a preview run.
function Get-Sha256([string] $Path) {
    $sha = [Security.Cryptography.SHA256]::Create()
    $stream = [IO.File]::OpenRead($Path)
    try { return ([BitConverter]::ToString($sha.ComputeHash($stream))).Replace('-', '') }
    finally { $stream.Dispose(); $sha.Dispose() }
}

function Write-Json([string] $Path, $Value) {
    Assert-PlainPath $Path
    $text = ConvertTo-Json -InputObject $Value -Depth 100 -Compress
    $temporary = $Path + '.writing'
    Assert-PlainPath $temporary
    [IO.File]::WriteAllText($temporary, $text, $script:Utf8)
    if (Test-Path -LiteralPath $Path) { [IO.File]::Replace($temporary, $Path, [NullString]::Value) }
    else { [IO.File]::Move($temporary, $Path) }
}

function Read-Object([string] $Path) {
    Assert-PlainPath $Path
    $value = Get-Content -LiteralPath $Path -Raw | ConvertFrom-Json
    if ($null -eq $value -or $value -isnot [pscustomobject]) { throw "Expected a JSON object: $Path" }
    return $value
}

function Assert-GameClosed {
    if (Get-Process -Name destiny2 -ErrorAction SilentlyContinue) {
        throw 'Close Destiny 2 before installing, restoring or uninstalling. No game process is stopped automatically.'
    }
}

function Copy-Verified([string] $Source, [string] $Destination) {
    Assert-PlainPath $Source
    Assert-PlainPath $Destination
    [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Destination)) | Out-Null
    $hash = (Get-Sha256 $Source)
    Copy-Item -LiteralPath $Source -Destination $Destination -Force
    if ((Get-Sha256 $Destination) -ne $hash) {
        throw "Copy verification failed: $Destination"
    }
}

function Assert-SolsticeDll([string] $Path) {
    $stream = [IO.File]::OpenRead($Path)
    $reader = New-Object IO.BinaryReader($stream)
    try {
        if ($stream.Length -lt 256 -or $reader.ReadUInt16() -ne 0x5A4D) { throw 'Release DLL is not a PE image.' }
        $stream.Position = 0x3C
        $offset = $reader.ReadInt32()
        if ($offset -lt 64 -or $offset + 24 -gt $stream.Length) { throw 'Invalid PE header.' }
        $stream.Position = $offset
        if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne 0x8664) { throw 'Release DLL must be Windows x64.' }
        $stream.Position = $offset + 22
        if (-not ($reader.ReadUInt16() -band 0x2000)) { throw 'Release image is not a DLL.' }
    } finally { $reader.Dispose() }
    $version = (Get-Item -LiteralPath $Path).VersionInfo
    # Sundial recognizes the runtime as Sunrise 0.6, so Project Solstice keeps that version.
    if ($version.FileVersion -ne $script:RuntimeVersion -or $version.IsDebug) {
        throw "Expected a Project Solstice Release DLL (runtime $($script:RuntimeVersion))."
    }
    if (-not (Select-String -LiteralPath $Path -Pattern $script:Marker -SimpleMatch -Encoding ascii -Quiet)) {
        throw 'This DLL is not Project Solstice.'
    }
}

function Get-ComponentTargets([string] $Kind) {
    switch -CaseSensitive ($Kind) {
        'Launcher' { return @('.solstice/launcher', '.solstice/release.json') }
        'Solstice' { return @('bin/x64/steam_api64.dll', '.solstice/release.json') }
        'Setup' { return $script:Targets }
        default { throw 'Unknown update component.' }
    }
}

# Same rule as core::path::scripts_directory in the runtime.
function Get-ScriptsRoot([string] $Root) {
    $current = Join-SafePath $Root $script:ScriptsPath
    $legacy = Join-SafePath $Root $script:LegacyScriptsPath
    if (-not (Test-Path -LiteralPath $current -PathType Container) -and (Test-Path -LiteralPath $legacy -PathType Container)) {
        return $legacy
    }
    return $current
}

# Renames one script folder whole, so a git clone and custom files move with it. Never merges.
function Move-ScriptsFolder([string] $Root, [string] $From, [string] $To) {
    $source = Join-SafePath $Root $From
    $target = Join-SafePath $Root $To
    Assert-PlainPath $source
    Assert-PlainPath $target
    if (-not (Test-Path -LiteralPath $source -PathType Container) -or (Test-Path -LiteralPath $target)) { return $false }
    [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target)) | Out-Null
    [IO.Directory]::Move($source, $target)
    return $true
}

# Campaign scripts shipped in <package>\campaign\scripts (SunriseMissions, GPL-3.0, ADR-008).
function Read-Campaign([string] $PackageRoot, $Manifest) {
    if (-not $Manifest.PSObject.Properties['campaign']) { return }
    $campaign = $Manifest.campaign
    if ($campaign.source -cne 'https://github.com/stanuwu/SunriseMissions' -or $campaign.revision -notmatch '^[a-f0-9]{40}$') {
        throw 'Unsupported campaign manifest.'
    }
    $scripts = Join-SafePath $PackageRoot 'campaign/scripts'
    $known = @{}
    foreach ($entry in $campaign.files) {
        $path = [string]$entry.path
        if ($path -cnotmatch '^[A-Za-z0-9_-]+(/[A-Za-z0-9_.-]+)*\.lua$' -or $known.ContainsKey($path) -or
            $entry.sha256 -notmatch '^[0-9a-fA-F]{64}$') { throw "Invalid or duplicate campaign entry: $path" }
        $file = Join-SafePath $scripts $path
        if (-not (Test-Path -LiteralPath $file -PathType Leaf) -or (Get-Item -LiteralPath $file).Length -ne $entry.size -or
            (Get-Sha256 $file) -ne $entry.sha256) { throw "Campaign script is missing or changed: $path. Extract a fresh release ZIP." }
        $known[$path] = $true
        $entry
    }
    if (@(Get-PlainFiles $scripts).Count -ne $known.Count) { throw 'The campaign folder contains files not listed in release.json.' }
}

# Keep this list in step with tools/launcher/src/campaign_content.h.
function Get-MissingCampaignScripts([string] $Root) {
    $scripts = Get-ScriptsRoot $Root
    foreach ($name in 'lib/campaign.lua', 'lib/flow.lua', 'lib/mission_lib.lua', 'mission_launchpad/mission_launchpad.lua',
        'mission_towerfall/mission_towerfall.lua', 'mission_journey/mission_journey.lua') {
        $file = Join-SafePath $scripts $name
        $item = Get-Item -LiteralPath $file -ErrorAction SilentlyContinue
        if (!$item -or $item.PSIsContainer -or $item.Length -eq 0) { $name }
    }
}

function Read-Release([string] $PackageRoot) {
    $manifest = Read-Object (Join-Path $PackageRoot 'release.json')
    if ($manifest.schema -ne 1 -or $manifest.product -cne 'Project Solstice' -or $manifest.gameBuild -ne 86657 -or
        $manifest.release -notmatch '^[0-9]+(\.[0-9]+){1,3}$') { throw 'Unsupported release manifest.' }
    $kind = if ($manifest.PSObject.Properties['component']) { $manifest.component } else { 'Setup' }
    $null = Get-ComponentTargets $kind
    $payload = Join-Path $PackageRoot 'payload'
    $known = @{}
    foreach ($entry in $manifest.files) {
        $path = [string]$entry.path
        $allowed = $path -cmatch '^(bin/x64/steam_api64\.dll|\.solstice/(licenses|launcher)/[A-Za-z0-9_.-]+)$'
        if (-not $allowed -or $known.ContainsKey($path) -or $entry.sha256 -notmatch '^[0-9a-fA-F]{64}$') {
            throw "Invalid or duplicate release entry: $path"
        }
        $file = Join-SafePath $payload $path
        Assert-PlainPath $file
        if (-not (Test-Path -LiteralPath $file -PathType Leaf) -or
            (Get-Item -LiteralPath $file).Length -ne $entry.size -or
            (Get-Sha256 $file) -ne $entry.sha256) {
            throw "Release file is missing or changed: $path. Extract a fresh release ZIP."
        }
        $known[$path] = $true
    }
    if ($kind -eq 'Launcher') {
        if ($known.Count -ne 2 -or !$known.ContainsKey('.solstice/launcher/SolsticeLauncher.exe') -or
            !$known.ContainsKey('.solstice/launcher/SolsticeCheck.exe')) { throw 'Invalid launcher payload.' }
    } elseif ($kind -eq 'Solstice') {
        if ($known.Count -ne 1 -or !$known.ContainsKey('bin/x64/steam_api64.dll')) { throw 'Invalid runtime payload.' }
    } else {
        if (!$known.ContainsKey('bin/x64/steam_api64.dll') -or !$known.ContainsKey('.solstice/launcher/SolsticeLauncher.exe') -or
            !@($known.Keys | Where-Object { $_ -like '.solstice/licenses/*' }).Count) { throw 'Incomplete release.' }
    }
    $files = @(Get-PlainFiles $payload)
    if ($files.Count -ne $known.Count) { throw 'The payload contains files not listed in release.json.' }
    foreach ($file in $files) {
        $relative = $file.FullName.Substring($payload.Length + 1).Replace('\', '/')
        if (-not $known.ContainsKey($relative)) { throw "Unlisted payload file: $relative" }
    }
    if ($kind -ne 'Launcher') {
        $dll = Join-Path $payload 'bin/x64/steam_api64.dll'
        Assert-SolsticeDll $dll
        if ((Get-Item $dll).VersionInfo.ProductVersion -cne $manifest.solsticeVersion) { throw 'Runtime version mismatch.' }
    }
    if ($kind -ne 'Solstice' -and (Get-Item (Join-Path $payload '.solstice/launcher/SolsticeLauncher.exe')).VersionInfo.ProductVersion -cne $manifest.launcherVersion) {
        throw 'Launcher version mismatch.'
    }
    return $manifest
}

function Move-Checked([string] $From, [string] $To) {
    Assert-PlainPath $From
    Assert-PlainPath $To
    if (Test-Path -LiteralPath $To) { throw "Refusing to overwrite an existing backup: $To" }
    [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($To)) | Out-Null
    Move-Item -LiteralPath $From -Destination $To
}

function Restore-Transaction([string] $Root, [string] $Transaction) {
    Assert-GameClosed
    $journalPath = Join-SafePath $Transaction 'journal.json'
    $journal = Read-Object $journalPath
    if ($journal.schema -ne 1 -or $journal.gameRoot -ne $Root -or $journal.state -eq 'restored') {
        throw 'This backup belongs to another installation or has already been restored.'
    }
    $count = @($journal.operations).Count
    $allowedTargets = if ($journal.PSObject.Properties['component']) {
        @(Get-ComponentTargets $journal.component)
    } elseif ($count -eq $script:LegacyTargetCount) { $script:Targets[0..3] } else { $script:Targets }
    if ($count -ne $allowedTargets.Count) { throw 'Invalid backup operation count.' }
    $seen = @{}
    foreach ($operation in $journal.operations) {
        if ($operation.target -cnotin $allowedTargets -or $seen.ContainsKey($operation.target) -or
            $operation.phase -notin @('pending', 'saving', 'saved', 'placing', 'placed', 'restoring', 'restored')) {
            throw 'Invalid backup journal.'
        }
        $seen[$operation.target] = $true
        $target = Join-SafePath $Root $operation.target
        Assert-PlainPath $target
        if (Test-Path -LiteralPath $target -PathType Container) { @(Get-PlainFiles $target) | Out-Null }
        $saved = Join-SafePath $Transaction ('previous/' + $operation.target)
        Assert-PlainPath $saved
        if (Test-Path -LiteralPath $saved -PathType Container) { @(Get-PlainFiles $saved) | Out-Null }
    }
    $journal.state = 'restoring'
    Write-Json $journalPath $journal
    $operations = @($journal.operations)
    [array]::Reverse($operations)
    foreach ($operation in $operations) {
        Assert-GameClosed
        if ($operation.phase -eq 'restored') { continue }
        $target = Join-SafePath $Root $operation.target
        $saved = Join-SafePath $Transaction ('previous/' + $operation.target)
        $hasBackup = Test-Path -LiteralPath $saved
        # pending/saving without a saved copy means the original never moved. A restoring item
        # with no saved copy has already been returned after a process interruption.
        if (-not $hasBackup -and $operation.existed) {
            if ($operation.phase -notin @('pending', 'saving', 'restoring') -or -not (Test-Path -LiteralPath $target)) {
                throw "Original backup is missing for $($operation.target). Keep $Transaction for recovery."
            }
        } elseif ($hasBackup -or $operation.phase -in @('placing', 'placed', 'restoring')) {
            $operation.phase = 'restoring'
            Write-Json $journalPath $journal
            if (Test-Path -LiteralPath $target) {
                # Whatever replaced the original is kept, never deleted.
                $retained = Join-SafePath $Transaction ('after-restore/' + [guid]::NewGuid().ToString('N') + '/' + $operation.target)
                Move-Checked $target $retained
            }
            if ($hasBackup) { Move-Checked $saved $target }
        }
        $operation.phase = 'restored'
        Write-Json $journalPath $journal
    }
    # This installation moved the scripts: the runtime it restores reads only the legacy folder.
    if (Test-Path -LiteralPath (Join-SafePath $Transaction 'scripts-moved.json') -PathType Leaf) {
        try {
            if (Move-ScriptsFolder $Root $script:ScriptsPath $script:LegacyScriptsPath) {
                Write-Host 'Moved bin\x64\Solstice\scripts back to bin\x64\Sunrise\scripts.'
                $parent = Join-SafePath $Root 'bin/x64/Solstice'
                if (-not @(Get-ChildItem -LiteralPath $parent -Force).Count) { Remove-Item -LiteralPath $parent }
            } elseif (Test-Path -LiteralPath (Join-SafePath $Root $script:ScriptsPath)) {
                Write-Warning 'bin\x64\Sunrise\scripts exists again, so bin\x64\Solstice\scripts was kept. Move its files back by hand.'
            }
        } catch { Write-Warning "The scripts folder was not moved back: $($_.Exception.Message)" }
    }
    $journal.state = 'restored'
    Write-Json $journalPath $journal
}

function Get-InstallHistory([string] $BackupRoot) {
    # Callers wrap the result in @(): PowerShell turns an empty returned array into $null.
    if (-not (Test-Path -LiteralPath $BackupRoot)) { return }
    return @(Get-ChildItem -LiteralPath $BackupRoot -Directory | Sort-Object Name -Descending | ForEach-Object {
        Assert-PlainPath $_.FullName
        $path = Join-Path $_.FullName 'journal.json'
        if (Test-Path -LiteralPath $path) {
            [pscustomobject]@{ Path = $_.FullName; Journal = (Read-Object $path); Hash = (Get-Sha256 $path) }
        }
    })
}

function Invoke-SolsticeInstall {
    if (@($Restore, $Uninstall, $Update | Where-Object { $_ }).Count -gt 1) { throw 'Choose one of -Update, -Restore or -Uninstall.' }
    if (-not $GameRoot) { $GameRoot = (Read-Host 'Game folder (the folder containing destiny2.exe)').Trim('"') }
    $root = [IO.Path]::GetFullPath($GameRoot).TrimEnd('\', '/')
    Assert-PlainPath $root
    $exe = Join-SafePath $root 'destiny2.exe'
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw "No destiny2.exe in $root" }
    $version = (Get-Item -LiteralPath $exe).VersionInfo.FileVersion
    if ($version -ne $script:GameVersion) { throw "Unsupported Destiny build: $version. Project Solstice requires $($script:GameVersion)." }
    Assert-GameClosed
    $backupRoot = Join-SafePath $root '.solstice/release-backups'
    Assert-PlainPath $backupRoot
    $history = @(Get-InstallHistory $backupRoot)

    if ($Restore -or $Uninstall) {
        $open = @($history | Where-Object { $_.Journal.state -ne 'restored' })
        if ($Uninstall) {
            if (-not $open.Count) { throw 'No Project Solstice installation to undo in this game folder.' }
            $selected = @($open | ForEach-Object { $_.Path })
            $action = "Undo $($selected.Count) Project Solstice installation(s), newest first, returning the files that were there before"
        } else {
            $chosen = if ($BackupPath) { [IO.Path]::GetFullPath($BackupPath).TrimEnd('\', '/') }
                      elseif ($open.Count) { $open[0].Path } else { $null }
            if (-not $chosen -or [IO.Path]::GetDirectoryName($chosen) -ne $backupRoot) {
                throw 'No matching release backup. -BackupPath must be a direct child of .solstice/release-backups in this game folder.'
            }
            $selected = @($chosen)
            $action = "Restore backup $chosen (current Project Solstice files are kept in its after-restore folder)"
        }
        if (-not $PSCmdlet.ShouldProcess($root, $action)) { return }
    } else {
        $unfinished = @($history | Where-Object { $_.Journal.state -notin @('complete', 'restored') })
        if ($unfinished.Count) { throw "An interrupted installation needs recovery. Run with -Restore -BackupPath `"$($unfinished[0].Path)`" first." }
        $release = Read-Release $PSScriptRoot
        $kind = if ($release.PSObject.Properties['component']) { $release.component } else { 'Setup' }
        $campaign = @(if ($kind -eq 'Setup') { Read-Campaign $PSScriptRoot $release })
        $scriptsRoot = Get-ScriptsRoot $root
        Assert-PlainPath $scriptsRoot
        $migrate = $kind -ne 'Launcher' -and $scriptsRoot -eq (Join-SafePath $root $script:LegacyScriptsPath)
        $newScripts = @($campaign | Where-Object { -not (Test-Path -LiteralPath (Join-SafePath $scriptsRoot $_.path)) })
        $targetsForUpdate = @(Get-ComponentTargets $kind)
        foreach ($relative in $targetsForUpdate) {
            $target = Join-SafePath $root $relative
            Assert-PlainPath $target
            if ($PSScriptRoot -eq $target -or $PSScriptRoot.StartsWith($target + '\', [StringComparison]::OrdinalIgnoreCase)) {
                throw 'Extract the release outside the folders it replaces.'
            }
            if (Test-Path -LiteralPath $target -PathType Container) { @(Get-PlainFiles $target) | Out-Null }
        }
        $nightly = $release.PSObject.Properties['nightly'] -and $release.nightly -eq $true
        $launcherSource = $runtimeSource = ''
        if ($nightly) {
            $launcherSource = $release.launcherSource
            $runtimeSource = $release.runtimeSource
            if ($release.release -notmatch '^\d+\.\d+\.\d+\.[1-9]\d{0,8}$' -or
                $launcherSource -notmatch '^[a-f0-9]{40}$' -or $runtimeSource -notmatch '^[a-f0-9]{40}$') {
                throw 'Invalid nightly package.'
            }
        }
        $receiptPath = Join-SafePath $root '.solstice/release.json'
        if (Test-Path -LiteralPath $receiptPath -PathType Leaf) {
            $previous = Read-Object $receiptPath
            $wasNightly = $previous.PSObject.Properties['nightlyRelease'] -and !!$previous.nightlyRelease
            if ($kind -ne 'Setup' -and $nightly -ne $wasNightly) { throw 'Use a full installer to switch channels.' }
            $prior = if ($wasNightly) { $previous.nightlyRelease } else { $previous.release }
            $oldVersion = [version]$prior
            $newVersion = [version]$release.release
            if ($nightly -eq $wasNightly -and $oldVersion -gt $newVersion) {
                throw "This release will not downgrade Project Solstice $oldVersion to $newVersion. Use -Restore with its matching backup instead."
            }
        } elseif ($Update -or $kind -ne 'Setup') {
            throw 'No Project Solstice installation found. Use Install-Solstice.cmd for the first installation.'
        }
        $receiptFiles = @($release.files)
        $launcherVersion = $release.launcherVersion
        $solsticeVersion = $release.solsticeVersion
        $runtimeRelease = $release.release
        $fullRelease = $release.release
        if ($kind -ne 'Setup') {
            if (!$previous.PSObject.Properties['solsticeVersion'] -or !$previous.PSObject.Properties['launcherVersion'] -or
                $previous.product -cne 'Project Solstice' -or !$oldVersion) { throw 'Install the full package first.' }
            $fullRelease = if ($previous.PSObject.Properties['fullRelease']) { $previous.fullRelease } else { $previous.release }
            $lastRuntime = if ($previous.PSObject.Properties['runtimeRelease']) { $previous.runtimeRelease } else { $previous.release }
            $oldRuntime = [version]($previous.solsticeVersion.Split('-')[0])
            if ($kind -eq 'Launcher') {
                if ($nightly) {
                    if ($previous.launcherSource -eq $launcherSource) { throw 'Launcher revision already installed.' }
                    $runtimeSource = $previous.runtimeSource
                }
                if ((!$nightly -and [version]$launcherVersion -le [version]$previous.launcherVersion) -or $oldRuntime -lt [version]$release.minimumPeer) {
                    throw 'Launcher update is not newer or needs a newer runtime.'
                }
                $solsticeVersion = $previous.solsticeVersion
                $runtimeRelease = $lastRuntime
                $peer = 'bin/x64/steam_api64.dll'
            } else {
                if ($nightly) {
                    if ($previous.runtimeSource -eq $runtimeSource) { throw 'Runtime revision already installed.' }
                    $launcherSource = $previous.launcherSource
                }
                if ([version]($solsticeVersion.Split('-')[0]) -lt $oldRuntime -or $solsticeVersion -eq $previous.solsticeVersion -or
                    $newVersion -le [version]$lastRuntime -or [version]$previous.launcherVersion -lt [version]$release.minimumPeer) {
                    throw 'Runtime update is not newer or needs a newer launcher.'
                }
                $launcherVersion = $previous.launcherVersion
                $peer = '.solstice/launcher/SolsticeLauncher.exe'
            }
            $kept = @($previous.files | Where-Object {
                if ($kind -eq 'Launcher') { $_.path -notlike '.solstice/launcher/*' } else { $_.path -ne 'bin/x64/steam_api64.dll' }
            })
            $peerEntry = @($kept | Where-Object { $_.path -eq $peer })
            $peerPath = Join-SafePath $root $peer
            Assert-PlainPath $peerPath
            if ($peerEntry.Count -ne 1 -or (Get-Sha256 $peerPath) -ne $peerEntry[0].sha256) { throw 'Repair using the full package first.' }
            $receiptFiles += $kept
        }
        $rootDll = Join-SafePath $root 'steam_api64.dll'
        Write-Host "Release: Project Solstice $($release.release)"
        Write-Host "Game:    $root"
        Write-Host 'Kept:    bin\x64\Sunrise (account, mods, settings), the Dawn folders and display settings.'
        if ($migrate) { Write-Host 'Move:    bin\x64\Sunrise\scripts to bin\x64\Solstice\scripts, whole (a git clone moves with it).' }
        if ($campaign.Count) {
            Write-Host "Scripts: adds $($newScripts.Count) of $($campaign.Count) SunriseMissions scripts ($($release.campaign.revision.Substring(0, 7))) that are missing. Existing scripts are kept."
        }
        if (Test-Path -LiteralPath $rootDll) { Write-Host 'Root:    the steam_api64.dll in the game folder is moved to the backup so bin\x64 loads.' }
        $action = 'Back up and replace bin\x64\steam_api64.dll with Project Solstice'
        if ($kind -ne 'Setup') { $action = "Back up and update $kind only" }
        if (-not $PSCmdlet.ShouldProcess($root, $action)) { return }
    }

    $stateDir = Join-SafePath $root '.solstice'
    Assert-PlainPath $stateDir
    [IO.Directory]::CreateDirectory($stateDir) | Out-Null
    $lockPath = Join-SafePath $stateDir 'release-install.lock'
    Assert-PlainPath $lockPath
    $lock = [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    try {
        Assert-GameClosed
        if ($Restore -or $Uninstall) {
            foreach ($transaction in $selected) {
                Restore-Transaction $root $transaction
                Write-Host "Restored $transaction. Files it displaced are kept in its after-restore folder."
            }
            if ($Uninstall) { Write-Host 'Project Solstice is uninstalled. The files from before its first installation are back.' }
            return
        }
        # Another installer may have finished after preflight. Verify the history again under the lock.
        $current = @(Get-InstallHistory $backupRoot)
        if ($current.Count -ne $history.Count) { throw 'Install history changed during preparation. Re-run the installer.' }
        foreach ($record in $history) {
            if ((Get-Sha256 (Join-Path $record.Path 'journal.json')) -ne $record.Hash) {
                throw 'Install history changed during preparation. Re-run the installer.'
            }
        }
        $transaction = Join-SafePath $backupRoot ((Get-Date -Format 'yyyyMMdd-HHmmss-fff') + '-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
        [IO.Directory]::CreateDirectory($transaction) | Out-Null
        $stage = Join-SafePath $transaction 'new'
        [IO.Directory]::CreateDirectory($stage) | Out-Null
        # Also protect saves on first manual installation of a nightly, without relying on the launcher.
        if ($nightly -and $kind -eq 'Setup') {
            foreach ($name in 'campaigns.ini','data/investment.sqlite3','data/investment.sqlite3-wal','data/investment.sqlite3-shm','data/investment.sqlite3-journal') {
                $file = Join-SafePath $root "bin/x64/Sunrise/$name"
                Assert-PlainPath $file
                if (Test-Path -LiteralPath $file -PathType Leaf) {
                    Copy-Verified $file (Join-SafePath $transaction "save-backup/$name")
                }
            }
        }
        # Stage and hash everything before touching any installed file.
        foreach ($entry in $release.files) {
            $from = Join-SafePath (Join-Path $PSScriptRoot 'payload') $entry.path
            $to = Join-SafePath $stage $entry.path
            Copy-Verified $from $to
            if ((Get-Sha256 $to) -ne $entry.sha256) { throw "Payload changed while staging: $($entry.path)" }
        }
        # Runtime-only staging has no launcher or license directory.
        [IO.Directory]::CreateDirectory((Join-SafePath $stage '.solstice')) | Out-Null
        Write-Json (Join-SafePath $stage '.solstice/release.json') ([ordered]@{
            # Older stable installers compare only "release". Keep experimental builds outside that ordering.
            schema = 1; product = 'Project Solstice'; release = $(if ($nightly) { '0.0.0' } else { $release.release })
            nightlyRelease = $(if ($nightly) { $release.release } else { '' })
            launcherSource = $launcherSource; runtimeSource = $runtimeSource
            solsticeVersion = $solsticeVersion; launcherVersion = $launcherVersion
            runtimeRelease = $runtimeRelease; fullRelease = $fullRelease
            installedUtc = [DateTime]::UtcNow.ToString('o'); backup = $transaction; files = $receiptFiles
        })
        $operations = @($targetsForUpdate | ForEach-Object {
            [pscustomobject]@{ target = $_; existed = (Test-Path -LiteralPath (Join-SafePath $root $_)); phase = 'pending' }
        })
        $journal = [pscustomobject]@{ schema = 1; gameRoot = $root; component = $kind; release = $release.release; state = 'prepared'; operations = $operations }
        $journalPath = Join-Path $transaction 'journal.json'
        Write-Json $journalPath $journal
        try {
            $journal.state = 'installing'
            Write-Json $journalPath $journal
            foreach ($operation in $journal.operations) {
                Assert-GameClosed
                $target = Join-SafePath $root $operation.target
                $saved = Join-SafePath $transaction ('previous/' + $operation.target)
                $operation.phase = 'saving'
                Write-Json $journalPath $journal
                if ($operation.existed) { Move-Checked $target $saved }
                $operation.phase = 'saved'
                Write-Json $journalPath $journal
                $operation.phase = 'placing'
                Write-Json $journalPath $journal
                if ($operation.target -cnotin $script:MovedAside) { Move-Checked (Join-SafePath $stage $operation.target) $target }
                $operation.phase = 'placed'
                Write-Json $journalPath $journal
            }
            foreach ($entry in $release.files) {
                if ((Get-Sha256 (Join-SafePath $root $entry.path)) -ne $entry.sha256) {
                    throw "Installed release verification failed: $($entry.path)"
                }
            }
            if (Test-Path -LiteralPath (Join-SafePath $root 'steam_api64.dll')) { throw 'A root steam_api64.dll is still present.' }
            $journal.state = 'complete'
            Write-Json $journalPath $journal
        } catch {
            $failure = $_.Exception.Message
            try { Restore-Transaction $root $transaction }
            catch { throw "Installation failed: $failure. Automatic rollback could not finish: $($_.Exception.Message). Close the game and re-run with -Restore -BackupPath `"$transaction`"." }
            throw "Installation failed; previous files were restored. $failure Backup: $transaction"
        }
        Write-Host "Installed Project Solstice $($release.release)."
        Write-Host "Backup: $transaction"
        Write-Host 'Launch destiny2.exe normally. The top-left card reads PROJECT SOLSTICE.'
        if ($migrate) {
            # After the runtime is in place, which reads either folder. A failure keeps the legacy one in use.
            try {
                if (Move-ScriptsFolder $root $script:LegacyScriptsPath $script:ScriptsPath) {
                    Write-Json (Join-Path $transaction 'scripts-moved.json') ([ordered]@{ from = $script:LegacyScriptsPath; to = $script:ScriptsPath })
                    Write-Host 'Moved bin\x64\Sunrise\scripts to bin\x64\Solstice\scripts.'
                }
            } catch { Write-Warning "bin\x64\Sunrise\scripts was not moved and stays in use: $($_.Exception.Message)" }
            $scriptsRoot = Get-ScriptsRoot $root
        }
        if ($newScripts.Count) {
            # After the runtime is in place: a failure here leaves a working install and the warning below.
            $added = New-Object 'System.Collections.Generic.List[string]'
            try {
                foreach ($entry in $newScripts) {
                    $to = Join-SafePath $scriptsRoot $entry.path
                    if (Test-Path -LiteralPath $to) { continue }
                    Copy-Verified (Join-SafePath $PSScriptRoot "campaign/scripts/$($entry.path)") $to
                    $added.Add($entry.path)
                }
            } catch { Write-Warning "Campaign scripts were not all copied: $($_.Exception.Message)" }
            Write-Json (Join-Path $transaction 'campaign-added.json') ([ordered]@{
                revision = $release.campaign.revision; files = $added.ToArray()
            })
            Write-Host "Added $($added.Count) campaign scripts to $($scriptsRoot.Substring($root.Length + 1))."
        }
        $missing = @(Get-MissingCampaignScripts $root)
        if ($missing.Count) {
            Write-Warning ("Campaign scripts missing or empty in $($scriptsRoot.Substring($root.Length + 1)): " + ($missing -join ', ') +
                '. New Light and the Red War will not start. Open the Solstice launcher, Campaigns, and use Import.')
            # This file stays ASCII for Windows PowerShell 5.1: n tilde, a and i acute by code.
            $n = [char]0xF1; $a = [char]0xE1; $i = [char]0xED
            Write-Warning ("Faltan guiones de campa${n}a o est${a}n vac${i}os en $($scriptsRoot.Substring($root.Length + 1)). Nueva Luz y la " +
                "Guerra Roja no arrancar${a}n. Abre el launcher de Solstice, Campa${n}as, y usa Importar.")
        }
    } finally { $lock.Dispose() }
}

Invoke-SolsticeInstall
