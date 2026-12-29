# Building & Getting Started

Zeal-Engine uses **CMake** (`CMakeLists.txt` and `CMakePresets.json`) as the single build definition for both **Windows x64 (Visual Studio 2022)** and **Linux x64 (GCC or Clang + Ninja)**.

## Prerequisites

### Windows (x64)

- Windows 10 or Windows 11 (64-bit)
- Visual Studio 2022 (or Build Tools 2022) with:
  - **Desktop development with C++** (MSVC v143 x64 toolset and Windows 10/11 SDK)
  - **C++ CMake tools for Windows**
- GPU driver with **OpenGL 4.6 Core** support

### Linux (x64)

- CMake >= 3.21, Ninja, GCC or Clang with C++17 support
- OpenGL 4.6 drivers and development headers:

```bash
sudo apt-get update
sudo apt-get install -y \
  cmake ninja-build g++ \
  libgl1-mesa-dev libglew-dev \
  libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev \
  libwayland-dev libxkbcommon-dev libasound2-dev
```

## Configure & Build

### Windows (Visual Studio 2022)

From a **Developer PowerShell for VS 2022** in the repository root:

```powershell
# Generate build/vs2022/ZealEngine.sln
cmake --preset windows-vs2022

# Build Debug or Release
cmake --build --preset windows-vs2022-debug
cmake --build --preset windows-vs2022-release
```

> [!TIP]
> Pass `-DZEAL_USE_PREBUILT_DEPS=ON` during configure to reuse vendored Windows `.lib` binaries for JoltPhysics and GLFW instead of compiling them from source.

Launch the editor using the helper script or directly from the build output directory:

```powershell
powershell -ExecutionPolicy Bypass -File scripts/LaunchZeal.ps1
# Or directly:
.\build\vs2022\bin\Release\ZealEditor.exe
```

### Linux (GCC / Clang + Ninja)

```bash
# GCC + Ninja
cmake --preset linux-gcc-release
cmake --build --preset linux-gcc-release

# Or Clang + Ninja
cmake --preset linux-clang-release
cmake --build --preset linux-clang-release
```

Built executables are written to `build/<preset>/bin/`.

## Running Tests & Diagnostics

### Headless Test Suite (`ZealTests`)

`ZealTests` requires no GPU window and validates physics, cloth, destruction, NavMesh, UI, prefabs, GPU culling, impostors, collab, and standalone player packaging:

```powershell
ctest --test-dir build/vs2022 -C Debug --output-on-failure
# Or execute directly:
.\build\vs2022\bin\Debug\ZealTests.exe
```

### Editor GPU & UI Diagnostics

```powershell
# Verify OpenGL 4.6 Core, DSA, SSBO, and Compute Shader support
.\build\vs2022\bin\Debug\ZealEditor.exe --gl-test

# Verify headless UI rendering
.\build\vs2022\bin\Debug\ZealEditor.exe --ui-preview
```

## Opening Your First Project

On launch, `ZealEditor` opens the default starter project at `Projects/Starter/Starter.zeal`. A Zeal project folder uses this layout:

```text
MyGame/
├── MyGame.zeal          # Project descriptor
├── game.zbuild          # Standalone build recipe
├── Assets/
│   ├── Scenes/          # .zealscene files
│   ├── Prefabs/         # .prefab files
│   ├── Materials/       # .zealmat files
│   ├── Models/          # .gltf / .glb / .obj meshes
│   ├── Textures/        # PNG / TGA / KTX2 textures
│   ├── Audio/           # .wav / .ogg / .mp3 / .flac / .zealcue
│   └── Localization/    # <lang>.json and .csv tables
├── Scripts/             # Live-compiled C++ Component scripts
└── Builds/              # Packaged ZealPlayer outputs
```
