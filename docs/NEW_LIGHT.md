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
en `bin\x64\Sunrise\scripts`, incluido `mission_launchpad\mission_launchpad.lua` y las bibliotecas de
`lib`. El guion de referencia todavía carece de algunas escenas, movimientos y entregas de objetos.
Se conserva el equipo inicial de clase para evitar depender de las entregas pendientes.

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
