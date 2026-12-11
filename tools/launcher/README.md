# Solstice launcher

Phase 1 of the launcher plan: `SolsticeLauncher.exe` asks the Steam client on this PC which Destiny 2 content the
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

Run: `SolsticeLauncher.exe --game "F:\Games\Destiny 2" [--app <app id>]...`
