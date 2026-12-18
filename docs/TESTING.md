# Pruebas

## Selección de personaje

### Foco 3D del selector

Con `characterSelect.keyLightYawDegrees` en −76 (o sin la clave), comprobar en el registro `ev=select_key_light stage=attach ... result=ok` al llegar al selector, una línea `pass=depth` y otra `pass=lighting`, y `stage=detach` al entrar en órbita o salir. Con 0 no debe aparecer ninguna. En las tres clases, la luz cálida debe entrar desde la izquierda de la imagen, alineada con el haz, y el lado derecho del personaje debe quedar en sombra. Las sombras deben quedar unidas al modelo. Repetir con un overlay activo (Discord, Steam o RTSS) y comprobar que la interfaz de Solstice sigue apareciendo.

### Creación de personaje

Desde el selector, abrir un hueco vacío para llegar a «SELECT CLASS». Con −76, la luz debe entrar desde la izquierda en las tres clases y el lado derecho del personaje debe quedar en sombra. El fondo y el suelo deben verse oscuros, con el haz cálido y el polvo arriba a la izquierda. El registro debe mostrar `ev=select_key_light stage=depth ... result=ok`. Pasar el cursor por las tres clases y comprobar que el título, el nombre de la clase y la descripción se leen en gris claro, que el símbolo de la clase detrás del texto aparece en gris y que las insignias tienen relleno carbón con su borde y emblema de color. El cursor debe verse blanco y nítido encima de las insignias. Cambiar de clase varias veces, también Titán → Cazador justo después de cargar, y comprobar que ningún fotograma vuelve a la pared blanca. Con el Hechicero, la energía de su mano debe conservar el color sobre el fondo oscuro. El contorno del personaje no debe tener halo blanco, tampoco en los pies. Con 0 vuelve la luz original desde la derecha y el fondo claro con el haz encima. Volver al selector con Escape y comprobar que su fondo no cambia.

### Aviso de salida del selector

Con tres personajes, pulsar Escape y comprobar que «¿SEGURO?», la pregunta, «Confirmar» y «Cancelar» conservan el brillo original de extremo a extremo. Verificar que no quedan rombos dorados encima del aviso ni debajo del borde inferior. Cancelar con Escape y comprobar que vuelven los tres rombos. Volver a abrir el aviso y confirmar la salida al escritorio.

### Comprobaciones visuales

Verificar que el logo y el estado de Solstice se ocultan solo durante la selección. Comprobar que los rombos decorativos aparecen junto a las filas ocupadas, sin tapar el menú al seleccionar una tarjeta. Verificar la legibilidad de los textos en español e inglés, la posición de las líneas centrales, el haz cálido desde la esquina superior izquierda y el brillo del suelo. Comprobar que las tarjetas vacías siguen permitiendo crear personajes.

Con `invertSplashScreens` activo, revisar en el registro de Sunrise las transformaciones `rule=crest` de `0x80B46183` (león), `0x80B46184` (serpiente) y `0x80B46186` (ave). Cada recurso debe medir 1 115 264 bytes. En cada fila, las primeras 24 columnas deben ser transparentes y las columnas 24 a 696 deben conservar el alfa original de las columnas 0 a 672. Verificar que las 24 columnas finales del original estaban vacías y que los 64 bytes de relleno se conservan. Un tamaño inesperado debe dejar el recurso intacto.

En SDR de 8 bits con `invertSplashScreens` activo, alternar entre Cazador, Titán y Hechicero. En la creación de personaje, cambiar de clase rápido varias veces y dejar al Cazador en sus dos poses (una lanza el cuchillo): no debe aparecer ningún fotograma con la pared blanca. Elegir una clase para pasar a Personalizar y volver con Escape: el paso debe ser un corte limpio, sin fotogramas oscuros sobre Personalizar ni la cara teñida de morado. Comprobar que la serpiente, el león y el ave de fondo se ven en gris carbón con bordes suaves, que las tarjetas de la derecha conservan sus colores y que no aparecen manchas blancas al mover el cursor o cambiar de armadura. Revisar en particular las sombras bajo el hombro del Titán y los brillos violeta y ámbar del Hechicero. Entrar en órbita y volver a selección para comprobar la desactivación y reactivación del efecto. Observar varios ciclos de partículas sobre el ave. Comprobar que el brillo no abre huecos circulares y que el haz superior no deja un borde negro en los cascos. Comparar con el encuadre nativo. Verificar que se conserva el tamaño del personaje y que solo el emblema se desplaza 24 px a la derecha a 1080p, sin cambiar de altura. Con el cursor quieto, observar al menos 65 segundos las franjas y las motas en el haz que cae desde la izquierda hacia el centro. Revisar que el ciclo transcurre sin saltos ni parpadeos y que la animación no desplaza las tarjetas ni la cámara. Revisar la transición sobre la hombrera del Titán y las telas oscuras del Cazador. Comprobar que la luz cálida alcanza el casco, el hombro del lado izquierdo de la imagen y el pecho sin borrar el detalle de la armadura ni teñir las partículas del Hechicero. Comprobar que el cursor se alinea con las tarjetas y la opción de salir. Repetir en 16:9 y 21:9.

En la creación de personaje, con las tres clases: la figura debe verse iluminada por el haz desde arriba a la izquierda: la mitad izquierda de la figura (vista desde la cámara), del casco a los pies, iluminada, y la mitad derecha en sombra, con un paso suave entre ambas y sin la sala blanca reflejada en el casco o el visor; el brillo del casco y del visor debe estar del lado izquierdo, el del haz. Ampliar los bordes del casco del Titán, la hombrera y la capa del Cazador: no debe haber puntos ni un contorno blanco. El orbe del Hechicero debe verse luminoso en todas sus fases, con núcleo claro, halo suave sobre la pared oscura y sin huecos negros, y su luz debe teñir el hombro y el brazo. El resto del fondo no debe aclararse. Al pie de la figura no debe verse niebla ni humo gris, ni el círculo de luz del haz: el suelo debe tener el mismo tono que la pared, sin línea visible entre ambos, tampoco en los primeros fotogramas al cambiar de clase. Al entrar desde la pantalla de carga, la escena debe pasar por negro durante el acercamiento de cámara, sin mostrar la sala blanca ni un velo gris, y no debe haber una línea horizontal clara a la altura de los pies. En Personalizar el fondo debe verse oscuro, con el haz, sin fotogramas blancos al entrar ni al volver con Escape, y la iluminación de la cara no debe cambiar. Con el nivel `client` en `info`, el registro debe mostrar `ev=select_key_light stage=ambient`, `stage=wall`, `stage=creation` y `stage=intro` una vez.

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
