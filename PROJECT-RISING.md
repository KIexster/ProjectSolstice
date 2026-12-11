# Project Rising

Runtime de Destiny 2 que une Project Sunrise y Project Dawn. Ambos son GPL-3.0; Dawn incluye
código derivado de Sundial bajo GPL-3.0-only, así que Project Rising se distribuye como
GPL-3.0-only y conserva los créditos y avisos de los dos proyectos.

## Base

- Sunrise, commit `ec2df8bd` (20-10-2026, versión 0.6.0, ajustes esquema 18, cuenta SQLite v3):
  la versión con la que es compatible Sundial 0.6, que instala Haven y Furias III.
- Rama `project-rising` (worktree de `F:\Compilaciones\sunrise`).
- Parche de Haven: `Sunrise/src/server/bap/encrypted/push/activity/activity_mission_seed_roster.cpp`
  publica la burbuja de una actividad añadida por un mod en lugar de rechazarla
  (el catálogo `activity_sdk.pack` solo contiene contenido original).
- Se mantienen la carpeta `Sunrise`, la versión 0.6.0 y el esquema de ajustes para que Sundial
  siga reconociendo el runtime. La marca "Project Rising" va en la interfaz.

Código de Dawn de referencia: `F:\Compilaciones\dawn` (rama `production`, v1.7.2, commit `f58981c`).

## Diagnóstico

Dawn parte de Sunrise y comparte su arquitectura (client, core, middleware, server, state, steam),
pero se han separado mucho: de 1.008 archivos con la misma ruta solo 6 son idénticos, y Dawn tiene
1.133 archivos propios. No se puede fusionar con git: cada función se traslada adaptándola a las
interfaces de Sunrise.

## Funciones elegidas y tamaño en Dawn

| Función | Código en Dawn | Tamaño |
|---|---|---|
| Cámara, HUD y movimiento | `client/camera`, `client/movement`, `core/ui/hud`, `core/ui/modules/hud` | ~1.600 líneas |
| Instalador y actualizador | `tools/install/*.ps1`, `Uninstall-Dawn.ps1` | ~500 líneas PowerShell |
| Loadout Studio | `core/ui/modules/loadout`, `state/editor`, `middleware/datagen/family4/loadout`, `state/account` | ~18.000 líneas |
| Misiones de Dawn | `scripts/*.lua` + sistema de capacidades nativas en `state/activity` (402 archivos propios; `vanilla/` con Adieu, Homecoming y One AU, 12.760 líneas) | el más grande |

## Fases

1. **Cámara, HUD y movimiento.** Pequeño y aislado; Sunrise ya tiene `client/movement` y le falta
   `client/camera`. Sirve para fijar el método de trabajo y la compilación.
2. **Instalador y actualizador.** Adaptar `Install-Dawn.ps1` a Project Rising: DLL solo en
   `bin\x64`, copias de seguridad en `.rising/release-backups`, no tocar las carpetas de Dawn
   ni de Sunrise original.
3. **Loadout Studio.** Dawn edita su propia base `player-state.db`; Sunrise usa
   `Sunrise\data\investment.sqlite3` (v3), que también edita Sundial. Hay que reescribir la capa de
   cuenta sobre la de Sunrise y evitar escribir mientras Sundial instala.
4. **Misiones de Dawn.** Sus guiones Lua usan otra API (grafos de pasos y capacidades nativas con
   recibos) que no existe en Sunrise. Se portarán misión a misión, empezando por las que
   SunriseMissions no tiene (Omega, Beyond Infinity, The Gateway, A Deadly Trial, Deep Storage,
   Hijacked, Homecoming, Adieu, One AU).

## Progreso

### Fase 1 (12-11-2026) — probada en el juego: funciona (tercera persona en Haven, marca visible)

- Cámara en tercera persona de Dawn: `client/camera/*` (ajustes en `Sunrise\camera.json`,
  mismo formato que Dawn), `client/hooks/camera/third_person.cpp` y `policy.h`,
  `client/hooking/call_gate.h`, página "Camera" en el menú (`client/ui/camera`).
  Teclas por defecto: F5 alterna, F6 trasera, F7 frontal; se pueden reasignar.
  Se engancha junto al teletransporte (`client_hook_activation.cpp`), lee teclas en su
  fotograma (`teleport_lifecycle.cpp`) y se desengancha antes que él al cerrar.
- Pendiente: la vista "solo cámara" de Dawn (`clean_view`: ocultar HUD, personaje y arma)
  necesita enganches del renderizador que Sunrise no tiene.
- Movimiento: Dawn y Sunrise tienen las mismas funciones (teletransporte, noclip, vuelo,
  patinaje con espada). Diferencia: Sunrise exige `client.cheats` para noclip y vuelo (y el
  progreso no se guarda con trampas); Dawn no. Sin cambiar hasta que el usuario decida.
- HUD: Sunrise ya tiene más capas que Dawn. Solo cambia la marca: "PROJECT RISING" en el
  logotipo del HUD y en el título del menú; créditos de Sunrise y Dawn en "Source / Credits".
- Movimiento como Dawn (decisión del usuario): la página Movement (teletransporte, noclip,
  vuelo, patinaje) funciona sin `client.cheats` y el enganche de noclip se instala siempre.
  La munición infinita (página Player) sigue necesitando `client.cheats`.

### Fase 2 (12-11-2026) — instalador

- `rising/install/Install-Rising.ps1` (adaptado del de Dawn): transaccional con diario en
  `<juego>\.rising\release-backups`; reemplaza solo `bin\x64\steam_api64.dll`, aparta un
  `steam_api64.dll` de la raíz, escribe `.rising\release.json` y `.rising\licenses`. No toca
  `bin\x64\Sunrise`, las carpetas de Dawn ni los ajustes de pantalla. Modos: instalar,
  `-Update` (sin bajar de versión), `-Restore`, `-Uninstall` (deshace todo, de la más reciente
  a la primera) y `-WhatIf`. Lanzadores `.cmd` y `LEEME.txt`.
- `rising/install/New-RisingRelease.ps1 -Release X.Y.Z` crea
  `build\releases\ProjectRising-X.Y.Z.zip` con `release.json` (tamaño y SHA-256 de cada archivo).
- Licencias en `rising/licenses` (Sunrise, avisos de terceros, Dawn, aviso de Sundial).
- Probado en el juego del usuario: instalar, restaurar (vuelve la DLL exacta), reinstalar y
  desinstalar en simulación. Instalada la 0.1.0.

### Fase 3 (12-11-2026) — Loadout Studio: probado en el juego con la 0.2.1 (funciona: Furias III se da y aparece en el inventario)

- Copiados de Dawn: `core/ui/modules/loadout/**` (página "Loadout"), `state/editor/**`,
  `state/account/inventory/placement.h`, `client/hooks/bootflow/bc7_codec.*`, `vendor/sundial/*`.
  Se usa la `middleware/datagen/family4/loadout` que Sunrise ya trae.
- `state/persistence/persistence.*` (nuevo): las funciones que llama el editor, sobre el almacén
  de Sunrise (`investment::store`): copia `Sunrise\editor-backups\investment-*.sqlite3` antes del
  primer cambio de cada sesión, escribe con `write_account` bajo `g_mutex` rechazando si la cuenta
  cambió en el juego, y avisa al juego con `server::bap::arm_account_resync_everywhere()`.
- Adaptaciones a Sunrise:
  - `operator==` por defecto en los tipos de cuenta (`inventory_state.h`, `account_state.h`).
  - Ranura 17 `artifact` (nombre "Artifact").
  - Habilidades en el objeto de subclase (`kAbilityFields`, `ability_entry` en `edit.h`).
  - Sin correo (`in_postmaster` siempre falso; un compartimento lleno rechaza el objeto).
  - Sin estado de tirada aleatoria ni grupo de tiradas por ranura (solo el grupo curado).
  - Una sola fuente (pesos por trazo manual); sin valor de estadística de acción en la caché,
    así que la obra maestra de armas no se marca.
  - `loadouts.json` y las exportaciones en la carpeta `Sunrise`.
- Conectado en `core_runtime.cpp`, `graphics_renderer_lifecycle.cpp` (vista previa) y
  `graphics_window_input.cpp` (portapapeles). Instalada como 0.2.0 con `-Update`.
- 0.2.1 (primera prueba en el juego: la página carga):
  - Sunrise `tables::package_of` no reconoce paquetes desde 0x0C00 y los mods de Sundial usan
    0x0CFA–0x0CFF, así que los objetos de mods (Furias III) parecían marcadores y se ocultaban
    con los "Dummy Items". `readable_tag` (catalog_packages.cpp) y `valid_tag` (preview.cpp)
    aceptan hasta 0x0FFF.
  - El Apply se rechazaba ("Equipped gear must match its equipment slot") por equipo que el
    catálogo de Dawn no conoce; ahora solo se exige a lo que la edición cambió, y el mensaje
    dice ranura y hash. El resolutor de Sunrise sigue validando todo.

### Fase 4 (12-11-2026) — misiones de Dawn: ya cubiertas por SunriseMissions

- Las misiones de Dawn no son portables como módulo: cada una tiene C++ propio
  (`state/activity/<misión>`) sobre el motor `coo` (~30.000 líneas) y el servidor de
  actividades de Dawn (`server/runtime/activity`, ~23.000), distinto del de Sunrise.
- SunriseMissions ya las portó a la API de misiones de Sunrise (ver `scripts/DAWN_MISSION_GAPS.md`
  en `bin\x64\Sunrise\scripts`): Omega `mission_scot`, Homecoming `mission_towerfall`, Adieu
  `mission_journey`, One AU `mission_ember`, New Light `mission_launchpad`, Beyond Infinity
  `adventure_vod`, Deep Storage `adventure_whisk`, Hijacked `adventure_rumba`, The Gateway
  `mission_abs`, Tree of Probabilities `strike_pact`/`mission_pact`, A Garden World
  `strike_bond`/`mission_bond`. Commit de los guiones del usuario: `71aa99a` (15-10-2026),
  compatible con la base `ec2df8bd`.
- Lo que falta frente a Dawn (cinemáticas, fases de jefe, eventos de escena) está listado en ese
  documento; cerrarlo es trabajo por misión con pruebas en vivo.

### Dawn 1.7.3 (14-11-2026) — pantalla de título con la marca de Project Rising (0.2.3, sin probar en el juego)

- Revisión de la 1.7.3: Loadout Studio ya estaba al día (se portó desde `f58981c`); los
  diagnósticos de Dawn no se traen; el arreglo de Homecoming no aplica (SunriseMissions). Faltaba
  la pantalla de título, que se porta con la marca propia (decisión del usuario).
- Código copiado de `F:\Compilaciones\dawn` con espacio de nombres `sunrise::`:
  `client/hooks/bootflow/bootflow_texture_override.*` (sustituye al de Sunrise; el original está en
  `build/bootflow_texture_override.*.sunrise-backup`), `bootflow_texture_recolour.*` (recoloreado del
  splash de Bungie y la selección de personaje; BC7 con `bc7_codec`),
  `client/hooks/graphics/renderer/graphics_splash_invert.*` (pantallas de carga claras → azul
  marino) y `graphics_title_filigree.*` (medallones animados y pulso del rótulo).
- Conexiones: `graphics_renderer_frame.cpp` (las dos capas después de `ImGui::NewFrame()`, en la
  lista de fondo), `graphics_renderer_lifecycle.cpp` (`release()`), `retail_log_enqueue_observer.cpp`
  (`note_state` con los estados "Entering state '…'" del juego, antes del umbral de registro).
- Ajustes nuevos en `client` (por defecto, sin tocar el esquema 18): `invert_splash_screens` (true),
  `title_filigree` (true), `dump_gpu_entries` (false).
- Arte: `rising/branding/make_title_textures.py <Dawn resources/bootflow> Sunrise/resources/bootflow
  [vista.png]` genera las 23 DDS (RGBA8 sin mips, alfa directo, mismo tamaño que las originales).
  Se conservan de Dawn la base azul `80A145FF`, el campo y la V de `80A14607` y los marcadores
  transparentes; el emblema de Dawn se sustituye por el de Rising (sol sobre el horizonte con muesca,
  dos alas en V, estrella, líneas de reflejo) en el azul que detecta la filigrana, y el rótulo de las
  12 tiras de idioma dice "PROJECT RISING" (Bahnschrift Bold 34 px). La ventana del pulso del rótulo
  se amplió a x 0.30..0.70 porque el texto es más ancho que "DAWN". Las DDS de Sunrise están en
  `build/bootflow-sunrise-backup/`.
- Compilada sin avisos; las 23 texturas comprobadas dentro de la DLL. Release
  `build/releases/ProjectRising-0.2.3.zip`.
- Incluye el arreglo de Codex del 13-11 (15:18) en `client/content/scenarios` (la búsqueda de filas
  del lanzador termina una vuelta completa antes de darse por acabada); Codex lo había instalado como
  DLL suelta (78.400.512 bytes) sin release. Esa DLL queda en
  `.runtime-backups\rising-0.2.2-codex-launcher-20261114-091334` y en la copia del instalador.
- Instalada el 14-11-2026 con `Install-Rising.ps1 -Update` (copia
  `.rising\release-backups\20261114-091355-072-8994f4a5`); SHA-256 comprobado. Falta probarla en el juego.

## Reglas

- Compilar siempre en `F:\Compilaciones` (MSBuild 18, v145, `/m:2 /p:PreferredToolArchitecture=x64`).
- Nunca instalar con el juego abierto; guardar copia de la DLL anterior en
  `F:\Games\Destiny 2\.runtime-backups`.
- Nada se publica en GitHub sin que el usuario lo pida.
