# Creador de personajes y Nueva Luz

Adaptación del flujo de [Dawn PR 10](https://github.com/isinternets/Dawn/pull/10) a la base SQLite de Solstice.

## Recorrido

Con una cuenta nueva, usar el creador del juego. En una cuenta existente, crear un personaje en una ranura
libre. Al confirmar, Solstice guarda la apariencia, selecciona al personaje y prepara Nueva Luz.
Cuando el cliente está en órbita, el Director solicita `mission_launchpad` automáticamente. Si se interrumpe
la misión, queda pendiente para la siguiente sesión. Una vez que el servidor confirma la finalización,
la siguiente entrada en órbita solicita `city_tower_social_d2`. El viaje termina al confirmar la llegada.
En la Torre se puede aceptar el encargo de Amanda Holliday para [la Guerra Roja](RED_WAR.md).

Hace falta la carpeta de [SunriseMissions](https://github.com/stanuwu/SunriseMissions/tree/f360baf)
en `bin\x64\Solstice\scripts` (antes `bin\x64\Sunrise\scripts`, que se sigue leyendo mientras no exista la nueva), incluido `mission_launchpad\mission_launchpad.lua` y las bibliotecas de
`lib`. El guion de referencia todavía carece de algunas escenas, movimientos y entregas de objetos.
Se conserva el equipo inicial de clase para evitar depender de las entregas pendientes.

## Comprobación previa en Launcher 1.0.1

1. Abrir **Campañas**. Cada fila muestra el primer archivo ausente, vacío o diferente respecto a la [revisión de referencia](https://github.com/stanuwu/SunriseMissions/tree/f360baf2b49f2da0840140c994d28adfa62f50f4). **Copiar enlace** copia la dirección de esa revisión. El instalador completo de Solstice añade los guiones de esa revisión que falten. No sustituye los que ya existen, aunque estén vacíos o sean de otra revisión.
2. Con el juego cerrado, elegir **Importar** y seleccionar una carpeta local que contenga `lib` y las carpetas de misión. Se comprueban `lib/campaign.lua`, `lib/flow.lua`, `lib/mission_lib.lua` y los archivos principales de `mission_launchpad`, `mission_towerfall` y `mission_journey`. La [lista de hashes](../tools/launcher/src/campaign_content.h) corresponde a los bytes originales. Cambiar finales de línea también cambia el hash.
3. Solo se copian archivos coincidentes que falten. Un archivo vacío, modificado o personalizado ya instalado se conserva. Para sustituirlo, guardar primero una copia fuera de scripts y retirarlo manualmente antes de importar. **Verificar** vuelve a leer la instalación.
4. Las tres misiones comparten las bibliotecas. La ausencia de una misión posterior no impide verificar Nueva Luz. El indicador es informativo y no bloquea el juego libre. No comprueba objetivos, escenas o compatibilidad real del catálogo.

## Recuperación en órbita

Con el HUD activo, un aviso explica si falta el guion principal, falla la consulta de progreso o hay un destino ausente o ambiguo. Las consultas fallidas se reintentan hasta tres veces. Mientras el aviso permita reintentar, usar **Ctrl+Mayús+R** con el juego en primer plano o **Esc** para cancelar durante esa visita a órbita. No hace falta abrir Activity Hub.

Si el aviso indica guardado pendiente, esperar sin cerrar el juego. Se reintenta una vez por segundo y se bloquean los lanzamientos automáticos hasta confirmar el cambio. El reintento en memoria no garantiza recuperar el evento si se interrumpe el proceso antes de escribir.

## Partidas anteriores

Los personajes existentes conservan sus identificadores, sus objetos y su cabecera de apariencia.
La base añade los desbloqueos de plantilla y la tabla `solstice_intro`. Solo las creaciones nuevas
reciben una fila en ella. La etapa 1 espera el final de Nueva Luz y la 2 espera la llegada a la Torre.
Al eliminar un personaje se elimina también su fila dentro de la transacción del borrado.
El personaje provisional de la pantalla inicial solo se usa para la presentación de una cuenta vacía.

## Verificación

`scripts/run-unit-tests.ps1` crea una base temporal de SQLite y prueba el gestor de personajes con un
catálogo simulado. Cubre las tres clases, la cabecera de apariencia, el borrado, la reutilización de
identificadores, una actualización desde la versión 3, la reversión de transacciones y el viaje a la Torre.
El inicio del Director y las señales de misión se simulan. Falta comprobar en el cliente 86657 la primera
pantalla, la transición desde el creador, las cinemáticas, los objetivos y la llegada a la Torre.
Revisar `ev=new_light` y `ev=mission_launch` si el lanzamiento se detiene.
