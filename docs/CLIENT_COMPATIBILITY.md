# Compatibilidad del cliente

## Cliente soportado

| Campo | Valor | Cómo se comprobó |
|---|---|---|
| Build | `86657.20.08.23.1800.d2_rc` | Recurso de versión de `destiny2.exe` |
| SHA-256 de `destiny2.exe` | `81964380664E7FCEE3C620085A157FDEAF91FEFACF7214907820F188BBEB4CED` | `Get-FileHash` sobre la instalación local |
| PE `TimeDateStamp` | `0x5F43138B` | Cabecera del archivo instalado; coincide con `exotic_catalyst_generated.cpp` de Sunrise |
| PE `SizeOfImage` | `0x08A5EA00` | Ídem |
| Depots | 1085661 (base, manifest `7180122903232116872`) y 1085668 (español de España, manifest `3424833900894552134`) | Instalación propia del usuario |

## Comprobación en Solstice

Toda la comprobación está en un único sitio: `Sunrise/src/solstice/compatibility/client_identity.*`. Lee la cabecera PE
del proceso en memoria (sin abrir archivos) y compara `TimeDateStamp` y `SizeOfImage`.

- Cliente soportado → arranque normal.
- Otro cliente → mensaje claro en pantalla y en el log, y Solstice no se carga (en lugar de un cierre inesperado).
  Se puede desactivar con `"enforceClientCheck": false` en `solstice.json` bajo responsabilidad del usuario.
- Procesos que no son el juego (herramientas que cargan la DLL) → la comprobación se omite.

## Pendiente

- Migrar a esta comprobación las verificaciones dispersas que ya existen en Sunrise (por ejemplo `kClientBuild`,
  `kKeyExportBuild`, `kHostBuild`) para que todas consulten el mismo veredicto.
