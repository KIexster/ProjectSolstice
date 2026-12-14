#requires -Version 7
# Run against the output of New-SolsticeSetup. Only operates on a newly created disposable game tree.
param(
    [Parameter(Mandatory)] [string] $BuildRoot,
    [Parameter(Mandatory)] [string] $Release,
    [Parameter(Mandatory)] [string] $GameExe
)
$ErrorActionPreference = 'Stop'
$root = (New-Item -ItemType Directory (Join-Path $BuildRoot "components-test-$([guid]::NewGuid())")).FullName
$full = Join-Path $BuildRoot "releases\ProjectSolstice-$Release\Install-Solstice.ps1"
$parts = Join-Path $BuildRoot "packages\$Release"
$launcher = Join-Path $parts 'Launcher\Install-Solstice.ps1'
$runtime = Join-Path $parts 'Solstice\Install-Solstice.ps1'
$receipt = Join-Path $root '.solstice\release.json'
$dll = Join-Path $root 'bin\x64\steam_api64.dll'
$app = Join-Path $root '.solstice\launcher\SolsticeLauncher.exe'
function Assert-Result($Name, $Condition) {
    if (!$Condition) { throw "FAIL $Name" }
    Write-Host "PASS $Name"
}
function Invoke-Package($Script, [string[]] $Options = @(), [switch] $Reject) {
    $log = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $Script -GameRoot $root @Options 2>&1
    if (($LASTEXITCODE -eq 0) -eq [bool]$Reject) { throw "$Script $log" }
}
function Read-Receipt { Get-Content $receipt -Raw | ConvertFrom-Json }
function Get-Stamp($Path) { (Get-Item $Path).LastWriteTimeUtc.Ticks.ToString() + (Get-FileHash $Path).Hash }

Copy-Item -LiteralPath $GameExe -Destination "$root\destiny2.exe"
New-Item -ItemType Directory "$root\bin\x64\Sunrise" | Out-Null
[IO.File]::WriteAllText($dll,'original')
[IO.File]::WriteAllText("$root\bin\x64\Sunrise\settings.json",'{}')
Invoke-Package $launcher -Reject
Invoke-Package $runtime -Reject
Assert-Result 'partial updates require a baseline' (!(Test-Path $receipt))
Invoke-Package $full
$initial = Read-Receipt
# Exercise a previous installation without shipping third-party binaries as test fixtures.
$older = Read-Receipt
$older.release = $older.runtimeRelease = $older.fullRelease = '0.0.0'
$older.launcherVersion = '0.9.9'
$older.solsticeVersion = $initial.solsticeVersion.Split('-')[0] + '-0000000'
$older | ConvertTo-Json -Depth 10 | Set-Content $receipt -Encoding ascii
$stamp = Get-Stamp $dll
# A root DLL appearing during a partial install triggers the post-placement consistency check.
$before = Get-Stamp $app
[IO.File]::WriteAllText("$root\steam_api64.dll",'test')
Invoke-Package $launcher -Reject
Assert-Result 'rollback returns previous receipt and launcher' ((Read-Receipt).launcherVersion -eq $older.launcherVersion -and
    (Get-Stamp $app) -eq $before -and (Get-Stamp $dll) -eq $stamp)
Remove-Item -LiteralPath "$root\steam_api64.dll"
Invoke-Package $launcher
$one = Read-Receipt
Assert-Result 'launcher only preserves runtime and its revision' ((Get-Stamp $dll) -eq $stamp -and
    $one.launcherVersion -eq $initial.launcherVersion -and $one.solsticeVersion -eq $older.solsticeVersion -and
    $one.runtimeRelease -eq '0.0.0' -and $one.files.Count -eq $initial.files.Count)
Invoke-Package $launcher -Reject
$stamp = Get-Stamp $app
Invoke-Package $runtime
$two = Read-Receipt
Assert-Result 'runtime only preserves launcher' ((Get-Stamp $app) -eq $stamp -and
    $two.solsticeVersion -eq $initial.solsticeVersion -and $two.runtimeRelease -eq $Release -and
    $two.fullRelease -eq '0.0.0' -and $two.files.Count -eq $initial.files.Count)
Invoke-Package $runtime -Reject
Invoke-Package $full @('-Restore')
Assert-Result 'restore runtime only' ((Read-Receipt).solsticeVersion -eq $older.solsticeVersion -and (Get-Stamp $app) -eq $stamp)
Invoke-Package $full @('-Restore')
Assert-Result 'restore launcher only' ((Read-Receipt).launcherVersion -eq '0.9.9')
# An incompatible launcher requires the full package.
Invoke-Package $runtime -Reject
Invoke-Package $launcher
Invoke-Package $runtime
Invoke-Package $full @('-Uninstall')
Assert-Result 'mixed uninstall returns original files' (!(Test-Path $receipt) -and !(Test-Path $app) -and
    [IO.File]::ReadAllText($dll) -eq 'original' -and [IO.File]::ReadAllText("$root\bin\x64\Sunrise\settings.json") -eq '{}')
