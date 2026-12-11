# Progreso

## 11-12-2026 — Fase Cero y comienzo de 0.1.0

- Auditoría de solo lectura de `F:\Games` (+ `F:\Compilaciones`): `docs/DISCOVERY_REPORT.md`, `FEATURE_MATRIX.md`, `ARCHITECTURE_DECISIONS.md`.
- Decisiones del usuario: base Sunrise `ec2df8bd` + Project Rising; cooperativo de Sunrise nuevo en 0.5.0; repositorio
  privado `KIexster/ProjectSolstice`.
- Trabajo de Rising confirmado en su repo original (`240eac8`) y respaldado en `F:\Compilaciones\ProjectSolstice\respaldos`.
- Repositorio con la historia completa de Sunrise y el commit de Rising; atribución y licencias.
- La base compila sin avisos.
- **Solstice Core 0.1.0-dev**: registro de módulos con dependencias explícitas, `solstice.json` versionado con
  recuperación, comprobación central del cliente, feature flags (`thirdPersonCamera`, `loadoutStudio`,
  `movementWithoutCheats`) conectados, marca "PROJECT SOLSTICE" en HUD y menú. Compila sin avisos.
- Pruebas unitarias: 72 comprobaciones, 0 fallos; añadidas a CI.

- Instalador `tools/install/Install-Solstice.ps1` (+ `.cmd`, `New-SolsticeRelease.ps1`, `LEEME.txt`) derivado del de Rising:
  copias en `.solstice\release-backups`, solo reemplaza `bin\x64\steam_api64.dll`. Probado sobre una copia desechable:
  12 comprobaciones, 0 fallos. Corregido el fallo heredado de `-WhatIf`.
- Texturas del título con "PROJECT SOLSTICE" (`tools/branding/make_title_textures.py`): solo cambian las 12 tiras del
  rótulo; el pulso de la filigrana ya cubre el ancho nuevo (x 0,39..0,61). Compila sin avisos.
- Logo del usuario (`tools/branding/solstice_logo.png`) en el título y en el HUD/menú, con paleta azul noche, oro y
  crema; la filigrana reconoce el logo por su color cálido; tema de la interfaz en oro. Compila sin avisos.
- Instalado en el juego (11-12-2026) con permiso del usuario; Rising 0.2.3 respaldado en `.runtime-backups`.

## Siguiente

1. Pruebas S1–S9 en el juego (`docs/TESTING.md`), con el usuario.
2. Llevar las etapas de arranque de Sunrise al registro de módulos, una a una.
3. Auditar Sunrise `f5a4c676` y Dawn `v1.7.3` en clones nuevos dentro de `F:\Compilaciones`.
