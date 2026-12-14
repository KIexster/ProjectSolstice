# AGENTS.md — instrucciones para agentes de programación

## Objetivo
Unificar Sunrise y Dawn en un único runtime (Project Solstice) para Destiny 2 build `86657.20.08.23.1800.d2_rc`.
La especificación completa del usuario está resumida en `docs/` (empieza por `docs/DISCOVERY_REPORT.md`).

## Estado actual (11-12-2026)
- Base: Sunrise `ec2df8bd` + Project Rising 0.2.3 (`240eac8`), fusionados en `main` (ADR-001, ADR-002).
- Ramas: `main`, `integration/sunrise` (= `ec2df8bd`), `integration/rising`.
- 0.1.0-dev: Solstice Core en `Sunrise/src/solstice/` (ver ADR-010). Pruebas: `scripts/run-unit-tests.ps1`.
- Instalador: `tools/install/` (prueba: `tools/install/tests/Test-SolsticeInstaller.ps1`).
- Pendiente: pruebas en el juego (`docs/TESTING.md`). Ver `docs/PROGRESS.md`.

## Reglas
- Compilar siempre fuera del repo, en `F:\Compilaciones\ProjectSolstice` (pasar `OutDir`/`IntDir`). Nunca en C:.
- No tocar las instalaciones ni los repos originales (`F:\Games\Destiny 2`, `F:\Compilaciones\sunrise`, `dawn`,
  `project-rising`) sin permiso explícito del usuario.
- No instalar con el juego abierto; guardar la DLL anterior en `F:\Games\Destiny 2\.runtime-backups`.
- Nunca añadir al repo archivos del juego, datos extraídos, bases de datos de guardado, credenciales ni contenido
  de terceros sin permiso de redistribución (ADR-008).
- No publicar ni hacer push sin que el usuario lo pida.
- Publicar todas las pull requests y releases de Project Solstice en inglés y español. Incluir ambos idiomas en los títulos y descripciones, primero inglés y después español. Mantener los nombres propios, versiones y nombres de archivo sin traducir.
- No marcar nada como validado sin prueba reproducible; actualizar `docs/FEATURE_MATRIX.md` y `CHANGELOG.md`.
- Estilo: el de Sunrise (`.clang-format`, `.clang-tidy`); warnings como errores.
- Integrar cambios de Sunrise por la rama `integration/sunrise`; mantener las funciones de Dawn aisladas y con
  *feature flag*.
