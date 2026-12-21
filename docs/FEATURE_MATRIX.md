# Project Solstice — Matriz de funcionalidades

[Archivo de Project Sunrise](reference/project-sunrise/) · 101 páginas de referencia y 55 capturas históricas. La compatibilidad con Solstice se indica en cada sección de esta matriz.

## Publicación de Nightly

El publicador conserva las notas de GitHub entre el cierre de solstice-downloads y el marcador solstice-nightly. Editá ambos idiomas dentro de ese espacio. NightlyNotes.md solo se usa para crear la publicación inicial. Si cambian las notas durante la subida o faltan los delimitadores, la publicación se detiene. Pruebas en tools/install/tests/Test-SolsticeReleasePage.ps1.

## Selección de personaje

Seleccionar clase usa el mismo cálculo de luz y grabados que el selector. La figura se compensa 110 píxeles en el lienzo de 1080p para el cálculo lateral sin mover la cámara. Cada símbolo se dibuja en su posición original detrás de la descripción. Durante el fundido gris, tres muestras de fondo permiten suspender el realce del nombre y la armadura. Ambas vistas calculan el grano, la viñeta y el haz en las mismas coordenadas. En creación se separa el fondo con profundidad y esténcil. En selección se usa el color de la imagen compuesta y una zona de protección sobre el personaje, por lo que puede haber diferencias cerca de las siluetas. En creación, las sombras y la luz comparten el punto de giro durante todo el fotograma. El refuerzo del haz se limita según el margen de brillo de cada canal. En creación se estima la orientación de la superficie a partir de la profundidad para modular las contribuciones difusa y especular del juego. La zona superior recibe además un reflejo sobre la imagen compuesta para los visores oscuros. No se leen identificadores de material. Las poses y el equipo pueden variar.

En `character:signin` se ocultan el logo, el estado y la ayuda inicial de Solstice sin cambiar la configuración guardada. Los avisos de campaña se conservan. La iluminación, los grabados, el fondo y los rombos decorativos usan el búfer SDR de 8 bits. En formatos no compatibles se usa una banda estática inclinada en la misma dirección.

Con `invertSplashScreens` activo se cambia el RGB de las tres texturas originales de clase (697 × 400) antes de la carga gráfica. Se desplaza la máscara alfa 24 columnas a la derecha dentro del margen transparente de cada textura. El juego conserva la composición de personajes y partículas. La prueba local de las tres texturas verificó los 836 400 valores alfa, el relleno y el rechazo de tamaños incorrectos.

El haz animado baja desde la izquierda hacia el centro en un ciclo de 64 segundos. El shader trabaja sobre el color SDR después del renderizado 3D. Aplica una exposición cálida a la izquierda y reduce el brillo a la derecha con una transición gradual. Protege el gris de los emblemas y la zona habitual de las partículas de la mano. La protección puede conservar parte del brillo de una hombrera en la misma zona.

Prueba local con Direct3D 11 WARP sobre tres capturas de 1920 × 1080 a los 0, 6,4 y 64 segundos. Los píxeles de las tarjetas se conservaron. En la zona de la túnica del Hechicero (x de 550 a 649, y de 440 a 619) la media del canal verde pasó de 92 a 59 al inicio del ciclo. El 15 de diciembre de 2026 se probó en el selector a 1920 × 1080 SDR con Cazador, Titán y Hechicero. Se observaron los tres emblemas y las partículas ámbar y azules del Hechicero. La primera prueba a 1080p solo incluía el ajuste de exposición. No se entró en partida. Falta probar otras relaciones de aspecto.

Foco 3D del selector: `characterSelect.keyLightYawDegrees` en `solstice.json` (−76 por defecto, 0 lo desactiva, de −180 a 180) gira el foco cálido y sus sombras alrededor del eje vertical para que coincidan con el haz de arriba a la izquierda. Solo actúa en `character:signin`: al entrar se desvían Map, Unmap y UpdateSubresource del contexto inmediato del juego y al salir se retiran. La detección de los hooks gráficos no cambia, y si el desvío falla queda la luz original. Los búferes se reconocen por su tamaño (224 y 1280 bytes) y por relaciones de estructura, no por valores de una captura: la dirección del foco tiene longitud 1, coincide entre la matriz y la fila de dirección, y está a menos de 20° del foco original. La posición de la cámara se calcula comparando las dos matrices. También actúa en la creación de personaje, que comparte ese estado. Allí el fondo claro se reconoce por las insignias; las tres esquinas vacías solo se usan como respaldo al presentar el fotograma. Oscurece la pared y el suelo como el fondo del selector con la máscara del propio juego. La pared está en el plano lejano (profundidad 0). Para el suelo, en la creación cada dibujo que escribe la profundidad de la escena escribe también el bit 6 del stencil, que ningún pase del juego escribe ni comprueba (se usa una copia del estado de profundidad del juego con ese bit añadido): 0 en el rectángulo del suelo (DrawIndexed de 4 índices en el pase de superficies) y 1 en lo demás. Cada píxel guarda el bit del último dibujo que escribió su profundidad. La profundidad y el stencil se leen con vistas propias sobre la textura que lee el pase de luz del foco, sin copia. Si en un fotograma el suelo no se marcó, no se dibuja el fondo. En la creación se desvían también los cuatro Draw del contexto inmediato: el fondo se dibuja en el fotograma del juego antes del primer sprite o texto que sigue a la escena, y cada pieza de la interfaz recibe su color oscuro en su propio dibujo (ranura 11 de constantes del sombreador de píxeles), así que el cursor y los bordes quedan como los dibuja el juego. Si el juego oculta toda la interfaz en un fotograma (al cambiar de clase), el fondo se dibuja al presentarlo. En cualquier otro caso no se oscurece nada: ya no hay respaldo con la profundidad copiada. Sin la máscara, por ejemplo con el giro en 0, la creación conserva el fondo claro con el haz encima. Con la máscara del stencil, probado de nuevo el 17 de diciembre de 2026 a 1920 × 1080 SDR: las tres clases, 52 capturas en cambios de clase rápidos sin fotogramas blancos, bordes limpios, el orbe del Hechicero igual que antes y la ida y vuelta a Personalizar sin cara morada. La pose del lanzamiento de cuchillo no salió en esta sesión; la máscara ya no depende de la pose. Probado en el juego el 17 de diciembre de 2026 a 1920 × 1080 SDR con las tres clases, cambios de clase rápidos y las dos poses del Cazador (también la del lanzamiento de cuchillo) sin parpadeo: 51 capturas seguidas sin fotogramas blancos. Falta probar otras relaciones de aspecto y la vuelta al selector con personajes. La luz secundaria no cambia. Prueba unitaria con un foco sintético: ambos pases proyectan igual tras el giro, la luz secundaria y otros búferes no cambian y un búfer ya girado no se vuelve a girar.

Prueba del degradado en Select Class a 1920 × 1080 SDR. Al pasar el cursor por Titán, Cazador y Hechicero, el fondo se mantuvo continuo a la altura de las rodillas. El orbe de vacío conservó el núcleo brillante. La mezcla del fondo solo comienza a partir de y = 440 y se completa en y = 640 a esta resolución. Se conservan las sombras propias de la armadura.

En la sala oscura, el pase final añade un reflejo en espacio de pantalla según la pendiente de profundidad, la oclusión y el haz animado. Se atenúa entre las alturas 104 y 211 del lienzo de 1080p. No modifica los mapas de sombras.

Luz de la figura en la creación: el pase de luz ambiente del juego (un Draw de 4 vértices sin búfer de profundidad, a dos texturas R11G11B10 del tamaño de la escena, con un mapa cúbico en la ranura 6 del sombreador de píxeles) ilumina la figura con el entorno de la sala blanca. Se reconoce por esa estructura una vez por fotograma, solo en la creación y solo cuando el suelo ya se marcó en el stencil de ese fotograma. Justo después, se multiplican sus dos salidas en los píxeles de la figura (los demás quedan igual): la difusa por 0,5 y los reflejos por 0,24, más un término cálido con la forma del haz. La sala blanca la pintan dos rectángulos mezclados en el búfer de luz de la escena (DrawIndexed de 4 índices con mezcla ONE / INV_SRC_ALPHA a la textura R11G11B10 del tamaño de la escena con la profundidad enlazada), los primeros efectos tras el pase de luz ambiente. Se dibujan con una copia de su estado de mezcla que escala su luz al 3 % (factor de mezcla); el primer efecto distinto cierra la sala de ese fotograma. La niebla del suelo, el primer DrawIndexedInstanced de 6 índices y al menos 100 instancias en ese búfer después de la sala, no se dibuja. En la sala oscurecida, pared y suelo comparten un degradado continuo que conserva el aporte de luz de color y la cobertura de los bordes. En la creación, los focos que iluminan la figura (la luz principal y los demás focos con sombra que el juego sube en búferes de 1280 bytes) se giran −115° alrededor del eje vertical que pasa por el punto al que apunta la luz principal a la altura de la cámara; las sombras de esos focos (búferes de 224 bytes) se giran solo si su dirección coincide con la de un foco ya visto, para no tocar la cámara. El color de la luz principal (floats 56 a 62 de su búfer de iluminación) se multiplica por 1,16 y el de los demás focos por 0,08. La luz difusa adicional sigue el perfil animado del haz, sin proyectar el polvo sobre la figura. La pendiente de profundidad hacia el haz aproxima la orientación de la superficie. Cuatro muestras detectan oclusores cercanos y ocho muestras de la silueta atenúan la neblina del fondo. Esta aproximación solo cubre la geometría visible. Las sombras 3D del foco siguen a cargo del juego. La luz ambiente varía de 1,95 a 0,32 según la posición en la escena, sin contar píxeles de la silueta por fila. La escena de creación también se reconoce, durante su acercamiento de cámara inicial, por su foco derecho (dirección 0,964, −0,031, −0,263) cuando aparece tras 30 fotogramas sin él, durante 240 fotogramas como máximo o hasta el primer escudo; en ese tramo el fundido del juego (sprites de 1×1 y 128×1 claros) se pinta de negro. Personalizar se reconoce por el mismo foco sin escudos durante un segundo; allí solo se marca la figura y se dibuja el fondo oscuro, sin girar ni escalar luces. Probado en el juego con las tres clases y 60 capturas seguidas cambiando de clase. Así el juego dibuja el orbe del Hechicero, su halo y su bloom sobre una sala oscura. En esos fotogramas el fondo final conserva la sala dibujada y solo añade el haz, el polvo y los grabados. En los demás (sin pase de luz ambiente) se usa el método anterior: separar la cobertura de la silueta, atenuar destellos y franja brillante en píxeles casi grises, y recuperar el brillo del Hechicero como exceso sobre la pared gris más clara alrededor. Probado en el juego el 17 de diciembre de 2026 a 1920 × 1080 SDR con Titán, Cazador y Hechicero (orbe solar, de vacío y arco, con su luz en hombro y brazo), 60 capturas seguidas durante cambios de clase sin ningún fotograma blanco, cambios de clase y la ida y vuelta a Personalizar sin cambios en Personalizar. Con el nivel `client` en `info`, el registro anota `ev=select_key_light stage=ambient` la primera vez. Falta probar otras relaciones de aspecto y HDR.

Prueba en el juego el 15-12-2026 a 1920 × 1080 SDR con Cazador, Titán y Hechicero, comparando −76° con 0°: con el giro la luz entra por la izquierda de la imagen y el lado derecho de los tres personajes queda en sombra, como en las referencias. El usuario lo comprobó en el juego el mismo día. El registro mostró `ev=select_key_light stage=attach`, los pases `depth` y `lighting` y `stage=detach` al salir. Con 0 no se instala ningún desvío. Pendiente: entrar en órbita y volver, otras relaciones de aspecto y un overlay que envuelva esas funciones.

Al detectar la franja turquesa del aviso de salida, el shader conserva el color original del diálogo y oculta los tres rombos. En Direct3D 11 WARP, con el aviso simulado sobre las tres capturas a 1080p, se conservaron todos los píxeles de la banda y de la zona de los rombos. En el juego a 1080p se verificó con el Cazador que el texto de Escape mantiene el brillo y que los rombos desaparecen.

## Canales de actualización

- Stable consulta la última versión estable. Nightly consulta la etiqueta fija `nightly` y usa el número de ejecución de Build como cuarto campo. Cambiar de canal exige el paquete completo.
- El launcher copia la partida y la configuración de campañas en `.solstice/channel-backups` antes del cambio. El instalador completo Nightly guarda otra copia en `.solstice/release-backups/<transacción>/save-backup`. No restaura partidas automáticamente. Cierra el juego antes de actualizar.
- Pruebas locales con datos simulados: Stable 0.2.8.1 → Nightly → Stable, metadatos incompletos, selección por componente, preferencias y SHA-256. Pendiente validar partidas reales tras volver de Nightly.
- Solo la tarea de publicación de main puede escribir. Se verifican los cuatro archivos antes de actualizar el marcador de versión. Una ejecución manual de Build en main permite volver a publicar tras corregir un fallo.

## Campañas · 0.2.9 en desarrollo

| Área | Pruebas locales | Pendiente |
|---|---|---|
| Contenido | Diagnóstico por misión, importación parcial de archivos simulados y conservación de personalizados | Carga de los Lua reales en el cliente |
| Partidas | Esquemas 1 y 2 reconstruidos y reabiertos dos veces. Esquema 3 con apariencia de 36 bytes. Fallos de lectura y guardado | Partidas representativas y comparación visual |
| Nueva Luz y Guerra Roja | Director simulado, selección ambigua, reintento, llegada a la Torre, encargo simulado y Homecoming → Adieu | Creador, Amanda, catálogo, objetivos y HUD reales |
| Distribución | Actualización aislada de 0.2.8.1 a la compilación local de 0.2.9 con mod de prueba | Candidato final y publicación |

## Actualizaciones por componente

| Función | Cobertura |
|---|---|
| Búsqueda en GitHub | Activada al iniciar de forma predeterminada. Preferencia local y búsqueda manual. Consulta del paquete público 0.2.8 verificada |
| Selección de componentes | Pruebas locales de dependencias, versiones, cambio de hash, descarga individual y rechazo de archivos alterados |
| Instalación parcial | Prueba en carpeta desechable con restauración por componente y desinstalación acumulada. Pendiente la primera publicación con los dos paquetes parciales |

## Versiones independientes · En desarrollo

Launcher 1.0.0 y Solstice 0.2.8 con revisión de Git. El paquete de distribución sigue teniendo su propia versión numérica. Ver [procedimiento de compilación](../tools/launcher/README.md#component-versions).

## Revisión de 0.2.8 · 14-12-2026

| Flujo | Evidencia disponible | Validación pendiente |
|---|---|---|
| Nueva Luz → Torre | SQLite temporal y Director simulado | Cliente 86657 y contenido real desde instalación limpia |
| Guerra Roja | 16 solicitudes simuladas. Dos casos reproducidos de pérdida de confirmación en simulación | Amanda, objetivos y 16 finales jugados |
| Distribución y mods | 28 comprobaciones del instalador, incluidos los guiones de campaña, su aviso y el traslado a `Solstice\scripts`, y 5 de dependencias aprobadas | Asistente gráfico, contenido Lua externo y prueba con partidas representativas |

Consultar la [auditoría](AUDIT_0_2_8.md) y el [roadmap de campañas](ROADMAP_0_2_9_0_3_0.md) para conocer el alcance de las pruebas y los criterios de publicación.

## Referencia histórica de integración

- Versión: 0.1.0-dev (11-12-2026). Se actualiza en cada bloque de trabajo.
- Referencias de código: Sunrise = `F:\Compilaciones\sunrise` @ `9ab7b50b` (salvo que se indique `ec2df8bd`);
  Dawn = `F:\Compilaciones\dawn` @ `f58981c` (v1.7.2 + commits posteriores); Rising = `F:\Compilaciones\project-rising`;
  Misiones = `bin\x64\Sunrise\scripts` (SunriseMissions @ `71aa99a`).

## Estados

**IV** implementada y validada · **IP** implementada parcialmente · **EX** experimental · **PNF** presente pero no funcional ·
**NI** no implementada · **INC** incompatible · **?** desconocida.

**Regla de esta versión:** ninguna funcionalidad se ha validado todavía en el juego dentro de Project Solstice, así que
nada se marca **IV**. Lo que se apoya solo en código, README o notas de los autores se marca **IP/EX** con la nota
"no verificado aquí". La columna Solstice es el *plan*, no un estado.

## Matriz

| Subsistema | Dawn | Sunrise | Rising (antecedente) | Solstice (plan) | Evidencia |
|---|---|---|---|---|---|
| Inicialización del cliente | IP — proxy `steam_api64.dll`, `state/runtime/state_runtime.cpp` | IP — proxy `steam_api64.dll`, `core` + servidor embebido | IP — arranque registrado en `sunrise.log` 18-11-2026 | Integrar (base Sunrise) | árboles `src/`, log |
| Gameplay offline | IP | IP — "Load into any Destination (matchmade activities are currently broken)" | IP | Integrar | README Sunrise |
| Actividades (motor) | IP — `state/activity` (442 arch.), motor `coo` (77), `server/runtime/activity` (140) | IP — `client/content/activity` (159), SDK Lua, `activity_sdk.pack` | IP — usa el de Sunrise | Integrar: motor Sunrise + registro común | árboles `src/` |
| Misiones de campaña | IP — 8 guiones (Omega, Beyond Infinity, Gateway, Deadly Trial, Deep Storage, Pact, Hijacked, New Light) + Adieu/Homecoming/One AU nativos | IP — 47 actividades en SunriseMissions, incluidas las de Dawn portadas con huecos | IP — reutiliza SunriseMissions | Integrar; clasificar cada misión (cargada/parcial/jugable) | `Dawn/scripts/*.lua`, `DAWN_MISSION_GAPS.md` |
| Campañas (encadenado) | ? | IP — `mission_*` Red War/Shadowkeep, `RED_WAR.md` | ? | IP — Guerra Roja, 16 lanzamientos desde órbita. Prueba simulada, jugabilidad pendiente | [Prueba y límites](RED_WAR.md) |
| Strikes | IP — `strike_pact.lua`, `strike_bond.lua` | IP — `strike_pact`, `strike_bond` (huecos listados) | IP | Integrar | `DAWN_MISSION_GAPS.md` |
| Raids | NI | EX — `raid_gluttony_0` | ? | Investigar | `scripts/raid_gluttony_0` |
| Patrullas | IP — `*_freeroam.json` | IP — `*_freeroam` (EDZ, Luna, Mercurio, Nessus, Tangled Shore, Dreaming City…) | IP | Integrar | carpetas de scripts |
| Personajes | IP — `state/account`, editor | IP — `state/account` (25) | IP | IP — creador nativo, apariencia y Homecoming automático. Tres clases probadas en SQLite. Titán verificado en el cliente hasta la entrada en la misión | [Nueva Luz](NEW_LIGHT.md) |
| Inventario | IP — Loadout Studio | IP — `state/investment` | IP — Loadout Studio sobre `investment::store` | Unificar (almacén Sunrise) | `PROJECT-RISING.md` Fase 3 |
| Equipamiento | IP — `core/ui/modules/loadout` (27) | IP — `state/equipment`, `middleware/datagen/family4/loadout` | IP — probado: un arma de mod se da y aparece en el inventario | Unificar | `PROJECT-RISING.md` |
| Subclases | IP — selección de subclase y sintonía en Loadout | IP | IP | Unificar | README Dawn |
| Habilidades | IP — habilidades por subclase en editor | IP — nativas del cliente | IP — `kAbilityFields` | Extender (framework propio, post-MVP) | `PROJECT-RISING.md` |
| IA de enemigos | IP — nativa del cliente, controlada por pasos de misión | IP — nativa; escuadrones del SDK | ? | Integrar (sin reimplementar la IA) | `DAWN_MISSION_GAPS.md` |
| Loot | IP — `forest_candy_drops`, tablas de recompensa autoradas | IP — `state/rewards` | ? | Integrar | `client/hooks/bootflow/forest_candy_drops.h` |
| NPC / vendedores | IP — `state/vendors` (11), `vendor_*.txt` | IP — `client/content/vendors`, `web_service_vendor_actions.cpp` | ? | Integrar (comparar implementaciones) | árboles `src/` |
| Eventos estacionales | IP — `event_presets/*.txt` (Dawning, FotL, Iron Banner, Solstice…) | ? | ? | Integrar como módulo de Dawn | `payload/Dawn/event_presets` |
| Guardado persistente | IP — `player-state.db` (SQLite WAL) | IP — `investment.sqlite3` (SQLite v3) | IP — usa Sunrise + copias en `editor-backups` | Integrar (Sunrise) + migrador desde `player-state.db` | §6 C1 del informe |
| Cooperativo | NI (sin `state/coop`) | EX — `state/coop`, `middleware/gameplay/peer`, solo LAN, ECDH (solo en `master` posterior a `ec2df8bd`) | NI (base `ec2df8bd`) | Integrar desde Sunrise `master` | commits `e4b20e8d`, `235bdfcf`, `343be965` |
| Scripting | IP — Lua con grafos de pasos y capacidades nativas | IP — Lua 5.4.8, API de misiones, declaraciones generadas | IP | Unificar sobre la API de Sunrise | `vendor/lua`, SDK |
| Paquetes personalizados / mods | NI (README avisa de conflictos) | IP — `state/mods` (27), `mod.json` v3, Sunrise Studio | IP — admite paquetes 0x0C00–0x0FFF | Integrar; IP — mods de Sundial independientes combinados (índice ordenado y contadores, `sortedIndexMerge`), probado en el juego con 3 mods | `state/mods/manifest/mod_manifest_parser.cpp`, `table_merge/` |
| Localización | IP — `steam.language`, copias "antes-idioma" | IP — `steam.language` | ? | Unificar; es-419/es-ES/en según paquetes instalados (hoy: depot 1085668, español de España) | `settings.json` |
| Launcher | NI — instalador PowerShell transaccional | NI — instalación manual | IP — `Install-Rising.ps1` (instalar, actualizar, restaurar, desinstalar) | IP — `Install-Solstice.ps1` probado sobre copia desechable (12/12); instalador y launcher en español e inglés, Ajustes con idiomas independientes y aviso de mods, launcher con gestión de sesión desde el cliente de Steam, foto de Steam o inicial, desplazamiento suave de partículas y pulso local al hacer clic, navegación superior y búsqueda de mods probadas en simulación, aviso configurable y protección de dependencias al quitar mods | `tools/install` |
| Herramientas de depuración | IP — sondas y trazas (58 arch. `probe/trace`), diagnósticos de misión | IP — overlay ImGui (Insert), logging por niveles, `studio_attach` | IP | Integrar | árboles `src/` |
| Cámara en tercera persona | IP — `client/camera`, `client/hooks/camera` | NI | IP — probado en un mapa de mod | Integrar desde Rising | `PROJECT-RISING.md` Fase 1 |
| Movimiento (teleport, noclip, vuelo) | IP — sin requerir trampas | IP — noclip/vuelo exigen `client.cheats` | IP — criterio de Dawn | Integrar con *feature flag* | `PROJECT-RISING.md` |
| HUD | IP — `core/ui/hud` (10) | IP — `core/ui/hud` (16), más capas | IP | Integrar (Sunrise) | árboles `src/` |
| Pantalla de título / splash | IP — v1.7.3 | NI | IP — 0.2.3 sin probar en juego | IP — logo y paleta de Solstice (`tools/branding/`), sin probar en juego | `PROJECT-RISING.md` |
| Instalación transaccional | IP — `.dawn/release-backups`, diario, SHA-256 | NI | IP | Integrar | `Install-Dawn.ps1` |
| Pruebas automáticas | IP — pruebas del instalador | NI — `tests/` retirado en `958eed0a` | ? | IP — 72 comprobaciones unitarias del núcleo, en CI | `tests/unit`, `docs/TESTING.md` |
| Solstice Core (registro de módulos) | — | — | — | IP — implementado y probado con pruebas unitarias; sin prueba en el juego | `src/solstice/core` |
| Configuración `solstice.json` | — | — | — | IP — esquema 1, recuperación, flags; sin prueba en el juego | `src/solstice/config` |
| Comprobación del cliente | — | Dispersa (`kClientBuild`…) | — | IP — central, por cabecera PE; sin prueba en el juego | `src/solstice/compatibility` |

## Pruebas de referencia pendientes (antes de integrar)

Ninguna se ha ejecutado aún. Para cada fila con IP se definirá en `docs/TESTING.md` un smoke test manual reproducible
(pasos, resultado esperado, log esperado) contra la DLL de referencia correspondiente de `.runtime-backups`.
