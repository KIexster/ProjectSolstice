# Pruebas

## Pruebas unitarias (automáticas)

```powershell
.\scripts\run-unit-tests.ps1
```

Compila `tests/unit/solstice_core_tests.cpp` con MSVC (Build Tools 18, `/W4 /WX`) en
`F:\Compilaciones\ProjectSolstice\tests` y lo ejecuta. También corre en GitHub Actions (`.github/workflows/build.yml`).

El mismo comando ejecuta las pruebas de campaña en SQLite temporal y los ensayos de contenido y actualizaciones del launcher. El ensayo de importación usa datos sintéticos y una función de hash simulada. La implementación real de SHA-256 se comprueba por separado con un vector conocido. No se inicia el juego ni se modifican partidas reales.

Cubren las partes puras de Solstice Core:

| Área | Qué se comprueba |
|---|---|
| Registro de módulos | orden por dependencias, orden estable sin dependencias, duplicados, dependencias inexistentes, ciclos, especificaciones inválidas, capacidad máxima, módulos desactivados y sus dependientes, deshacer en orden inverso cuando un módulo falla, `stop` idempotente |
| `solstice.json` | ida y vuelta serializar/leer, valores por defecto, claves desconocidas (contadas y saltadas), BOM UTF-8, tipos erróneos, falta de `schemaVersion`, texto sobrante, archivo demasiado grande, esquema más nuevo (no se toca) |
| Identidad del cliente | cabecera PE de la build 86657 aceptada; otra build rechazada; PE32, cabeceras truncadas, puntero nulo y basura → ilegible |

Último resultado (11-12-2026): **72 comprobaciones, 0 fallos**.

## Instalador (automático, sobre una copia desechable)

```powershell
.\tools\install\tests\Test-SolsticeInstaller.ps1 -GameExe 'F:\Games\Destiny 2\destiny2.exe' -PreviousDll 'F:\Games\Destiny 2\bin\x64\steam_api64.dll'
```

Crea una carpeta de juego falsa en `F:\Compilaciones\ProjectSolstice\installer-test` (copia de `destiny2.exe` y de la DLL
anterior), y comprueba `-WhatIf`, instalar, conservar `bin\x64\Sunrise`, apartar la DLL de la raíz, `-Restore`, `-Update`,
`-Uninstall` y el rechazo de un paquete manipulado. Nunca toca el juego real y borra la carpeta al terminar.

Último resultado (11-12-2026): **12 comprobaciones, 0 fallos**. Durante la adaptación apareció un fallo heredado de
Rising/Dawn: con `-WhatIf`, `Get-FileHash` no devuelve nada y la vista previa se rompía. Se sustituyó por un SHA-256 de .NET.

## Pruebas en el juego (manuales, pendientes)

Ninguna se ha ejecutado todavía con la DLL de Solstice. Requieren al usuario con el juego cerrado para instalar
y abierto para probar. Procedimiento de cada una: instalar la DLL de `F:\Compilaciones\ProjectSolstice\build\x64\Release`
en `bin\x64` (guardando la anterior en `.runtime-backups`), lanzar, revisar `bin\x64\Sunrise\logs\sunrise.log`.

| # | Prueba | Resultado esperado | Estado |
|---|---|---|---|
| S1 | Arranque | Log: `ev=solstice stage=boot version=0.1.0-dev result=ok`, `stage=compatibility result=supported` | OK 11-12-2026 (log: boot ok, supported 0x5F43138B / 0x08A5EA00) |
| S2 | Primer arranque sin `solstice.json` | Se crea `bin\x64\Sunrise\solstice.json` con los valores por defecto (`result=created written=1`) | OK 11-12-2026 (log y archivo creado) |
| S3 | `solstice.json` inválido | Se renombra a `solstice.json.invalid`, se escribe uno nuevo, log `result=recovered` | Pendiente |
| S4 | `loadoutStudio: false` | La página Loadout no aparece en el menú | Pendiente |
| S5 | `thirdPersonCamera: false` | No hay página Camera; F5 no cambia la cámara | Pendiente |
| S6 | `movementWithoutCheats: false` sin cheats | Movement muestra el aviso; noclip y vuelo no se activan | Pendiente |
| S7 | Marca | HUD y título del menú dicen "PROJECT SOLSTICE" | Parcial 11-12-2026: tarjeta del HUD y pantalla de título vistas (captura del usuario); falta el menú |
| S8 | Regresión Rising | Cámara, Loadout (dar un objeto) y destinos funcionan como en Rising 0.2.3 | Pendiente |
| S9 | Cierre | Log `ev=shutdown result=ok`, sin cuelgues | Pendiente: la primera sesión terminó sin línea de cierre en el log |
