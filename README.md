# Zeal-Engine
An open-source C++ game engine designed with newer developers in mind—built so your game stays yours, with zero hidden fees or royalties.
Zeal-Engine is licensed under the GNU LGPLv2.1

## What this means for you as a developer:

* **Your game is 100% yours:** You can build, distribute, and sell commercial games made with Zeal-Engine while keeping your game's source code completely private and proprietary.
* **No hidden fees:** There are no royalties, revenue shares, or surprise licensing costs—ever.
* **The engine stays open:** To keep Zeal-Engine free and improving for everyone, any modifications or improvements you make directly to the engine's core source code must also be shared openly under the same license.

## Project Structure

* `ZealEngine.sln` — Visual Studio 2022 solution (`Debug|x64` and `Release|x64`).
* `ZealEditor/` — Main 3D editor executable (`ZealEditor.exe`), OpenGL 4.6 renderer, ImGui/ImGuizmo UI, scene serialization (`zeal-scene` / `zeal-prefab`), Jolt physics integration, live C++ script compilation (`ScriptModule.vcxproj`), and collaborative editing.
* `EngineRuntimeZeal/` — Shared runtime DLL (`EngineRuntimeZeal.dll`) providing core math and transform APIs.
* `Projects/Starter/` — Default starter project (`Starter.zeal`) loaded on launch.
* `Dependencies/` — Vendored third-party libraries (GLFW, GLEW, GLM, ImGui, ImGuizmo, JoltPhysics, nlohmann/json, stb, Asio).
* `scripts/` — PowerShell helpers for building dependencies and launching the editor.

## Building from Source (Windows x64)

### Prerequisites
* **OS:** Windows 10/11 (64-bit)
* **IDE / Toolchain:** Visual Studio 2022 (or Build Tools 2022) with:
  * **Desktop development with C++** (MSVC v143 x64 toolset + Windows 10/11 SDK)
  * **C++ CMake tools for Windows** (required if rebuilding JoltPhysics or GLFW Debug)
* **GPU:** Driver with **OpenGL 4.6 Core** support

### Option 1: Build in Visual Studio
1. Open `ZealEngine.sln` in Visual Studio 2022.
2. Select platform **`x64`** and configuration **`Debug`** or **`Release`**.
3. Build the solution (`Ctrl+Shift+B`).
   * On the first build, MSBuild automatically invokes `scripts/RebuildJolt.ps1` if `Dependencies/JoltPhysics/lib/<Configuration>/Jolt.lib` is missing.
   * Build outputs are placed in `x64/Debug/` or `x64/Release/`.
4. Set `ZealEditor` as the Startup Project and press `F5` to run.

### Option 2: Build from the Command Line (MSBuild)
From a **Developer PowerShell for VS 2022** (or using the full path to `MSBuild.exe`) in the repository root:

```powershell
# Release build
msbuild ZealEngine.sln /p:Configuration=Release /p:Platform=x64 /m

# Debug build
msbuild ZealEngine.sln /p:Configuration=Debug /p:Platform=x64 /m
```

### Optional: Rebuilding Dependencies Manually
If you ever need to regenerate the local static libraries for JoltPhysics or GLFW Debug:

```powershell
# Rebuild JoltPhysics (Release or Debug)
powershell -ExecutionPolicy Bypass -File scripts/RebuildJolt.ps1 -Configuration Release
powershell -ExecutionPolicy Bypass -File scripts/RebuildJolt.ps1 -Configuration Debug

# Rebuild GLFW Debug library
powershell -ExecutionPolicy Bypass -File scripts/RebuildGlfwDebug.ps1
```

## Running Zeal Editor

Launch using the helper script (defaults to `Release`, falls back to `Debug`):

```powershell
powershell -ExecutionPolicy Bypass -File scripts/LaunchZeal.ps1
```

Or run the compiled executable directly:

```powershell
.\x64\Release\ZealEditor.exe
```

### Verification & Diagnostic Flags
You can run headless automated checks from the command line:

```powershell
# Verify OpenGL 4.6 Core, DSA, SSBO, and Compute Shaders
.\x64\Debug\ZealEditor.exe --gl-test

# Verify headless UI rendering
.\x64\Debug\ZealEditor.exe --ui-preview

# Verify OpenGL 4.6, project creation/switching, and Starter live C++ script Play mode
.\x64\Debug\ZealEditor.exe --project-workflow-test
```

## Contributing

Contributions, bug reports, and engine improvements are welcome! Feel free to open an issue or submit a pull request.
