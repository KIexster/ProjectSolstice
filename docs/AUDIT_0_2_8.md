# Project Solstice | Auditoría técnica de 0.2.8

14 de diciembre de 2026 · [Plan para 0.2.9 y 0.3.0](ROADMAP_0_2_9_0_3_0.md)

**Decisión recomendada.** Mantener las campañas como experimentales. El controlador puede pedir las actividades en orden, pero una instalación limpia necesita contenido adicional y el progreso puede perder una confirmación. Antes de ampliar la ruta conviene demostrar el recorrido desde el creador hasta la Torre y la primera transición de la Guerra Roja sin Activity Hub.

## Alcance y procedencia

Base de análisis [852d0be](https://github.com/KIexster/ProjectSolstice/commit/852d0be6c800d95cdf21b26ab51984387b58d584), correspondiente a v0.2.8. Al revisar, [PR #4](https://github.com/KIexster/ProjectSolstice/pull/4) seguía abierta contra `main` en `05d00b1` y el trabajo Release x64 estaba pendiente. El árbol `Sunrise` coincide entre ambos, pero partir de ese main omitiría cambios del launcher. La DLL del paquete local coincide con la de 0.2.7 (`88F2CDD664E6E51653583A4B51FDC7BF592C1EE8AA41FA927941844FEA551FD6`).

Se inventariaron 2.000 archivos de Sunrise/src, 31 del launcher, 9 de instalación y 4 de marca. Revisión por subsistemas con lectura detallada del camino de campaña y pruebas aisladas en Windows x64. No se revisó cada línea de terceros ni se ejecutaron el juego, Steam, guiones reales o el asistente gráfico. No se modificaron partidas. El resultado no certifica rendimiento, compatibilidad gráfica ni jugabilidad del cliente 86657.

## Evidencia reproducible

| Superficie | Método y resultado | Límite |
|---|---|---|
| Núcleo | [run-unit-tests.ps1](../scripts/run-unit-tests.ps1) con `-OutputDirectory` externo. 73 comprobaciones, 0 fallos | Registro, configuración, identidad y utilidades. Las campañas tienen pruebas adicionales |
| Nueva Luz | [Prueba compartida](../tests/unit/red_war_tests.cpp) aprobada. SQLite temporal, creación, actualización desde esquema 3, apariencia, reversión, reanudación, Torre y borrado | Falta comparar partidas de esquemas 1 y 2 y apariencia renderizada |
| Guerra Roja | 16 solicitudes simuladas, cancelación, identidad de sesión, persistencia y aislamiento aprobados | [El catálogo se genera desde la propia ruta](../tests/unit/red_war_tests.cpp#L209). Los Lua contienen solo un comentario. Inyectar el final omite la confirmación real del servidor |
| Mods | [mod_dependencies_test.cpp](../tools/launcher/tests/mod_dependencies_test.cpp) compilado con el gestor del tag. 5 de 5 comprobaciones aprobadas | Sin probar los paquetes externos de `mods_test.cpp`, conflictos en partida ni interfaz |
| Distribución | SHA-256 local correcto para el EXE respecto de su archivo de suma y los 9 archivos del manifiesto respecto del contenido | Comprueba consistencia local, no procedencia independiente |
| Instalación | 14 de 14 verificaciones del [ensayo de instalación](../tools/install/tests/Test-SolsticeInstaller.ps1) en copia desechable. Simulación, instalación, recibo, conservación de ajustes, restauración, actualización, desinstalación y rechazo de DLL alterada | Se adaptó una copia para usar directamente el ZIP 0.2.8 en lugar de reconstruir 0.0.1 y conservar el directorio. Archivo anterior simulado con SolsticeCheck.exe. Se probó el instalador PowerShell |

## Hallazgos ordenados por impacto

### P0 · A1 · Dependencia externa invisible en una instalación limpia

El [empaquetador](../tools/install/New-SolsticeRelease.ps1#L48) y el manifiesto incluyen la DLL, dos ejecutables y seis archivos de licencias. No hay Lua en el ZIP de instalación verificado ni en los archivos versionados. El instalador conserva los scripts existentes. Una actualización con contenido previo puede parecer funcional aunque una instalación limpia no lo sea.

[Nueva Luz](NEW_LIGHT.md) y [Guerra Roja](RED_WAR.md) requieren SunriseMissions y `lib`. [has_script](../Sunrise/src/client/activity/red_war.cpp#L111) solo comprueba el archivo principal. Si falta, el controlador registra `missing_script` y sale. Un archivo vacío o una biblioteca ausente pueden superar esa comprobación. La documentación cita `f360baf` y la matriz histórica `71aa99a`. Falta fijar y validar una referencia única.

### P0 · A2 · Dos formas reproducidas de perder un final

El [productor](../Sunrise/src/state/activity/mission/activity_mission_intents.cpp#L343) publica tras confirmar el cambio de estado. [El consumidor](../Sunrise/src/client/activity/red_war.cpp#L85) lee un solo valor global. [Al volver a órbita](../Sunrise/src/client/activity/red_war.cpp#L175) descarta la sesión pendiente para evitar un relanzamiento tras abandono. La identidad de sesión protege contra otro final, pero no garantiza su entrega.

Se compiló una copia de la prueba de campaña fuera del repositorio con los mismos objetos de producción. Para repetirla, en un directorio vacío, conservar el inicio de `main` hasta `item.quantity = 1;` inclusive y sustituir el resto de la función por este cuerpo y su llave de cierre. Usar aserciones activas y pasar la carpeta de recursos de SQLite como en el script de pruebas.

```cpp
    orbit(0);
    arrive(77);
    orbit(-1);
    campaign::completed.store({123,77});
    client::poll(false,false,0);
    orbit(0);

    arrive(78);
    campaign::completed.store({123,78});
    campaign::completed.store({999,79});
    client::poll(false,false,0);
    orbit(-1);
    orbit(0);
    return 0;
}
```

Ambas aserciones finales `orbit(0)` pasaron. El primer final llegó después de procesar la vuelta a órbita. El segundo quedó reemplazado antes de la lectura. Se volvió a pedir Homecoming en lugar de Adieu. Son secuencias forzadas del controlador. Su frecuencia y posibilidad de ocurrencia en el cliente real quedan por medir. Para regresión, separar los casos con estado inicial limpio y exigir índice 1 exactamente una vez si el final corresponde al intento válido. Un abandono confirmado debe seguir en 0.

### P0 · A3 · El progreso puede quedar sin guardar

Riesgo por inspección. [check_completion](../Sunrise/src/client/activity/red_war.cpp#L85) limpia el seguimiento antes de comprobar que avanzó Nueva Luz. En Guerra Roja, si falla la escritura del INI, anula la sesión. Se registra `save_failed` sin reintentar esa confirmación. Además, [intro_stage](../Sunrise/src/state/investment/investment_database.cpp#L241) devuelve el mismo valor ante consulta fallida y ausencia de etapa. Un error puede ocultar la introducción y permitir evaluar otra campaña. Inyectar fallos antes de considerar resuelto A2.

### P1 · A4 · Compatibilidad y recuperación de partidas

[Crear y borrar](../Sunrise/src/state/runtime/state_account_roster_runtime.cpp#L217) enlaza la introducción con la transacción de personaje. Es una protección que conviene conservar. [Las migraciones](../Sunrise/src/state/investment/investment_database.cpp#L117) contemplan varias versiones. Guerra Roja usa [campaigns.ini](../Sunrise/src/client/activity/red_war.cpp#L72) por cuenta, personaje e instancia del encargo. Si solo se recupera SQLite, la ruta puede divergir. Una clave ausente empieza en 0 y un índice fuera de ruta detiene el lanzamiento igual que el final. Probar restauración conjunta, índices inválidos, borrado y nueva aceptación del encargo.

### P1 · A5 · Faltan pruebas independientes de la ruta

Nueva Luz toma la primera entrada del paquete que no sea película. Guerra Roja compara hash y paquete. El [Director](../Sunrise/src/client/activity/mission_launch.cpp#L293) valida la sesión de llegada, pero llegar no equivale a completar objetivos. El [mapeo del vendedor](../Sunrise/src/server/web_service/web_service_vendor_actions.cpp#L150) incluye el encargo `0x37DD26F0`. Falta observar su entrega con instancia y cantidad válidas. Los documentos describen escenas y entregas pendientes en Nueva Luz y teletransportes pendientes en Adieu. Son advertencias documentales, no defectos verificados en la versión local del contenido.

### P1 · A6 · Reintentos y comunicación con el jugador

[El controlador](../Sunrise/src/client/activity/red_war.cpp#L132) espera un segundo y concede cuatro segundos para cancelar Guerra Roja. Ocupado y Esc suprimen el intento durante esa órbita. Solo algunos estados transitorios tienen reintentos. Tras abandonar puede hacer falta cambiar de destino o volver a entrar. Distinguir cancelación intencional, destino ocupado, falta de contenido y fallo de guardado con mensajes ES/EN y una acción de recuperación segura.

### P1 · A7 · Reproducibilidad de la publicación

[Setup](../tools/install/New-SolsticeSetup.ps1#L34) no propaga `DllPath` al [empaquetador](../tools/install/New-SolsticeRelease.ps1#L15), que usa una ruta fija. Una DLL anterior puede superar los controles de versión y marca aunque el manifiesto cite el commit actual. La igualdad en 0.2.8 es coherente con Sunrise sin cambios. El riesgo aparece al cambiar el runtime. [CI](../.github/workflows/build.yml) compila Sunrise y ejecuta pruebas unitarias, sin cubrir todo el proceso del launcher, instalación y contenido.

## Resto del proyecto y riesgo residual

| Área | Estado de la evidencia | Siguiente control |
|---|---|---|
| Inicio, Steam, identidad, configuración y módulos | Pruebas del núcleo parciales. Una cuenta simulada no verifica selección tras cambiar de usuario | Cambiar de cuenta con una campaña pendiente y comprobar aislamiento y ruta de guardado |
| Cliente, servidor, middleware, HUD y Director | Flujo leído hasta la solicitud y la señal de fin. Conexión completa pendiente | Correlacionar solicitud, llegada, final y escritura por intento. Medir tiempo de carga y bloqueos |
| Personajes, inventario, vendedores, habilidades y recompensas | Se probó persistencia parcial. Faltan adquisición, consumo y recompensas reales | Comparar antes y después de reiniciar y comprobar que no se duplican entregas |
| Launcher, idioma, expansiones y mods | Dependencias e instalación comprobadas parcialmente | Verificar ES/EN, cambio de cuenta, arranque sin mods y con mods, y aviso al quitar contenido |
| IA, exploración, asaltos, incursiones, eventos, cooperativo y depuración | La [matriz histórica](FEATURE_MATRIX.md) mezcla proyectos de origen y objetivos. No permite certificar estas funciones en Solstice | Mantener fuera de los criterios de campaña salvo regresión directa. Probar una actividad libre como control |
| Documentación y soporte | Cabeceras 0.1.0-dev y revisiones de contenido distintas | Asociar cada resultado a tag, cliente, contenido y evidencia fechada. Separar implementado, simulado y jugado |

La prioridad P0 bloquea la recomendación de activar el recorrido por defecto. P1 exige cierre antes del hito que dependa de ella. Ningún resultado simulado cuenta como misión jugada.
