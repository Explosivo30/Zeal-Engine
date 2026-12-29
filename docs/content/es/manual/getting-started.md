# Compilación y Primeros Pasos

Zeal-Engine utiliza **CMake** (`CMakeLists.txt` y `CMakePresets.json`) como configuración única para compilar tanto en **Windows x64 (Visual Studio 2022)** como en **Linux x64 (GCC o Clang + Ninja)**.

## Requisitos Previos

### Windows (x64)

- Windows 10 o Windows 11 (64 bits)
- Visual Studio 2022 (o Build Tools 2022) con:
  - **Desarrollo para el escritorio con C++** (MSVC v143 x64 y SDK de Windows 10/11)
  - **Herramientas de CMake de C++ para Windows**
- Controlador de GPU compatible con **OpenGL 4.6 Core**

### Linux (x64)

- CMake >= 3.21, Ninja y GCC o Clang con soporte C++17
- Drivers OpenGL 4.6 y paquetes de desarrollo:

```bash
sudo apt-get update
sudo apt-get install -y \
  cmake ninja-build g++ \
  libgl1-mesa-dev libglew-dev \
  libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev \
  libwayland-dev libxkbcommon-dev libasound2-dev
```

## Configurar y Compilar

### Windows (Visual Studio 2022)

Desde una **Developer PowerShell for VS 2022** en la raíz del repositorio:

```powershell
# Generar la solución build/vs2022/ZealEngine.sln
cmake --preset windows-vs2022

# Compilar en Debug o Release
cmake --build --preset windows-vs2022-debug
cmake --build --preset windows-vs2022-release
```

> [!TIP]
> Puedes pasar `-DZEAL_USE_PREBUILT_DEPS=ON` durante la configuración para reutilizar los `.lib` precompilados en Windows de JoltPhysics y GLFW en lugar de compilarlos desde cero.

Inicia el editor con el script incluido o directamente desde el directorio de binarios:

```powershell
powershell -ExecutionPolicy Bypass -File scripts/LaunchZeal.ps1
# O directamente:
.\build\vs2022\bin\Release\ZealEditor.exe
```

### Linux (GCC / Clang + Ninja)

```bash
# GCC + Ninja
cmake --preset linux-gcc-release
cmake --build --preset linux-gcc-release

# O Clang + Ninja
cmake --preset linux-clang-release
cmake --build --preset linux-clang-release
```

Los ejecutables resultantes se generan en `build/<preset>/bin/`.

## Pruebas y Diagnósticos

### Suite de Pruebas Headless (`ZealTests`)

`ZealTests` no necesita ventana gráfica y verifica física, cloth, destrucción, NavMesh, UI, prefabs, GPU culling, impostors, collab y empaquetado de `ZealPlayer`:

```powershell
ctest --test-dir build/vs2022 -C Debug --output-on-failure
# O ejecutar directamente:
.\build\vs2022\bin\Debug\ZealTests.exe
```

### Diagnósticos de GPU y UI del Editor

```powershell
# Comprobar OpenGL 4.6 Core, DSA, SSBO y Compute Shaders
.\build\vs2022\bin\Debug\ZealEditor.exe --gl-test

# Verificar renderizado de UI en modo headless
.\build\vs2022\bin\Debug\ZealEditor.exe --ui-preview
```

## Estructura de un Proyecto Zeal

Al iniciarse, `ZealEditor` abre el proyecto inicial en `Projects/Starter/Starter.zeal`. Un proyecto sigue esta organización:

```text
MiJuego/
├── MiJuego.zeal         # Descriptor del proyecto
├── game.zbuild          # Receta de exportación standalone
├── Assets/
│   ├── Scenes/          # Escenas .zealscene
│   ├── Prefabs/         # Prefabs .prefab
│   ├── Materials/       # Materiales .zealmat
│   ├── Models/          # Mallas .gltf / .glb / .obj
│   ├── Textures/        # Texturas PNG / TGA / KTX2
│   ├── Audio/           # Clips .wav / .ogg / .mp3 / .flac y .zealcue
│   └── Localization/    # Tablas <idioma>.json y .csv
├── Scripts/             # Scripts C++ compilados en vivo
└── Builds/              # Paquetes generados de ZealPlayer
```
