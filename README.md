<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/branding/solstice-logo-dark.png">
    <img src="docs/branding/solstice-logo-light.png" alt="Project Solstice logo" width="220">
  </picture>
</p>

# Project Solstice

**Beyond the First Light.** — *Two beginnings. One future.*

Project Solstice unifies [Project Sunrise](https://github.com/stanuwu/Sunrise) and
[Project Dawn](https://github.com/isinternets/Dawn) into a single platform for the Legacy Destiny 2 client
(build `86657.20.08.23.1800.d2_rc`): one runtime, one configuration and one save database.

## Download

**[Download ProjectSolstice-Setup.exe from the latest release](https://github.com/KIexster/ProjectSolstice/releases/latest)**
and run it with the game closed. It finds your Destiny 2 folder, checks the build, backs up every file it replaces and
installs the launcher. After that, the launcher keeps itself and Solstice up to date.

- **Stable** (default): Project Solstice 0.2.8.2 · Launcher 1.0.1 · Solstice 0.2.8.
- **[Nightly](https://github.com/KIexster/ProjectSolstice/releases/tag/nightly)** (experimental): rebuilt from every
  change to `main`. Switch in the launcher under **Settings → Updates → Update channel**. Back up your saves first.

You need your own legitimate install of Destiny 2 build 86657 with its complete `packages` folder, plus the
Forsaken and Shadowkeep expansions on the signed-in Steam account. **The game is not and will not be included in
this repository.**

## What you get

- **Launcher**: checks your Steam account and expansions, starts the game, shows news, and manages mods
  (weapons, maps and others) with an on/off switch for each. English and Spanish interface.
- **Updates**: the launcher checks GitHub on startup (you can turn this off) and updates the launcher and the
  Solstice runtime separately. Every download is checked against its SHA-256.
- **Campaigns** (in progress): New Light and the Red War, with progress saved between missions. Mission scripts are
  external and checked from the **Campaigns** tab. Nightly adds Homecoming and Adieu.
- **Runtime**: Sunrise's embedded local server, Lua missions and persistence, plus Dawn's third-person camera and
  Loadout Studio behind feature flags in `bin\x64\Sunrise\solstice.json`.
- **Look**: navy and gold title screen, launcher and character selection.

> **Status:** campaign progress and the installer are covered by automated tests with simulated data. Full
> playthroughs in the game are still pending. What has and has not been checked is tracked in
> [docs/FEATURE_MATRIX.md](docs/FEATURE_MATRIX.md) and in each release's notes.

## Where it starts from

- **Sunrise** (`ec2df8bd`, 0.6.0) is the technical base: embedded local server, Lua missions, mods and persistence.
- **Project Rising 0.2.3**, an earlier unification attempt, already brought Dawn's third-person camera, Loadout
  Studio, title screen and transactional installer onto that base. Its notes are in
  [docs/upstream/PROJECT-RISING.md](docs/upstream/PROJECT-RISING.md).
- Dawn's missions are used in the [SunriseMissions](https://github.com/stanuwu/SunriseMissions) format.

The reasoning is in [docs/ARCHITECTURE_DECISIONS.md](docs/ARCHITECTURE_DECISIONS.md) and the audit in
[docs/DISCOVERY_REPORT.md](docs/DISCOVERY_REPORT.md). Project documentation under `docs/` is written in Spanish.

## For developers

### Build

Requires Visual Studio 2026 / Build Tools 18 with the v145 toolset and Windows SDK 10.0.26100 (x64).

```powershell
& "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\MSBuild\Current\Bin\amd64\MSBuild.exe" `
  Sunrise\Sunrise.vcxproj /p:Configuration=Release /p:Platform=x64 /p:PreferredToolArchitecture=x64 /m `
  /p:OutDir=<output>\x64\Release\ /p:IntDir=<output>\obj\x64\Release\
```

The result is `steam_api64.dll`. Build outside the repository (pass `OutDir`/`IntDir`). The `Sunrise/` folder keeps
its name so that upstream Sunrise changes can still be merged. Unit tests: `scripts/run-unit-tests.ps1`.
More detail in [docs/BUILD_GUIDE.md](docs/BUILD_GUIDE.md), and the launcher in
[tools/launcher/README.md](tools/launcher/README.md).

### Packaging and manual installation

`tools/install/New-SolsticeSetup.ps1` builds the setup and the component update packages
([docs/COMPONENT_UPDATES.md](docs/COMPONENT_UPDATES.md)). `tools/install/New-SolsticeRelease.ps1 -Release <version>`
makes the ZIP: close the game, run `Install-Solstice.cmd` from it and enter the game folder (the one with
`destiny2.exe`). Replaced files are kept in `<game>\.solstice\release-backups`; `Restore-Solstice.cmd` and
`Uninstall-Solstice.cmd` undo it. After publishing a Stable release, run
`tools/install/Update-SolsticeReleasePage.ps1 -Tag v<version>` to add the download table to its page.

## Visual identity

- Logo: `tools/branding/solstice_logo.png` (original) and `docs/branding/solstice-logo-dark.png` / `-light.png`
  (transparent, for dark and light themes).
- Palette: midnight navy `#0C0E1E`, gold `#E4B764`, cream `#F8ECD0`.
- Generators for the title screen, the HUD logo sheet and a preview of the sun rays are in
  [tools/branding](tools/branding).

## License and credits

GPL-3.0-only (see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)).

- Sunrise: stan ([stanuwu](https://github.com/stanuwu)) and contributors. Original credits in
  [docs/upstream/SUNRISE_README.md](docs/upstream/SUNRISE_README.md).
- Dawn: [isinternets](https://github.com/isinternets) and contributors.
- Sundial: [KyleThmpsn](https://github.com/KyleThmpsn) and contributors (code adapted through Dawn, GPL-3.0-only).

A non-profit preservation project. It is not affiliated with or endorsed by Bungie or Sony. It does not connect to
official services and does not distribute any game data.
