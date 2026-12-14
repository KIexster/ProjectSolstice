# Descargas independientes de Project Solstice

## Implementación para Launcher 1.0.0

Al iniciar, el launcher consulta la última release de GitHub salvo que se desactive en Ajustes. La búsqueda manual de Versiones funciona en ambos casos. La consulta informa sobre las actualizaciones disponibles. El usuario elige qué descargar.

### Publicación

1. Usar una etiqueta numérica creciente con prefijo v. El número de distribución se pasa a `New-SolsticeSetup.ps1 -Release`. Es independiente de las versiones del launcher y de Solstice. No reemplazar los archivos de una distribución publicada.
2. Incrementar la versión del launcher al modificar sus binarios. Reutilizar la DLL anterior si solo cambió el launcher. Al actualizar Solstice, el cambio de revisión de Git con la misma versión base requiere un número de distribución superior al último runtime instalado.
3. Indicar `-MinimumLauncher` y `-MinimumSolstice` si cambian las dependencias. Los valores predeterminados son 1.0.0 y 0.2.8, respectivamente.
4. Adjuntar al mismo lanzamiento los tres ejecutables y el archivo de suma del instalador completo. Conservar los nombres generados. La lista de archivos de la API HTTPS de GitHub aporta los metadatos sin descargas adicionales. Cada paquete parcial sigue la convención `ProjectSolstice-{Launcher|Solstice}-{distribución}-{versión}-min{versión mínima del otro componente}-{bytes}-{SHA256}.exe`.
5. Verificar la migración con el instalador completo. Los clientes anteriores y los recibos sin versiones de componentes requieren esa vía. Si ambos componentes pueden actualizarse por separado se ofrece también la actualización conjunta cuando el instalador completo está disponible.

La validación comprueba procedencia de las URL en el canal predeterminado, tamaño y SHA-256 de cada descarga parcial. La confianza depende de GitHub y de los permisos de publicación. No hay firma independiente del editor. No usar fuentes locales de pruebas con contenido que no sea de confianza.

### Recibos y recuperación

El recibo conserva la versión de distribución más reciente en `release`, la última instalación completa en `fullRelease` y la distribución del último runtime en `runtimeRelease`. Conserva las versiones individuales y los hashes de los archivos del componente sin cambios. Al actualizar, el asistente se ejecuta desde fuera del directorio del launcher. El diario registra el componente, su destino y el recibo. Para restaurar o desinstalar tras actualizaciones parciales, usar el script de esta versión o posterior y restaurar en orden inverso.

### Pruebas

- Compilar `tools/launcher/tests/component_updates_test.cpp` con `update_client.cpp`, C++20, UTF-8, WinHTTP y BCrypt. Ejecutar en una carpeta temporal vacía. Verifica la preferencia, selección, compatibilidad, orden de instalación, reintento y validación de la descarga.
- Ejecutar `tools/install/tests/Test-ComponentUpdates.ps1 -BuildRoot <salida> -Release <distribución> -GameExe <copia de prueba>` con PowerShell 7 tras empaquetar. La prueba simula versiones anteriores en el recibo de una instalación desechable. Usa los mínimos predeterminados.
- Comprobar la interfaz en español e inglés y una actualización desde GitHub al publicar los primeros componentes. Las pruebas con un archivo local no verifican la publicación remota.

## Investigación original

Datos del 14 de diciembre de 2026 sobre fb0b167 y los cambios iniciales de versionado. Las observaciones que siguen describen el cliente anterior al soporte de actualizaciones parciales.

## Medición y compatibilidad

El instalador de prueba ocupa 21.849.600 bytes. En el ZIP local, los dos ejecutables del launcher suman 769.464 bytes comprimidos y la DLL ocupa 20.073.093 bytes comprimidos. El mayor ahorro corresponde a mejoras del launcher. Estas cifras excluyen el coste de un asistente independiente, licencias y metadatos.

El [cliente](../tools/launcher/src/update_client.cpp) consulta releases/latest. El [modelo](../tools/launcher/src/launcher_model.cpp) compara la versión numérica del paquete con el recibo. En una prueba local de fetch_latest y compare_versions contra 0.2.8 se usaron respuestas JSON simuladas con un ZIP de launcher y el instalador y suma de 0.2.10.

| Etiqueta | Resultado |
|---|---|
| v0.2.8 con solsticeVersion diferente | Sin actualización |
| launcher-v1.0.1 o v0.2.8-fb0b167 | Etiqueta rechazada |
| v0.2.9 | Versión superior, sin pareja válida de instalador y suma |
| v0.2.10 | Versión superior con ambos archivos reconocidos |

El [instalador](../tools/install/Install-Solstice.ps1) exige la DLL y las licencias. Su diario solo acepta el número actual o histórico de operaciones. Reutilizarlo sin cambios para un paquete parcial podría retirar archivos ajenos a la actualización o invalidar la restauración.

## Propuesta original y alternativas de firma

1. Conservar una distribución completa con etiqueta numérica superior a v0.2.8 para migrar clientes antiguos. Mantener el instalador y su SHA-256 en cada distribución completa. No sustituir los archivos de v0.2.8 esperando que el cliente detecte un cambio.
2. Publicar junto a ella un manifiesto estable de componentes con versión de esquema, versión visible, número de compilación creciente por componente, compatibilidad mínima, tamaño, URL HTTPS y SHA-256. Firmar el manifiesto y verificarlo con una clave pública incluida en el cliente. El hash Git identifica el origen y no determina antigüedad.
3. Adjuntar paquetes separados de launcher y runtime. Reutilizar el artefacto ya publicado del componente sin cambios. Si se usan etiquetas de componentes, excluirlas de Latest con [--latest=false](https://cli.github.com/manual/gh_release_create) y resolverlas por [etiqueta explícita](https://docs.github.com/en/rest/releases/releases#get-a-release-by-tag-name) desde el manifiesto.
4. En Versiones, mostrar descarga y tamaño por componente en español e inglés. Ofrecer solo combinaciones compatibles. Si ambos componentes se requieren mutuamente, instalar juntos. Ante un recibo antiguo o instalación incompleta, ofrecer el instalador completo.
5. Usar un asistente fuera del directorio reemplazado. Verificar antes de cerrar el launcher, esperar al cierre del juego y limitar cada paquete a los archivos que le corresponden. Mantener separados los archivos de usuario. Registrar componentes y operaciones exactas en un diario nuevo, conservar lectura de diarios antiguos y combinar el recibo solo tras confirmar la escritura. Mantener la versión de distribución completa separada del estado de cada componente.
6. Probar actualización exclusiva de cada componente, de ambos y sin cambios. Comparar hashes del componente intacto. Probar reintento tras descarga interrumpida, firma o suma incorrecta, archivo bloqueado, fallo durante el reemplazo, restauración y desinstalación tras varias actualizaciones parciales. Verificar que el relanzamiento no ofrece la misma actualización otra vez.
