# Solstice launcher

Two programs: `SolsticeLauncher.exe` (the window: Steam account, required expansions, installed release, Play) and `SolsticeCheck.exe` (the same check in a console). Both ask the Steam client on this PC which Destiny 2 content the
signed-in account owns. It never asks for, sees or stores a password, Steam Guard code or session token.

- It loads the game's original `steam_api64.dll`, accepted only when its Authenticode signature verifies and names
  Valve: `bin\x64\steam_api64.dll` when it is Valve's own, otherwise a copy an installer kept under `.solstice`,
  `.dawn` or `.runtime-backups`. No Steamworks SDK file is part of this repository.
- Steam must be running and signed in. While the check runs, Steam shows the account as playing Destiny 2.
- It prints only the last four digits of the SteamID.

Build (outside the repository):

```powershell
MSBuild tools\launcher\SolsticeLauncher.vcxproj /p:Configuration=Release /p:Platform=x64 /p:OutDir=F:\Compilaciones\ProjectSolstice\launcher\bin\ /p:IntDir=F:\Compilaciones\ProjectSolstice\launcher\obj\
```

Build both `SolsticeCheck.vcxproj` and `SolsticeLauncher.vcxproj` the same way.

- `SolsticeCheck.exe --game "F:\Games\Destiny 2" [--app <app id>]...`: exit 0 meets the requirements, 1 lacks one, 2 could not check.
- `SolsticeLauncher.exe [--game <folder>] [--simulate missing|nosteam] [--screenshot <file.png>]`: `--simulate` shows a test state with Play disabled; `--screenshot` saves the window once the check settles and exits.

Required: Destiny 2: Forsaken (1090150) and Destiny 2: Shadowkeep (1090200), both. Play also needs Project Solstice installed in the folder and the game closed.

## Installer (SolsticeSetup.exe)

`tools/install/New-SolsticeSetup.ps1 -Release <x.y.z>` builds the launcher, packages the release (the runtime DLL must
already be built) and embeds the ZIP in `F:\Compilaciones\ProjectSolstice\releases\ProjectSolstice-Setup-<x.y.z>.exe`.

The setup finds the Destiny 2 folder (the folder remembered by the launcher, the Steam libraries, then `Destiny 2`,
`Games\Destiny 2` and `SteamLibrary\...` on each fixed drive) or lets the player choose it. It refuses a
`destiny2.exe` that is not build 86657, an open game and a downgrade. It unpacks the release into
`<game>\.solstice\setup`, runs that release's `Install-Solstice.ps1` (hash checks, backups, rollback), deletes the
unpacked copy and adds `Project Solstice` shortcuts to the launcher in the Start menu and, if ticked, on the desktop.

Options: `--game <folder>`, `--install` (start at once), `--test` (no shortcuts, no remembered folder),
`--screenshot <file.png>`. Reproducible check on a scratch folder holding a copy of `destiny2.exe`:
`SolsticeSetup.exe --game <scratch> --test --install --screenshot done.png`, then compare
`bin\x64\steam_api64.dll` with the built DLL and look for `.solstice\launcher\SolsticeLauncher.exe`.
