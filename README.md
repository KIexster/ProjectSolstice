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

> Status: **0.1.0-dev, on the way to 0.1.0 "Unified Foundation"**. Installed and being tested in game; there is no
> player release yet. Nothing described here counts as validated until it is marked so in
> [docs/FEATURE_MATRIX.md](docs/FEATURE_MATRIX.md).

## Where it starts from

- **Sunrise** (`ec2df8bd`, 0.6.0) is the technical base: embedded local server, Lua missions, mods and persistence.
- **Project Rising 0.2.3**, an earlier unification attempt, already brought Dawn's third-person camera, Loadout
  Studio, title screen and transactional installer onto that base. Its notes are in
  [docs/upstream/PROJECT-RISING.md](docs/upstream/PROJECT-RISING.md).
- Dawn's missions are used in the [SunriseMissions](https://github.com/stanuwu/SunriseMissions) format.

The reasoning is in [docs/ARCHITECTURE_DECISIONS.md](docs/ARCHITECTURE_DECISIONS.md) and the audit in
[docs/DISCOVERY_REPORT.md](docs/DISCOVERY_REPORT.md). Project documentation under `docs/` is written in Spanish.

## What 0.1.0-dev has

- **Solstice Core** inside the runtime: a module registry with explicit dependencies, a versioned
  `bin\x64\Sunrise\solstice.json` that recovers from damage, and one central check that the client is build 86657.
- **Feature flags** in `solstice.json`: `thirdPersonCamera`, `loadoutStudio` and `movementWithoutCheats`.
- **Project Solstice branding**: title screen with the logo and animated sun rays, an animated logo in the HUD and
  the menu, a gold interface theme, and the Bungie splash in Bungie's own palette.
- **Installer** with backups, restore, update and uninstall (`tools/install`).
- **Unit tests** for the core (72 checks) running in CI.

## Requirements

- Your own legitimate install of Destiny 2 build 86657 with its complete `packages` folder.
  **The game is not and will not be included in this repository.**
- To build: Visual Studio 2026 / Build Tools 18 with the v145 toolset and Windows SDK 10.0.26100 (x64).

## Build

```powershell
& "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\MSBuild\Current\Bin\amd64\MSBuild.exe" `
  Sunrise\Sunrise.vcxproj /p:Configuration=Release /p:Platform=x64 /p:PreferredToolArchitecture=x64 /m `
  /p:OutDir=<output>\x64\Release\ /p:IntDir=<output>\obj\x64\Release\
```

The result is `steam_api64.dll`. Build outside the repository (pass `OutDir`/`IntDir`). The `Sunrise/` folder keeps
its name for now so that upstream Sunrise changes can still be merged. Unit tests: `scripts/run-unit-tests.ps1`.
More detail in [docs/BUILD_GUIDE.md](docs/BUILD_GUIDE.md).

## Install

Close the game, package a release with `tools/install/New-SolsticeRelease.ps1 -Release <version>`, then run
`Install-Solstice.cmd` from the package and enter the game folder (the one with `destiny2.exe`). Only
`bin\x64\steam_api64.dll` is replaced; the previous one is kept in `<game>\.solstice\release-backups`.
`Restore-Solstice.cmd` and `Uninstall-Solstice.cmd` undo it.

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
