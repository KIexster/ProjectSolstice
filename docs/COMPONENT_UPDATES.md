# Descargas independientes de Project Solstice

Investigación del 14 de diciembre de 2026 sobre fb0b167 y los cambios locales de versionado. La separación de descargas es una propuesta pendiente.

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

## Propuesta de implementación

1. Conservar una distribución completa con etiqueta numérica superior a v0.2.8 para migrar clientes antiguos. Mantener el instalador y su SHA-256 en cada distribución completa. No sustituir los archivos de v0.2.8 esperando que el cliente detecte un cambio.
2. Publicar junto a ella un manifiesto estable de componentes con versión de esquema, versión visible, número de compilación creciente por componente, compatibilidad mínima, tamaño, URL HTTPS y SHA-256. Firmar el manifiesto y verificarlo con una clave pública incluida en el cliente. El hash Git identifica el origen y no determina antigüedad.
3. Adjuntar paquetes separados de launcher y runtime. Reutilizar el artefacto ya publicado del componente sin cambios. Si se usan etiquetas de componentes, excluirlas de Latest con [--latest=false](https://cli.github.com/manual/gh_release_create) y resolverlas por [etiqueta explícita](https://docs.github.com/en/rest/releases/releases#get-a-release-by-tag-name) desde el manifiesto.
4. En Versiones, mostrar descarga y tamaño por componente en español e inglés. Ofrecer solo combinaciones compatibles. Si ambos componentes se requieren mutuamente, instalar juntos. Ante un recibo antiguo o instalación incompleta, ofrecer el instalador completo.
5. Usar un asistente fuera del directorio reemplazado. Verificar antes de cerrar el launcher, esperar al cierre del juego y limitar cada paquete a los archivos que le corresponden. Mantener separados los archivos de usuario. Registrar componentes y operaciones exactas en un diario nuevo, conservar lectura de diarios antiguos y combinar el recibo solo tras confirmar la escritura. Mantener la versión de distribución completa separada del estado de cada componente.
6. Probar actualización exclusiva de cada componente, de ambos y sin cambios. Comparar hashes del componente intacto. Probar reintento tras descarga interrumpida, firma o suma incorrecta, archivo bloqueado, fallo durante el reemplazo, restauración y desinstalación tras varias actualizaciones parciales. Verificar que el relanzamiento no ofrece la misma actualización otra vez.
