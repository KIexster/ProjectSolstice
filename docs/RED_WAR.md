# Guerra Roja desde órbita

Estado experimental. El encadenado tiene pruebas con un catálogo simulado. Queda pendiente probar cada misión
con el cliente 86657 y los guiones instalados.

## Alcance de la 0.2.9

La pestaña [Campañas](NEW_LIGHT.md#comprobación-previa-en-launcher-101) comprueba Homecoming y Adieu. Para el resto de la ruta se requieren los guiones adicionales correspondientes. La prueba automatizada usa una instancia simulada del encargo. Queda pendiente comprobar la entrega de Amanda y completar los objetivos en el cliente 86657. Los avisos recuperables permiten reintentar desde órbita con Ctrl+Mayús+R.

## Recorrido previsto

1. En la Torre, aceptar el encargo de la Guerra Roja de Amanda Holliday con el personaje que se va a usar.
2. Volver a órbita. Tras un segundo aparece una cuenta atrás de cuatro segundos. Esc cancela ese lanzamiento.
3. El Director inicia Homecoming. Al completar la misión y regresar a órbita se ofrece Adieu y así sucesivamente
   hasta Chosen. Si la misión no devuelve al jugador a órbita, volver desde el Director.
4. Si se abandona una misión, el primer regreso a órbita queda libre. Para reintentar, visitar otro destino
   y volver a órbita o volver a entrar con el mismo personaje.

La secuencia requiere los guiones de [SunriseMissions](https://github.com/stanuwu/SunriseMissions/tree/f360baf)
en `bin\x64\Solstice\scripts`, incluida la carpeta `lib`. La ruta usa los 16 identificadores de su
[mapa de campaña](https://github.com/stanuwu/SunriseMissions/blob/f360baf/RED_WAR.md).
El proyecto de origen describe esos guiones como borradores. Por ejemplo, Adieu documenta teletransportes
pendientes. Si un guion se atasca, la secuencia espera la confirmación real y conserva la misión pendiente.

## Qué se guarda

`bin\x64\Sunrise\campaigns.ini` contiene en `[RedWar]` el número de misiones completadas, de 0 a 16,
por cuenta, personaje e instancia del encargo. Se escribe cuando el servidor confirma el estado final de
la sesión lanzada. Una visita al mapa, una muerte o una salida anticipada no cuentan como victoria.
Al quitar el encargo se deja de ofrecer el lanzamiento. Una instancia nueva tiene su propio progreso.
Esta primera integración no modifica el diario nativo, los marcadores del mapa, las recompensas ni las cinemáticas.

## Verificación

Ejecutar `scripts/run-unit-tests.ps1`. La prueba de campaña usa el controlador real, guarda en un directorio
de prueba y simula la cuenta, el catálogo, los archivos Lua y el envío de cada actividad al Director.
Comprueba el orden de los lanzamientos, la identidad de la sesión, la cancelación, el aislamiento entre
personajes y que la campaña se detenga después de Chosen.

En una instalación de prueba, comprobar la adquisición con Amanda, la cancelación con Esc, el abandono antes
del final y la reanudación tras reiniciar el cliente. Verificar en cada misión el último objetivo, la señal
`ev=red_war completed` y la siguiente entrada en órbita. Buscar `missing_script`, `missing_activity` o
`save_failed` junto a `ev=red_war` si la secuencia se detiene. El resultado del Director aparece en
`ev=mission_launch`.
