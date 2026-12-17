# Changelog

## Sin publicar

- El runtime se actualiza a Sunrise `f5a4c676` (304 commits sobre `ec2df8bd`): escenas que llevan su primera señal desde el arranque, combatientes ligados a escenas que se rearman, controles de objetos y actores para los guiones de misión, eventos públicos, cuentas de otros jugadores y muchas correcciones de inventario y recompensas. Se conservan la creación de personaje con introducción, el personaje provisional del banner, el nombre UTF-8 de Steam, el merge de mods con índices ordenados y contadores, y la ruta `Solstice\scripts`. Sin probar todavía en el juego.
- Los guiones de misión pasan de `bin\x64\Sunrise\scripts` a `bin\x64\Solstice\scripts`. El instalador mueve la carpeta entera, incluido un clon de git y los guiones personalizados. Nunca mezcla carpetas, y restaurar o desinstalar esa instalación la devuelve a su sitio. El runtime y el launcher leen la carpeta antigua mientras la nueva no exista, así que una actualización solo del launcher o una migración fallida siguen funcionando. Prueba: `red_war_tests.cpp`, `campaign_content_test.cpp` y `Test-SolsticeInstaller.ps1` (28 comprobaciones).
- El paquete completo incluye los 145 guiones Lua de SunriseMissions en la revisión `f360baf`, la misma que comprueba el launcher, con licencia GPL-3.0 por permiso de su autor (ADR-008). El instalador solo añade los que faltan en `bin\x64\Sunrise\scripts`: no sustituye guiones existentes, y restaurar o desinstalar los conserva. Así, una instalación limpia ya puede arrancar Nueva Luz. El empaquetado falla si la revisión no coincide con los hashes del launcher. Si al terminar falta o está vacío alguno de los seis guiones necesarios, el instalador lo avisa en inglés y en español y remite a Campañas → Importar. Prueba: `Test-SolsticeInstaller.ps1` (25 comprobaciones) y `Test-ComponentUpdates.ps1`.
- El juego muestra el nombre de la cuenta de Steam verificada en el launcher en lugar de «Player». Al pulsar Jugar, el launcher escribe el nombre en `steam.user.persona_name` de `settings.json`. En Ajustes → Nombre en el juego se puede elegir un nombre personalizado. El launcher quita caracteres de control e invisibles, une espacios repetidos y limita el nombre a 32 caracteres. Solstice acepta nombres con acentos y en cualquier alfabeto mediante la nueva clave `persona_name_utf8`. Las versiones anteriores la ignoran y usan una versión ASCII. Esta versión del juego no tiene código `#1234`. Prueba: `player_name_test.cpp` (26 comprobaciones) y `test_persona_name` en `solstice_core_tests.cpp`.
- El README enlaza la descarga del instalador en la última versión, indica el estado de Stable y Nightly, resume las funciones actuales y agrupa la compilación y la instalación manual en una sección para desarrolladores.
- Las páginas de Releases empiezan con una tabla de descargas en inglés y español que señala el instalador Setup.exe como la descarga recomendada y explica el ZIP, el `.sha256` y los paquetes de actualización. En la lista de archivos, cada paquete muestra una etiqueta corta. Los nombres de archivo no cambian porque el launcher lee de ellos la versión, el tamaño y el SHA-256. `Publish-Nightly.ps1` lo aplica a Nightly y `Update-SolsticeReleasePage.ps1 -Tag vX` a cada versión estable. Prueba: `tools/install/tests/Test-SolsticeReleasePage.ps1`.

- La creación de personaje («SELECT CLASS») adopta el aspecto del selector. El foco 3D también gira −76°, así que la luz y las sombras entran desde arriba a la izquierda. La pared blanca y el suelo pasan al fondo oscuro del selector, con el haz animado, el polvo y los grabados. El personaje se separa del fondo con la máscara exacta del propio juego, sin adivinar: la pared no tiene superficie (profundidad 0) y, para el suelo, cada dibujo que escribe la profundidad de la escena escribe también el bit 6 de su stencil, que ningún pase del juego usa: 0 para el rectángulo del suelo y 1 para todo lo demás. La profundidad y el stencil se leen en el propio búfer del juego, sin copiarlo, así que ya no hay copia de profundidad ni plano del suelo calculado con tres puntos. El fondo se dibuja dentro del fotograma del juego, después de la escena y antes del primer sprite o texto de la interfaz, así que el juego pinta encima las insignias, el texto y el cursor con sus bordes originales, sin fantasmas. Los colores de la interfaz se cambian pieza a pieza al dibujarse: el juego pasa el color de cada sprite o texto en un búfer de constantes de 16 bytes (ranura 11 del sombreador de píxeles), y se enlaza una copia con el color nuevo solo para ese dibujo. Los rellenos de las insignias toman el carbón del Hechicero (un poco más claro bajo el cursor), el texto pasa a gris claro y el símbolo de la clase a gris tenue; bordes, emblemas, sombras y cursor no cambian. La energía que el personaje proyecta sobre la pared, como las partículas del Hechicero, conserva su color sobre el fondo oscuro. Unos textos que el juego dibuja antes de la escena ya no adelantan el fondo. El pase de la creación ya no comprueba las tres esquinas de la pared clara: en la pose del Cazador que lanza el cuchillo esa prueba fallaba en algunos fotogramas y la pared quedaba blanca. En los fotogramas del cambio de clase en que el juego oculta toda la interfaz, el fondo se dibuja sobre el fotograma terminado. Así desaparece el parpadeo blanco. Se quita el respaldo antiguo que oscurecía el fotograma terminado con la profundidad copiada: al pasar a Personalizar, oscurecía unos cinco fotogramas y teñía la cara de morado. La creación comparte el estado `character:signin` con el selector y se reconoce por la punta de las insignias (un sprite de 85 × 57). Con `keyLightYawDegrees` en 0 no hay copias, y la creación conserva el fondo claro con el haz encima. Probado en el juego a 1920 × 1080 SDR con las tres clases, cambios de clase rápidos y las dos poses del Cazador.
- En la selección de personaje, el foco cálido 3D y sus sombras giran −76° para coincidir con el haz de arriba a la izquierda. Se ajusta o se desactiva con `characterSelect.keyLightYawDegrees` en `solstice.json`. Solo actúa mientras el selector está abierto.
- La selección de personaje en SDR de 8 bits incorpora un fondo oscuro con polvo, luz cálida, grabados geométricos y emblemas gris carbón. Los tres emblemas se desplazan 24 px hacia la derecha a 1080p. La cámara conserva el encuadre original. El haz vuelve a entrar desde arriba a la izquierda. Se abre en franjas que se mueven lentamente, con neblina y dos capas de polvo en suspensión. El ajuste de exposición aclara el lado izquierdo de la figura y atenúa el derecho. El juego compone los emblemas con su transparencia original. El ajuste de color se aplica a las tres texturas antes de dibujar los personajes y sus partículas. Al abrir el aviso de salida con Escape, el texto conserva su brillo original y los rombos dorados se ocultan hasta cerrar el aviso. La tarjeta de Solstice, el estado y la ayuda inicial se ocultan durante la selección. Las tarjetas de personaje y sus acciones siguen siendo las del juego.

### Solstice 0.2.9 y Launcher 1.0.1 · Nightly

- Stable sigue siendo el canal predeterminado. El instalador completo de Nightly activa el canal experimental. En Ajustes se puede cambiar de canal, descargar en segundo plano y guardar una copia adicional de los programas. La instalación requiere confirmación.
- GitHub Actions actualiza una única publicación preliminar `nightly` al pasar las pruebas de main. Cada componente identifica su código por separado. Para volver a Stable desde Nightly se utiliza el instalador completo. La versión estable 1.0.0 del launcher todavía no incluye el selector.

- La pestaña Campañas comprueba los guiones y las bibliotecas de Nueva Luz, Homecoming y Adieu. Importa desde una carpeta local únicamente archivos ausentes con el SHA-256 de referencia. El launcher preserva los archivos personalizados.
- Nueva Luz distingue una lectura fallida de una introducción completada. El Director espera si está ocupado, rechaza destinos ambiguos y permite reintentar desde órbita con Ctrl+Mayús+R cuando aparece un aviso.
- Las pruebas cubren migraciones de partidas, fallos de lectura y escritura y la transición simulada desde Nueva Luz hasta Adieu. Queda pendiente la validación jugada.

### Distribución 0.2.8.1

- El launcher busca actualizaciones en GitHub al abrirse. Ajustes permite desactivar la consulta automática y Versiones mantiene la búsqueda manual.
- Versiones permite actualizar Launcher y Solstice por separado. Cada descarga parcial muestra su tamaño y comprueba su SHA-256. El instalador completo sigue disponible para migración y actualizaciones conjuntas.

- Launcher 1.0.0 y Solstice 0.2.8 tienen versiones independientes. La DLL incluye la revisión corta de Git. Inicio, Ajustes y el instalador muestran ambas versiones. El actualizador conserva la numeración del paquete.

- [Auditoría técnica de 0.2.8](docs/AUDIT_0_2_8.md) y [roadmap de 0.2.9 y 0.3.0](docs/ROADMAP_0_2_9_0_3_0.md) con pruebas de Nueva Luz, Guerra Roja, instalación y mods. Sin cambios de ejecución.
- Guerra Roja y Nueva Luz: un final confirmado ya no se pierde si llega después de volver a órbita o junto a otro final (cola de confirmaciones). Si no se puede guardar el progreso, se reintenta cada segundo y no se lanza nada hasta guardarlo. Corrige A2 y la parte de guardado de A3 de la [auditoría](docs/AUDIT_0_2_8.md).

## 0.1.0-dev — en curso

- El instalador y el launcher permiten elegir español o inglés para la interfaz. Ajustes permite cambiar el idioma de la interfaz, el del juego y el aviso de mods por separado.

- El menú de cuenta permite abrir Steam para iniciar sesión, cambiar de cuenta o cerrar sesión y volver a verificar las expansiones.
- El launcher muestra la foto de Steam en la barra superior y en el menú de cuenta. Si no está disponible, conserva la inicial.
- Launcher con apertura y cierre animados, partículas azules y doradas que se mueven suavemente en la dirección del cursor y reaccionan al clic con un pulso breve, navegación superior por Jugar, Noticias y Versiones, ventana de expansiones y búsqueda de mods por nombre, autor o ID.

- Creador nativo y Nueva Luz. Una cuenta nueva empieza vacía. Al crear un personaje se conserva
  su apariencia, se selecciona y se programa el inicio de Nueva Luz desde órbita. La finalización
  confirmada habilita el viaje a la Torre. Los personajes anteriores no inician la introducción.

- Guerra Roja experimental. El encargo de Amanda Holliday inicia una secuencia de 16 misiones desde órbita,
  con cuenta atrás cancelable y progreso por personaje. Pendiente de prueba dentro del juego.
- El launcher impide quitar un mod o una familia si otro mod activo necesita alguno de sus componentes.

- Launcher: aviso configurable sobre el error chicken antes de desactivar o quitar mods.
- Fusión de mods independientes (`sortedIndexMerge`, activado por defecto): Sunrise sabe rehacer un índice ordenado
  por clave (op 3 de los `.merge`) a partir de las filas de la tabla que ordena, y sumar campos contador (tipo de campo
  4: cada mod aporta su cambio respecto al original). Con esto, armas exportadas por separado con la copia de Sundial
  del proyecto (`solstice/standalone-families`) cargan juntas sin el mod principal de Parhelion. Comprobado en el
  juego: Haven, Furias III y Mahamayuri independientes, juntos, con su nombre, colecciones y ajustes; la prueba de
  combinaciones de Sundial pasa en las 7 combinaciones. Con el interruptor apagado, esos `.merge` se ignoran como
  antes.

- Solstice Core: registro de módulos, `solstice.json` (esquema 1) y comprobación central del cliente 86657.
- Feature flags para las funciones de Dawn: `thirdPersonCamera`, `loadoutStudio`, `movementWithoutCheats`.
- Marca "PROJECT SOLSTICE" en el HUD, el menú y los créditos y en las texturas del título (`tools/branding/make_title_textures.py`, generadas sobre la base de Dawn 1.7.3).
- Logo de Project Solstice (`tools/branding/solstice_logo.png`, diseño del usuario) en la pantalla de título y en el
  logo animado del HUD y del menú (`make_logo_sheet.py`); paleta acorde: azul noche, oro y crema en el fondo del
  título, la filigrana animada (que ahora detecta el logo por su color cálido) y el tema de la interfaz (acento oro
  en lugar del naranja de Sunrise).
- Rayos de sol animados detrás del logo y del título en lugar de los medallones fractales de Dawn (vista previa:
  `tools/branding/preview_title_rays.py`); quitadas las espirales fijas de las esquinas.
- Pantalla de Bungie con la paleta de Bungie (letras blancas sobre fondo carbón, arco gris, punto azul) en lugar del
  azul de Dawn; las pantallas de carga del arranque en el mismo gris neutro.
- Selección de personaje y pantalla de carga en el tema oscuro original: el mármol del fondo se oscurece sin
  invertirlo (antes se invertía y el emblema de clase quedaba oscuro), los círculos y el rombo blancos se dejan como
  vienen y los rayos se suavizan. Pendiente: los emblemas del cazador y del hechicero siguen oscuros (su color no
  está en una textura).
- Haz de luz de la selección de personaje: una capa nueva (`graphics_select_light`) dibuja la luz cálida que cae
- Title music: The project's own theme (composed for Project Solstice, embedded as `IDR_TITLE_THEME`) plays from the BUNGIE logo through the title screen and fades out when the title screen is left; the stock boot music (Wwise event 13B5F5DD) is dropped. A `title_theme.mp3` in `bin\x64\Sunrise` replaces it. Pending in-game check.
- Launcher, phase 1: `tools/launcher` console check of the Destiny 2 content the signed-in Steam account owns, through the game's own Valve-signed `steam_api64.dll` (no credentials handled). Checked on one account: 32 DLC listed, a known unowned app reported as not owned.
- Launcher, phase 2: `SolsticeLauncher.exe` window (Steam account, Forsaken and Shadowkeep, installed release, Play). It finds the game folder by itself (its own folder, the Steam libraries, common folders) or lets the player choose it, and remembers only that path.
- Sundial families (0.2.5): mods made with Sundial (main mod `dev.kylethmpsn.parhelion` plus its `parhelion-*` importer mods) are turned on, off and removed as one unit, because the main mod holds every item and activity definition and Sundial checks the whole installed set against `parhelion-install.json` before its next build. The member cards say so and their switches follow Parhelion. Checked: `mods_test.cpp` (24 checks) and an update to 0.2.5 that left the mods byte-for-byte as installed.
- Mods page (0.2.4): a Mods tab in the launcher lists the mods in `bin\x64\Sunrise\mods` with filters for weapons, maps and other, and turns each on or off. Sunrise skips folders that start with a dot, so a disabled mod is kept in `mods\.disabled` and a removed one in `mods\.removed`; nothing is deleted. Turning a mod on also turns on what it needs, turning it off also turns off what needs it, and a mod that Sunrise would refuse for a missing dependency is shown in red. Mods install from a .zip or a folder holding `mod.json`, through a dot-prefixed staging folder. Changes are refused while Destiny 2 is open. Checked: `tools/launcher/tests/mods_test.cpp` (21 checks) on a copy of the installed mods, and an update to 0.2.4 that kept them.
- Updates and language (0.2.3): the launcher checks the public GitHub releases, downloads the newer setup, checks it against the published `.sha256` and runs it (`--install --relaunch`), which closes the launcher, installs with backups and reopens it. A download that does not match is deleted and nothing runs. The installer and the launcher choose the game language (Sunrise's `steam.language` in `bin\x64\Sunrise\settings.json`, 13 languages); when the file does not exist yet, Sunrise's default settings are written first. Checked: a local 0.2.2 → 0.2.3 update end to end (language set), a tampered checksum refused, the real GitHub check reading 0.2.2.
- Launcher look (0.2.1): frameless window with its own title bar, Play / Expansions / Installation tabs, an account menu, a wide SOLSTICE title over an animated navy halftone with a gold sun, status tags and a Play bar.
- Installer: `SolsticeSetup.exe` (`tools/install/New-SolsticeSetup.ps1`) finds Destiny 2, checks the build and that the game is closed, installs or updates the runtime and the launcher with the embedded release (through `Install-Solstice.ps1`, so every replaced file is backed up) and adds Start-menu and desktop shortcuts. The release now carries the launcher in `.solstice/launcher`; backups made by older releases still restore. Checked on a scratch game folder: install, reinstall, uninstall and a non-86657 `destiny2.exe` refused; installer test 14/14.
  desde arriba a la izquierda mientras el cliente está en el estado `character:signin`.
- Diagnóstico `client.dump_gpu_entries`: ahora guarda todas las entradas (también sombreadores y datos de material).
- Pruebas unitarias del núcleo (72 comprobaciones) y ejecución en CI.
- Instalador transaccional `Install-Solstice.ps1` y empaquetador `New-SolsticeRelease.ps1`, con prueba automática sobre una copia desechable del juego. Corregida la vista previa `-WhatIf` heredada.

## 0.0.1-dev — 11-12-2026

- Fase Cero: informe de descubrimiento, matriz de funcionalidades y decisiones de arquitectura (`docs/`).
- Importada la historia de Sunrise hasta `ec2df8bd` (0.6.0) y el trabajo de Project Rising 0.2.3 como base.
- Documentación inicial: README, AGENTS, avisos de terceros ampliados con Dawn y Sundial.
