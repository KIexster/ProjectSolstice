# Project Solstice — Informe de descubrimiento (Fase Cero)

- Versión del documento: 0.1.0-dev (versión pública, sin el inventario del equipo de desarrollo)
- Fecha de la auditoría: 11-12-2026
- Método: auditoría de solo lectura de los proyectos de origen y de una instalación propia del cliente. No se
  ejecutó ningún binario encontrado y no se modificó ningún repositorio original.

Leyenda de confianza: **[H]** hecho comprobado con archivo, hash o git; **[I]** inferencia razonada;
**[NV]** afirmación de un documento o del autor, no verificada en ejecución.

## 1. Resumen ejecutivo

1. **Dawn deriva directamente de Sunrise** [H]. El primer commit de Dawn (`eff3548`, 06-09-2026) se titula
   "Import Sunrise source, tools, tests, and project research". El commit de Sunrise más cercano por fecha
   es `a2788f73`/`10aa578a` (06-09-2026). No hay historial común en git: Dawn importó un volcado, no un fork.
2. **Existía un intento previo de unificación: "Project Rising" 0.2.3** [H]. Base: Sunrise `ec2df8bd` (0.6.0) más
   funciones portadas de Dawn (cámara, Loadout Studio, pantalla de título, instalador). Es la base de Solstice
   (ADR-002); sus notas están en [upstream/PROJECT-RISING.md](upstream/PROJECT-RISING.md).
3. **Las misiones de Dawn ya fueron portadas a la API Lua de Sunrise** por el autor de Sunrise en
   `SunriseMissions` (commits `f317a32`, `ec74d21`, `71aa99a`) [H], con huecos documentados en
   `DAWN_MISSION_GAPS.md` [H].
4. **Sunrise upstream ha avanzado**: `master` en `f5a4c676` (16-11-2026) [H]. Entre `ec2df8bd` (20-10-2026) y él hay
   unos 60 commits centrados en **cooperativo P2P en red local** [H] y el esquema de ajustes pasa de 18 a 19 [H].
5. **Dawn upstream** tiene `v1.7.3` (13-11-2026) [H], aún sin auditar.
6. Cliente del juego: `destiny2.exe` versión `86657.20.08.23.1800.d2_rc` [H].
7. La referencia "Sunrise 0.3.1" está obsoleta: existe la etiqueta `0.3.1` (17-08-2026) [H], pero el código es 0.6.0
   (`SUNRISE_VER_STRING "0.6.0.0"`) [H]. La última *release* publicada de Sunrise es 0.5.1 [H].

## 2. Proyectos de origen

### 2.1 Project Sunrise (base técnica)

| Campo | Valor | Confianza |
|---|---|---|
| Finalidad | Mod de preservación offline: servidor embebido local, misiones con Lua, exploración, guardado persistente, mods | H (README) |
| Lenguajes | C++ (C++20/23, MSVC v145), Lua 5.4.8 embebido, PowerShell/Python en herramientas | H |
| Remoto | `https://github.com/stanuwu/Sunrise` | H |
| Etiquetas | 0.1, 0.2, 0.2.1, 0.3.1, 0.3.2, 0.5, 0.5.1 | H |
| Versión de código | 0.6.0.0 (`SUNRISE_VER_*`); ajustes esquema 18 en `ec2df8bd`, 19 en `master` | H |
| Licencia | GPL-3.0 | H |
| Dependencias | ImGui 1.92.6, Microsoft Detours, Lua 5.4.8, SQLite 3.53.4 (en `Sunrise/vendor`) | H |
| Compilación | `Sunrise.sln` + `Sunrise.vcxproj` (MSBuild, v145, SDK 10.0.26100); alternativa CMake (clang + xwin) | H |
| Cliente | Build 86657 (`kClientBuild = 86657`) | H |
| Mecanismo de carga | Proxy `steam_api64.dll` en `bin\x64` | H |
| Persistencia | `Sunrise\data\investment.sqlite3` (SQLite) + `settings.json` | H |
| Mods | `state/mods` (manifiesto `mod.json`, `manifestVersion: 3`) | H |
| Cooperativo | `state/coop`, `middleware/gameplay/peer` (esquema 19, solo red local). No probado aquí | H (código) / NV (funciona) |
| Pruebas | Sunrise retiró `docs/` y `tests/` (commit `958eed0a`); no hay pruebas automáticas en su árbol | H |

### 2.2 Project Dawn

| Campo | Valor | Confianza |
|---|---|---|
| Finalidad | Misiones Lua con capacidades nativas en C++, editor de equipamiento ("Loadout Studio"), cámara en tercera persona, vendedores, eventos estacionales | H (README) |
| Remoto | `https://github.com/isinternets/Dawn` | H |
| Versión auditada | 1.7.2 (`production` @ `f58981c`); upstream `v1.7.3` | H |
| Licencia | GPL-3.0; código adaptado de Sundial bajo GPL-3.0-only (`Dawn/vendor/sundial/NOTICE.md`) | H |
| Compilación | `Dawn/Dawn.vcxproj`, MSBuild 18, v145, warnings como errores | H |
| Persistencia | `Dawn\player-state.db` (SQLite con WAL) | H |
| Ajustes | `Dawn\settings.json` (`version: 6`) + `hud.json`, `movement.json`, `player.json`, `camera.json` | H |
| Instalador | `Install/Update/Uninstall-Dawn.ps1` con manifiesto SHA-256 y diario transaccional | H |

### 2.3 Project Rising

| Campo | Valor | Confianza |
|---|---|---|
| Base | Sunrise `ec2df8bd` + funciones de Dawn; commit `240eac8` en la rama `integration/rising` | H |
| Cambios | `client/camera`, `client/hooks/camera`, `core/ui/modules/loadout`, `state/editor`, `state/persistence`, `vendor/sundial`, `rising/` (instalador, licencias, marca) | H |
| Licencia | GPL-3.0-only (incluye código derivado de Sundial) | H |

### 2.4 SunriseMissions y Sundial

- `https://github.com/stanuwu/SunriseMissions`: 47 actividades (campaña, aventuras, strikes, patrullas, espacios
  sociales) e incluye las misiones portadas de Dawn [H].
- `https://github.com/KyleThmpsn/sundial` (v0.6): editor externo de cuentas para Sunrise (esquema 18) y Dawn (≤1.7.2)
  [H, README].

## 3. Cliente Destiny 2

| Elemento | Valor | Confianza |
|---|---|---|
| `destiny2.exe` | `86657.20.08.23.1800.d2_rc`; PE TimeDateStamp `0x5F43138B`, SizeOfImage `0x08A5EA00` | H |
| `packages\` | 2.200 archivos `.pkg` | H |

Ver [CLIENT_COMPATIBILITY.md](CLIENT_COMPATIBILITY.md). El juego no forma parte de este repositorio.

## 4. Incompatibilidades detectadas

| # | Incompatibilidad | Evidencia | Confianza |
|---|---|---|---|
| C1 | Persistencia distinta: Sunrise `investment.sqlite3` vs Dawn `player-state.db` | `investment_store_boot.cpp`, `Dawn/src/state/persistence/persistence.cpp` | H |
| C2 | Ajustes distintos: Sunrise esquema 18/19 vs Dawn `version: 6` con otras claves | archivos `settings.json` | H |
| C3 | Motor de actividades distinto: Dawn `state/activity/coo` + `server/runtime/activity`; Sunrise `client/content/activity` + SDK Lua | árbol de directorios | H |
| C4 | Solo 6 de 1.008 archivos con la misma ruta son idénticos | `PROJECT-RISING.md` | NV |
| C5 | Ambos se cargan como el mismo `steam_api64.dll`: no pueden coexistir activos | instaladores | H |
| C6 | Sundial solo garantiza Sunrise esquema 18; `master` usa esquema 19 | README de Sundial | H |
| C7 | Sunrise exige `client.cheats` para noclip/vuelo; Dawn no | `PROJECT-RISING.md` | NV |
| C8 | `tables::package_of` de Sunrise no reconocía paquetes ≥0x0C00 usados por mods (Rising lo corrigió) | `PROJECT-RISING.md` | NV |

## 5. Riesgos técnicos

| # | Riesgo | Impacto | Mitigación |
|---|---|---|---|
| R2 | La DLL original de Steam solo queda en copias de seguridad tras instalar un runtime | Difícil volver a un cliente limpio | El instalador guarda y restaura la DLL anterior |
| R3 | Sunrise upstream cambia muy rápido | Rebases costosos | Rama `integration/sunrise`, adaptadores y commit base fijo por versión |
| R4 | Sin pruebas automáticas en Sunrise | Regresiones invisibles | Pruebas unitarias propias en CI y pruebas manuales documentadas ([TESTING.md](TESTING.md)) |
| R5 | Huecos de las misiones portadas | Misiones que cargan pero no son completas | Clasificar cada misión como mapa cargado / parcial / jugable |
| R6 | Contenido de terceros sin permiso de redistribución | Riesgo legal | Ningún recurso del juego ni de terceros entra en el repositorio (ADR-008) |
| R7 | Sundial es GPL-3.0-only | Solstice debe ser GPL-3.0-only | GPL-3.0-only y THIRD_PARTY_NOTICES desde el primer commit |
| R8 | Toolchain exigente (v145, MSBuild 18) | Compilaciones no reproducibles | Toolchain exacto en [BUILD_GUIDE.md](BUILD_GUIDE.md) y CI |

## 6. Pendiente

- Auditar Dawn v1.7.3 y Sunrise `f5a4c676`.
- Pruebas en el juego de cada subsistema ([TESTING.md](TESTING.md)).
- Recalcular la comparación archivo a archivo Dawn↔Sunrise (C4) con un script propio.
