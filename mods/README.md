# Mods de Project Solstice

Cada carpeta `solstice.*` es un mod de Sunrise (`mod.json` v3) listo para copiar tal cual en
`bin\x64\Sunrise\mods`. Los archivos se guardan byte a byte (sin conversión de finales de línea, ver
`.gitattributes`), así que el SHA-256 del repositorio coincide con el de la copia instalada.

## solstice.homecoming-escenas · 0.2.0

**Homecoming: escenas de Underwatch.** Recupera la coreografía de escenas de Homecoming en Underwatch: la
Pistola Dorada de Cayde-6, la puerta de la armería de Shaxx, la brecha en el muro, la entrada del Centurión,
las carreras de los civiles, el momento heroico y los fotogramas posteriores al disparo. Sigue el orden de
eventos de la Homecoming nativa de Dawn (`state/activity/vanilla/homecoming`).

- Estado: **sin probar en el juego.** No se ha jugado la misión completa con este mod.
- Base: `mission_towerfall/mission_towerfall.lua` de SunriseMissions en la revisión
  `f360baf2b49f2da0840140c994d28adfa62f50f4`.
- Parche: [`patches/homecoming-escenas.diff`](patches/homecoming-escenas.diff). Aplicado sobre ese archivo
  de `f360baf` reproduce exactamente `scripts/mission_towerfall/mission_towerfall.lua` de este mod.

| Archivo | SHA-256 |
| --- | --- |
| `mod.json` | `d10ee51c10239a44ea896bdca96b27c3ebce27e3b196300ab43a1ac163276560` |
| `scripts/mission_towerfall/mission_towerfall.lua` | `113f2c09b3f036b8566a83656442b0ee20a57a6d0e1d22f716dc9bbb3a78a64e` |

Para reproducirlo desde SunriseMissions:

```sh
git -C SunriseMissions show f360baf:mission_towerfall/mission_towerfall.lua > mission_towerfall.lua
patch mission_towerfall.lua < mods/patches/homecoming-escenas.diff
sha256sum mission_towerfall.lua   # 113f2c09…a78a64e
```

### Licencia

`mission_towerfall.lua` es una obra derivada de SunriseMissions (stan (stanuwu) y colaboradores), con
licencia GPL-3.0 por permiso de su autor (ADR-008, `THIRD_PARTY_NOTICES.md`). Los cambios de Project
Solstice se distribuyen con la misma licencia, GPL-3.0, como el resto del repositorio.
