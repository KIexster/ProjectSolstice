# Guía de compilación

## Requisitos

- Windows x64.
- Visual Studio 2026 o Build Tools 18 con el workload de C++ de escritorio, toolset **v145** y Windows SDK **10.0.26100**.
- Nada más: todas las dependencias (ImGui 1.92.6, Detours 4.0.1, Lua 5.4.8, SQLite 3.53.4) están en `Sunrise/vendor`.

## DLL (fuera del repositorio)

```powershell
$out = 'F:\Compilaciones\ProjectSolstice'
& "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\MSBuild\Current\Bin\amd64\MSBuild.exe" `
  Sunrise\Sunrise.vcxproj /p:Configuration=Release /p:Platform=x64 /p:PreferredToolArchitecture=x64 /m:4 `
  "/p:OutDir=$out\build\x64\Release\\" "/p:IntDir=$out\build\obj\x64\Release\\"
```

- `PreferredToolArchitecture=x64` es obligatorio: el compilador x86 se queda sin memoria con las tablas estáticas.
- Warnings como errores en Release.
- Sin `OutDir`/`IntDir` la salida va a `build\` dentro del repositorio (ignorado por git).
- Una compilación completa tarda unos 20–25 minutos con `/m:2`; las incrementales, segundos o pocos minutos.
- Alternativa en Linux: `CMakeLists.txt` + `linux-to-win-toolchain.cmake` (heredado de Sunrise, no probado en Solstice).

## Pruebas unitarias

```powershell
.\scripts\run-unit-tests.ps1
```

## Resultados registrados

| Fecha | Commit | Resultado | DLL |
|---|---|---|---|
| 11-12-2026 | `6d05e41` (base Sunrise + Rising) | OK, 0 avisos | 71.723.520 bytes |
| 11-12-2026 | Solstice Core 0.1.0-dev | OK, 0 avisos | 71.744.000 bytes |
