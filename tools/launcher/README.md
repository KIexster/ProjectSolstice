# Solstice launcher

## Component versions

- Set the launcher version in `src/launcher_version.h`. The UI and Windows version resource use the same numbers.
- Set the Solstice version in `Sunrise/src/solstice/version.h`. Build Sunrise from a Git checkout with MSBuild. It generates `solstice_revision.h` in the intermediate directory from the current short HEAD. The DLL product version includes this revision. Its file version remains the upstream compatibility version.
- Pass the built DLL to `New-SolsticeSetup.ps1 -DllPath` when using a separate output directory. The packager reads both product versions from the binaries. Reuse the same DLL for a launcher-only change.
- The numeric `-Release` identifies the combined distribution. Increment it for each published update. The updater compares this number for full distributions and uses component versions and runtime revision history for partial updates. The launcher displays its own compiled version and the installed `solsticeVersion`, falling back to the package number for old receipts.


## Checking for updates

The launcher queries GitHub on startup by default. Settings → Updates persists the choice in the `Updates` section of `%LOCALAPPDATA%\ProjectSolstice\launcher.ini` as `CheckAtStartup=0` or `1`. Turning it off leaves Builds → Check available. A normal check never installs anything by itself.

Build the distribution with `New-SolsticeSetup.ps1`. Publish the complete installer and its checksum plus both component installers without renaming them. See [component update packaging](../../docs/COMPONENT_UPDATES.md) for versioning and validation.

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

## Updates and language

On start the launcher reads `https://api.github.com/repos/KIexster/ProjectSolstice/releases/latest` (public, no
token). When the tag is newer than the installed release and the release carries
`ProjectSolstice-Setup-<x.y.z>.exe` and `ProjectSolstice-Setup-<x.y.z>.exe.sha256` (both written by
`New-SolsticeSetup.ps1`), the Builds tab offers the update. The setup is downloaded to `<game>\.solstice\update`,
checked against the SHA-256 file and started with `--game <folder> --install --relaunch`. To publish an update, upload
both files to a GitHub release tagged `v<x.y.z>`.

Test options: `--update-feed <local JSON>` (asset URLs may be local paths) and `--auto-update <setup args>` (starts the
update at once and passes the arguments, such as `--test`, to the setup).

The installer offers English and Spanish for the launcher and setup interface. With no saved choice,
Spanish Windows installations default to Spanish and all others to English. Setup saves the choice
after a successful installation unless running with `--test`. The launcher applies changes under
Settings immediately. The preference lives in `%LOCALAPPDATA%\ProjectSolstice\launcher.ini` under
`[Interface]` as `Language=es` or `Language=en`. Settings also lets you restore the mod warning.

The game language is `steam.language` in `bin\x64\Sunrise\settings.json`, which Sunrise answers to the game's
GetCurrentGameLanguage. The setup offers it (first guess: the existing setting, else the Windows locale) and writes it
after installing; the launcher changes it in Settings while the game is closed.

### In-game name

Build 86657 predates Bungie Names, so the game shows the platform name it gets from Steam's GetPersonaName.
Sunrise answers that with `steam.user.persona_name` in `bin\x64\Sunrise\settings.json`, `Player` by default.
When you select Play, the launcher writes the verified Steam account's name there, or the custom name chosen under
Settings → In-game name. The choice is kept in `%LOCALAPPDATA%\ProjectSolstice\player-name.txt` (`steam` or
`custom`, then the custom name, in UTF-8).

The launcher cleans the name first: invalid UTF-8, control characters and invisible formatting characters (zero-width
and text-direction marks) are dropped, runs of spaces become one, and the name is cut to 32 characters (Steam's limit)
and 63 bytes. A blank custom name falls back to the Steam name, and no name at all to `Player`. There is no `#1234`
code: this build has none to show.

Two keys are written. `persona_name` holds an ASCII spelling (accents removed, other characters dropped) that every
Sunrise build accepts. `persona_name_utf8` holds the full name; Solstice builds from this change on show it, and older
ones skip it. If `persona_name_utf8` is not valid, Solstice logs `ev=settings stage=persona_name_utf8 result=ignored`
and keeps the ASCII name instead of refusing to start.

## Navigation

The launcher uses a 1120 × 680 layout scaled to the desktop work area. Pointer movement nudges existing dots along the direction of travel. Left clicks create a short local pulse at the click position. The top bar opens Play,
News and Builds. Select the grid next to the profile to manage mods. The profile opens Settings,
My expansions and Steam actions. The profile shows the Steam avatar or an initial.
Use `--tab play|news|install|mods|settings|expansions` for screenshots. Capture mode skips the opening animation.
Avatar pixels stay in memory and refresh with the Steam check.
The profile menu opens Steam for sign-in, account switching or sign-out. Complete the action in Steam,
then select Verify in Solstice to reload the account and expansion ownership before playing. The Home action
offers folder selection, a Steam retry or expansion details when those steps are needed before Play.

## Mods

The search box filters the selected category by name, author or mod ID. Press Escape while editing to clear it.

The Mods tab manages `bin\x64\Sunrise\mods`. Sunrise loads every folder there with a `mod.json` whose name does not
start with a dot, so the launcher disables a mod by moving it to `mods\.disabled` and removes one by moving it to
`mods\.removed\<folder>-<time>`; it never deletes. Dependencies from `mod.json` are followed both ways. The category
(weapon, map, base pack, other) is a guess from the files: `map-diagnostics.json` or destination packages make a map,
asset or investment packages only make a weapon. Installing takes a .zip or a folder with `mod.json` at the top or one
folder down; an older copy with the same id goes to `.removed`.

`tests/mods_test.cpp` checks this on a copy of a game folder with the Parhelion mods installed:
`mods_test.exe <game folder copy> <test zip>`.

Mods made with Sundial form one family: the main mod `dev.kylethmpsn.parhelion` holds every definition and each `dev.kylethmpsn.parhelion-*` importer holds converted models only (Sundial `crates/parhelion/src/mod_family.rs`). The launcher moves the family as one unit, so Sundial finds it as it installed it; a removed family goes to one `.removed\dev.kylethmpsn.parhelion-familia-<time>` folder.
