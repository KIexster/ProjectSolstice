# Project Solstice — Decisiones de arquitectura (ADR)

Estado de cada decisión: **Propuesta** (pendiente de confirmación del usuario), **Aceptada**, **Sustituida**.

---

## ADR-001 — Estrategia de integración

- Estado: **Aceptada** (11-12-2026, el usuario aprobó la recomendación)
- Fecha: 11-12-2026

### Contexto (hechos del informe de descubrimiento)

- Dawn es un volcado de Sunrise (06-09-2026) que divergió mucho: solo 6 de 1.008 rutas comunes son idénticas
  según Project Rising; no hay ancestro común en git.
- Sunrise es el proyecto vivo: ≈60 commits en el último mes, mods, SDK Lua, cooperativo LAN en `master`.
- Las misiones de Dawn ya están portadas a la API de Sunrise en SunriseMissions (con huecos documentados).
- Project Rising ya validó que las funciones de Dawn se pueden portar a Sunrise módulo a módulo
  (cámara, Loadout Studio, pantalla de título, instalador), con pruebas en el juego para cámara y Loadout.

### Opciones evaluadas

| Opción | Estabilidad | Cobertura | Coste mantenimiento | Riesgo regresiones | Veredicto |
|---|---|---|---|---|---|
| 1. Base Dawn + funciones de Sunrise | Media | Pierde coop, mods, SDK nuevo | Muy alto: Dawn no sigue a Sunrise | Alto | Descartada |
| 2. Base Sunrise + funciones de Dawn | Alta | Alta | Medio: seguir upstream | Medio | **Base elegida** |
| 3. Núcleo nuevo con adaptadores a ambos | Baja al inicio | Nula hasta reescribir | Muy alto | Muy alto | Descartada (sería reescritura) |
| 4. Reconstruir desde el ancestro común | — | — | — | — | No viable: no hay ancestro en git y Sunrise ya superó ese punto |
| 5. Híbrida | | | | | **Elegida como 2 + capa Solstice** |

### Decisión propuesta

**Opción 5 = Opción 2 con una capa Solstice explícita**, continuando el trabajo de Project Rising:

1. El runtime de Solstice es un fork de Sunrise seguido en una rama `integration/sunrise` que se actualiza desde
   `stanuwu/Sunrise`. No se reescriben subsistemas de Sunrise que funcionan.
2. Las funciones exclusivas de Dawn entran como módulos aislados bajo `src/compatibility/dawn/` (o en su ruta
   natural si se integran del todo), cada uno detrás de un *feature flag* en `solstice.json`.
3. Solstice Core es una capa fina dentro de la misma DLL: registro de módulos con dependencias declaradas,
   configuración versionada, compatibilidad de cliente centralizada y diagnóstico. Envuelve los puntos de
   arranque de Sunrise; no crea un segundo runtime.
4. El trabajo de Rising (sin confirmar) se importa como primera serie de commits, con atribución, y después se
   reaplica sobre la base de Sunrise elegida en ADR-002.
5. El resultado final no conserva el nombre Sunrise en la interfaz, pero sí los créditos y licencias.

### Consecuencias

- Una sola DLL, un solo runtime, una sola base de datos (requisito de los criterios de aceptación).
- Coste continuo de rebase contra Sunrise: se mitiga con commits pequeños y módulos aislados.
- Las misiones se mantienen en formato SunriseMissions; los huecos frente a Dawn se cierran misión a misión.

---

## ADR-002 — Commit base de Sunrise

- Estado: **Aceptada: opción A** (11-12-2026). El cooperativo de Sunrise nuevo se integra en 0.5.0.

| Opción | Pros | Contras |
|---|---|---|
| A. `ec2df8bd` (base de Rising, 20-10-2026, esquema 18) | Rising ya compila y está instalado; compatible con Sundial 0.6 y sus mods | Sin cooperativo; se queda atrás de upstream |
| B. `9ab7b50b` (copia local, 09-11-2026, esquema 19) | Incluye cooperativo LAN; sin red adicional | Sundial 0.6 solo garantiza esquema 18; hay que reaplicar Rising |
| C. `f5a4c676` (upstream actual, 16-11-2026) | Lo más reciente | No está en local; contenido sin auditar; mismo problema con Sundial |

**Recomendación:** empezar en **A** para tener en pocos días una base que compila y arranca idéntica a lo que el
usuario ya juega, y migrar a **C** en la rama `integration/sunrise` en cuanto se audite ese commit. El cooperativo
(objetivo 0.5.0) no se necesita para el MVP offline.

---

## ADR-003 — Licencia

- Estado: **Aceptada** (aplicada en README.md y THIRD_PARTY_NOTICES.md)
- GPL-3.0-only para todo el repositorio, porque se reutiliza código de Dawn derivado de Sundial (GPL-3.0-only) y de
  Sunrise (GPL-3.0). `THIRD_PARTY_NOTICES.md` conserva los avisos de Sunrise, Dawn, Sundial, ImGui (MIT), Detours (MIT),
  Lua (MIT) y SQLite (dominio público).

## ADR-004 — Sistema de compilación

- Estado: **Aceptada** (ver docs/BUILD_GUIDE.md)
- Mantener lo que ya usa Sunrise: `.sln` + `.vcxproj` (MSBuild 18, v145, SDK 10.0.26100, x64) como vía principal en Windows,
  y el `CMakeLists.txt` existente como vía secundaria. No se impone CMake como única vía.
- Todas las compilaciones en `F:\Compilaciones\ProjectSolstice` (preferencia del usuario: nunca en C:).

## ADR-005 — Persistencia

- Estado: **Propuesta**
- Almacén único: el `investment.sqlite3` de Sunrise. Se añade un importador de solo lectura desde `Dawn\player-state.db`
  (v5) con copia de seguridad previa. Las copias automáticas siguen el modelo de Rising (`editor-backups`).

## ADR-006 — Configuración

- Estado: **Aceptada, primera parte implementada** (0.1.0-dev): in\x64\Sunrise\solstice.json, esquema 1, con los flags de Dawn y la comprobación de cliente. Los ajustes de Sunrise siguen en su settings.json (esquema 18) para que Sundial reconozca el runtime; el mapeo de Dawn/settings.json queda pendiente.
- `solstice.json` con `schemaVersion`, que envuelve los ajustes de Sunrise (esquema 18/19) y mapea las claves de
  `Dawn/settings.json` (v6) que tengan equivalente. Migraciones explícitas por versión y recuperación a valores por defecto
  con copia del archivo inválido.

## ADR-007 — Launcher

- Estado: **Propuesta**
- Fase 1: el instalador transaccional de Rising (heredado de Dawn) renombrado a Solstice, con verificación de cliente
  86657 por versión y hash.
- Fase 2 (0.4.0): aplicación de escritorio. Candidata: C++ con Win32 + Dear ImGui, que ya es dependencia del proyecto y
  evita añadir .NET o Qt. Se reevaluará cuando el núcleo funcione.

## ADR-008 — Contenido de terceros

- Estado: **Propuesta**
- Ningún recurso de otros juegos ni contenido de terceros sin permiso de redistribución entra en el repositorio.
  El framework de habilidades (post-MVP) se diseña con definiciones propias.
- SunriseMissions (16-12-2026): el repositorio no tiene archivo LICENSE. Según comunicó Romeo, su autor,
  stan (stanuwu), le indicó que tiene la misma licencia que Sunrise (GPL-3.0) y que olvidó activarla en
  GitHub. Con ese permiso, el paquete completo incluye los `.lua` de la revisión `f360baf` sin modificar,
  fuera del repositorio (se descargan al empaquetar), con créditos en `THIRD_PARTY_NOTICES.md`. Queda
  pendiente que el repositorio publique el LICENSE para que conste.
- Mods derivados (19-12-2026): `mods/solstice.homecoming-escenas` guarda en el repositorio un
  `mission_towerfall.lua` modificado de `f360baf`, con su parche (`mods/patches/`) y su origen, bajo
  GPL-3.0. Los `.lua` sin modificar siguen fuera del repositorio.

## ADR-009 — Ubicación

- Estado: **Aceptada** (indicación del usuario: trabajar en `F:\Games`)
- Repositorio en `F:\Games\Project Solstice`. Compilaciones en `F:\Compilaciones\ProjectSolstice`.

## ADR-010 — Solstice Core dentro de la DLL

- Estado: **Aceptada** (11-12-2026)
- Código en `Sunrise/src/solstice/` (espacio de nombres `solstice::`), compilado en la misma DLL.
- `solstice::core::ModuleRegistry`: módulos con nombre, dependencias explícitas, orden determinista (Kahn, desempate
  por orden de registro), detección de duplicados/ausentes/ciclos, módulos desactivados que arrastran a sus dependientes,
  arranque con deshacer inverso. Sin asignaciones de memoria ni llamadas al sistema: probado con pruebas unitarias.
- `solstice::runtime::initialize` se ejecuta en `core::initialize` justo después de ajustes y logging, y registra
  `solstice.config` → `solstice.compatibility` → `solstice.features`.
- Plan de migración: las etapas de arranque de Sunrise (`ui`, `content_manifest`, `investment_store`, `state`,
  `middleware`, `server`, `client`) pasan al registro una a una, con prueba en el juego en cada paso. Hasta entonces
  se mantiene la cadena original de `core_runtime.cpp`, que ya está probada.