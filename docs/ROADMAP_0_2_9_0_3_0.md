# Roadmap técnico | Project Solstice 0.2.9 y 0.3.0

Propuesta del 14 de diciembre de 2026 · [Auditoría de partida](AUDIT_0_2_8.md) · [Nueva Luz](NEW_LIGHT.md) · [Guerra Roja](RED_WAR.md)

**0.2.9** debe permitir crear un personaje, completar Nueva Luz y llegar a la Torre sin abrir Activity Hub. Un veterano debe conservar su partida y poder aceptar la Guerra Roja sin repetir la introducción.

**0.3.0** debe permitir aceptar el encargo de Amanda, jugar las 16 misiones por orden desde órbita y retomar la siguiente al volver a entrar. El jugador conserva el control para cancelar o explorar. El alcance es la continuidad de la campaña. Diario nativo, paridad de cinemáticas, cooperativo y nuevas expansiones quedan para hitos separados, salvo que un elemento sea indispensable para avanzar.

## Avance local del primer bloque de 0.2.9

- 29-02. Launcher 1.0.1 verifica seis archivos individuales e importa los ausentes. Falta probar la revisión externa con el cliente.
- 29-03 a 29-05. Las regresiones de confirmación de la PR #5 siguen pasando. Se añadieron lecturas fallidas, escrituras sin filas afectadas y pruebas sintéticas de partidas anteriores. Siguen pendientes la recuperación tras cierre forzado y las partidas representativas.
- 29-06. El Director evita elegir la primera coincidencia cuando hay varias rutas posibles. La comprobación final requiere el catálogo de 86657. El HUD ofrece reintento ante fallos recuperables.
- 29-07. La secuencia hasta Adieu pasó en simulación. No se acreditan misiones jugadas. El siguiente ensayo debe verificar el primer inicio con una cuenta nueva y con una ranura adicional, la entrega real del encargo de Amanda y la transición Homecoming → Adieu.

## Orden de trabajo

1. Alinear el punto de partida con el contenido de la PR #4 y comprobar el commit de la DLL. Preparar perfiles desechables y una instalación limpia antes de tocar la persistencia.
2. En paralelo, verificar el contenido y convertir las dos reproducciones de A2 en pruebas de regresión independientes. Probar Adieu temprano porque puede bloquear la ruta completa.
3. Cerrar la transición Nueva Luz → Torre → Amanda. Probar Homecoming → Adieu como ensayo de integración de 0.2.9. Mantener la ruta larga experimental.
4. Validar por tramos la Guerra Roja y repetir la ruta completa con el paquete candidato. No fijar una fecha de 0.3.0 hasta conocer los bloqueos del contenido externo.

Las áreas indican responsables técnicos propuestos. Cada fila puede entregarse como una PR pequeña con descripción y pruebas en español e inglés.

## 0.2.9 | Nueva Luz y protección del progreso

| ID y área | Dependencia | Cambio y criterio de aceptación |
|---|---|---|
| 29-01 · Integración, P1 | A7 | Pasar la DLL de forma explícita desde la compilación hasta el instalador. Registrar commit y SHA-256 de cada binario. Hacer fallar la construcción si falta la DLL prevista. Ejecutar núcleo, mods e instalación sobre el ZIP candidato |
| 29-02 · Contenido y launcher, P0 | A1 | Fijar una revisión probada de SunriseMissions por cliente. Inventariar archivos, bibliotecas, hashes y procedencia. Comprobar permisos de distribución antes de empaquetar. Si hace falta contenido externo, ofrecer selección local y verificación en ES/EN. Informar qué falta antes de crear el personaje. No sustituir guiones personalizados silenciosamente |
| 29-03 · Runtime y pruebas, P0 | A2 | Conservar finales independientes por sesión, revisión e intento. Resolver cada final contra el personaje y encargo originales. Separar salida provisional, abandono confirmado y final válido. Probar aviso tardío, sobrescrito, duplicado, intento antiguo y cambio de personaje. Avanzar una sola vez |
| 29-04 · Persistencia, P0 | 29-03, A3 | Distinguir consulta fallida de etapa ausente. Mantener pendiente el final hasta confirmar escritura. Hacer idempotente el avance mediante etapa esperada. Reintentar con espera limitada y mostrar recuperación si persiste el fallo. Probar SQLite ocupado, INI sin escritura y error al guardar la llegada a la Torre |
| 29-05 · Cuenta y datos, P1 | A4 | Preparar copias sintéticas vacías y con esquemas 1, 2 y 3. Comparar identificadores, apariencia, ranuras, inventario y desbloqueos tras dos aperturas. Simular fallo de migración. Crear y borrar un personaje sin transferir su introducción al siguiente |
| 29-06 · Director y HUD, P1 | 29-02 a 29-05 | Contrastar `mission_launchpad` y `city_tower_social_d2` con catálogo independiente de 86657. Rechazar filas ambiguas. Reintentar ocupación transitoria sin anular Esc ni interrumpir una actividad manual. Mostrar fallo y reintento sin Activity Hub |
| 29-07 · QA de campaña, P1 | 29-01, 29-06 | Jugar con cuenta nueva y con ranura adicional. Comprobar el aspecto en pantalla, objetivos, confirmación y llegada. Verificar el encargo real de Amanda y la primera transición de Guerra Roja. Registrar cualquier bloqueo de Adieu para 30-02 |

### Pruebas obligatorias de 0.2.9

| Situación | Resultado exigido |
|---|---|
| Instalación sin Lua, falta de `lib`, contenido incompatible o incompleto | Diagnóstico específico, conservar partida y permitir corregirlo. No bloquear Nueva Luz por un guion posterior ajeno a esa misión |
| Personaje nuevo con contenido válido | Una solicitud automática de Nueva Luz. Sin menús auxiliares ni elección manual de misión |
| Cierre antes del final, tras guardar el final y después de llegar a la Torre | Reanudar respectivamente Nueva Luz, viaje a la Torre y juego libre. No volver a crear ni alterar el personaje |
| Cierre entre recepción del final y su escritura definitiva | Recuperar desde registro duradero o reconciliar con el estado confirmado. Nunca declarar guardado si el resultado solo existe en memoria |
| Cuenta veterana, dos personajes y cambio de usuario | Sin introducción retroactiva ni transferencia de progreso, objetos o apariencia |
| Director ocupado, rechazo, tiempo agotado, cancelación | Recuperación explícita, cero lanzamientos dobles y cero avances sin confirmación |

**Salida de 0.2.9.** Todas las filas anteriores aprobadas, dos recorridos jugados de Nueva Luz con el candidato instalado, cero pérdidas de partida y cero P0 abiertos. Si solo se verifica la parte automática, mantener la etiqueta experimental. La disponibilidad de la ruta completa se decide en 0.3.0.

## 0.3.0 | Guerra Roja de principio a fin

| ID y área | Dependencia | Entrega verificable |
|---|---|---|
| 30-01 · Cuenta y vendedores | 29-07 | Confirmar entrega de `0x37DD26F0` por Amanda, instancia válida y cantidad positiva. Probar duplicado, abandono y nueva aceptación. Definir si una instancia nueva reinicia o recupera la ruta antes de migrar datos |
| 30-02 · Contenido y QA | 29-02, 29-07 | Contrastar cada fila con un catálogo obtenido de forma independiente, comprobar disponibilidad de guiones y registrar el primer objetivo bloqueado. Priorizar Adieu. Un bloqueo externo se documenta por revisión sin simular finales |
| 30-03 · Persistencia | 29-04, 30-01 | Unificar el progreso en SQLite por cuenta, personaje, campaña e instancia. Importar el INI una vez por clave, conservar el original y versionar la ruta. Probar 0, 1, 15, 16, valores inválidos y segunda importación. Mantener 16 como final y apartar valores inválidos sin reiniciar el progreso |
| 30-04 · Director y HUD | 30-01, 30-03 | Mostrar misión y posición, conservar los cuatro segundos y Esc. Permitir reanudar desde órbita tras cancelar sin viajar a otro destino. Revalidar selección al solicitar y al llegar. Tras Chosen, no ofrecer Homecoming de nuevo para la misma instancia |
| 30-05 · QA y publicación | 30-02, 30-04 | Completar los cuatro tramos y una pasada continua con el mismo candidato. En una segunda pasada interrumpida, cerrar y reabrir entre tramos y cambiar de personaje. Probar actualización desde 0.2.9 y restauración |

### Registro de verificación de la Guerra Roja

Valores esperados de [kRoute](../Sunrise/src/solstice/red_war.h#L18). Son la especificación del controlador. La comparación independiente y las pruebas jugadas están pendientes en todas las filas. Tramos de cuatro para acotar regresiones.

| Paso | Misión | Paquete | Hash esperado | Tras confirmar y volver a órbita | Jugada |
|---|---|---|---|---|---|
| 1 | Homecoming | `mission_towerfall` | `0x62D85FB3` | Adieu | Pendiente |
| 2 | Adieu | `mission_journey` | `0xB913ED3F` | Spark | Pendiente |
| 3 | Spark | `mission_rise` | `0xC83D621A` | Combustion | Pendiente |
| 4 | Combustion | `mission_deadzone` | `0x7A5372B5` | Hope | Pendiente |
| 5 | Hope | `mission_vacancy` | `0xC306CC98` | Riptide | Pendiente |
| 6 | Riptide | `mission_lights` | `0xBB9E35A6` | Utopia | Pendiente |
| 7 | Utopia | `mission_reclamation` | `0x988F1948` | Looped | Pendiente |
| 8 | Looped | `mission_prospect` | `0x58DC8B41` | Six | Pendiente |
| 9 | Six | `mission_calculon` | `0x9D857512` | Sacrilege | Pendiente |
| 10 | Sacrilege | `mission_leech` | `0x7DFCAFFC` | Fury | Pendiente |
| 11 | Fury | `mission_heist` | `0x88F32E08` | Payback | Pendiente |
| 12 | Payback | `mission_thunder` | `0xAE72EF09` | Unbroken | Pendiente |
| 13 | Unbroken | `mission_revenge` | `0x37F09185` | Larceny | Pendiente |
| 14 | Larceny | `mission_voyage` | `0x4A1CA2E6` | 1AU | Pendiente |
| 15 | 1AU | `mission_ember` | `0x38F926B2` | Chosen | Pendiente |
| 16 | Chosen | `mission_reunion` | `0x20FE51B3` | Fin, sin relanzamiento | Pendiente |

Para cerrar una fila, adjuntar versión del cliente, commit, revisión de guiones, perfil de prueba anónimo, objetivo final, llegada, confirmación y paso persistido tras reinicio. Registrar por separado escenas ausentes o recompensas pendientes. Una solicitud aceptada por el Director solo demuestra el lanzamiento.

**Salida de 0.3.0.** 16 de 16 misiones completadas, 15 transiciones verificadas, un final estable y ningún uso obligatorio de Activity Hub. Cero saltos, repeticiones involuntarias, duplicados de recompensa o contaminación entre personajes. Si un guion bloquea el recorrido, informar el último paso jugable y mantener la campaña experimental.

## Operación, reversión y publicación

- Registrar localmente por intento la campaña, paso, resultado, duración y error de escritura. Usar un identificador temporal sin nombres, Steam ID, rutas personales ni contenido del inventario. Medir por separado solicitudes, llegadas, finales y escrituras.
- Antes de actualizar, cerrar el cliente y copiar de forma coherente la base SQLite con sus archivos auxiliares, `campaigns.ini`, configuración, scripts y mods del perfil de prueba. Verificar que la copia abre y registrar versiones. No hacer las pruebas sobre la única partida de un jugador.
- Preparar interruptores separados para lanzamiento automático de Nueva Luz y Guerra Roja. Desactivar solo el flujo afectado ante una regresión. Conservar el estado pendiente y el acceso manual.
- Ensayar reversión con una copia. Si cambia el esquema, conservar una copia adicional del estado nuevo antes de recuperar binarios y datos compatibles. Restaurar la versión previa puede perder avances posteriores. No sobrescribir partidas automáticamente.
- Publicar notas y PR en inglés y español con versión de contenido admitida, requisitos de instalación limpia, cambios de guardado, limitaciones y resultados jugados. Adjuntar manifiesto y sumas del candidato probado.
