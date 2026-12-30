# Zeal-Engine
An open-source C++ game engine designed with newer developers in mind—built so your game stays yours, with zero hidden fees or royalties.
Zeal-Engine is licensed under the GNU LGPLv2.1

**Documentation (Manual & C++ Scripting API):** https://explosivo30.github.io/Zeal-Engine/ ([English](https://explosivo30.github.io/Zeal-Engine/#/en/manual/overview) · [Español](https://explosivo30.github.io/Zeal-Engine/#/es/manual/overview) · [Scripting API](https://explosivo30.github.io/Zeal-Engine/#/en/api/index))

## What this means for you as a developer:

* **Your game is 100% yours:** You can build, distribute, and sell commercial games made with Zeal-Engine while keeping your game's source code completely private and proprietary.
* **No hidden fees:** There are no royalties, revenue shares, or surprise licensing costs—ever.
* **The engine stays open:** To keep Zeal-Engine free and improving for everyone, any modifications or improvements you make directly to the engine's core source code must also be shared openly under the same license.

## Project Structure

* `CMakeLists.txt` & `CMakePresets.json` — Cross-platform CMake build configuration (source of truth for Windows VS 2022 and Linux GCC/Clang + Ninja).
* `ZealEditor/` — Main 3D editor executable (`ZealEditor`), OpenGL 4.6 renderer, ImGui/ImGuizmo UI, scene serialization (`zeal-scene` / `zeal-prefab`), Jolt physics integration, live C++ script compilation, and collaborative editing.
* `EngineRuntimeZeal/` — Shared runtime library (`EngineRuntimeZeal.dll` / `libEngineRuntimeZeal.so`) providing core math, transforms, portable `ENGINE_API`, and the Platform Abstraction Layer (`Platform.h` / `Platform.cpp`).
* `Projects/Starter/` — Default starter project (`Starter.zeal`) loaded on launch.
* `Dependencies/` — Vendored third-party libraries (GLFW, GLEW, GLM, ImGui, ImGuizmo, JoltPhysics, nlohmann/json, stb, Asio).
* `scripts/` — PowerShell helpers for Windows (including local docs preview and search index builder).
* `docs/` — Standalone bilingual (English / Spanish) Manual and C++ Scripting API Reference website.

## Documentation

The official **Manual** and **C++ Scripting API Reference** are published online at **https://explosivo30.github.io/Zeal-Engine/** and live in `docs/` as a zero-build static web application (English and Spanish, dark/light themes, full-text search, and SVG architecture diagrams).

* **Live Site (GitHub Pages):** https://explosivo30.github.io/Zeal-Engine/ (automatically deployed from `docs/` on pushes to `main` via `.github/workflows/docs.yml`).
* **Any Static Host:** Upload the `docs/` folder directly to Netlify, Cloudflare Pages, Vercel, S3, or any standard web server—all asset paths are relative and require no build step.
* **Local / Offline Preview (Windows, no Node/Python required):** Windows uses built-in PowerShell via `scripts/ServeDocs.ps1`—no extra tools are needed:

```powershell
powershell -ExecutionPolicy Bypass -File scripts/ServeDocs.ps1
```

> **Note:** Opening `docs/index.html` directly by double-clicking (`file://...`) will not load the Markdown pages because modern browsers (Chrome, Edge, Firefox) block `fetch()` over `file://` for CORS security reasons. Always use `scripts/ServeDocs.ps1` on Windows or `python3 -m http.server 8080 --directory docs` on Linux/macOS. See `docs/README.md` for details.

After adding or editing Markdown pages under `docs/content/`, refresh the search index with:

```powershell
powershell -ExecutionPolicy Bypass -File scripts/BuildDocsIndex.ps1
```

## Building from Source (CMake)

### Windows (Visual Studio 2022 x64)

#### Prerequisites
* **OS:** Windows 10/11 (64-bit)
* **IDE / Toolchain:** Visual Studio 2022 (or Build Tools 2022) with:
  * **Desktop development with C++** (MSVC v143 x64 toolset + Windows 10/11 SDK)
  * **C++ CMake tools for Windows**
* **GPU:** Driver with **OpenGL 4.6 Core** support

#### Configure & Build with Presets
From a **Developer PowerShell for VS 2022** in the repository root:

```powershell
# Generate the Visual Studio 2022 x64 solution in build/vs2022/
cmake --preset windows-vs2022

# Build Debug or Release
cmake --build --preset windows-vs2022-debug
cmake --build --preset windows-vs2022-release
```

You can then open `build/vs2022/ZealEngine.sln` in Visual Studio 2022 (`ZealEditor` is configured as the startup project), or run directly:

```powershell
powershell -ExecutionPolicy Bypass -File scripts/LaunchZeal.ps1
# or directly:
.\build\vs2022\bin\Release\ZealEditor.exe
```

*(Tip: pass `-DZEAL_USE_PREBUILT_DEPS=ON` during configure if you want to reuse vendored Windows `.lib` files for Jolt/GLFW instead of building them from source.)*

### Linux (GCC or Clang + Ninja)

#### Prerequisites
* CMake >= 3.21, Ninja, GCC or Clang with C++17 support
* OpenGL 4.6 drivers and development packages (e.g. on Debian/Ubuntu: `libglew-dev`, `libgl1-mesa-dev`, `libx11-dev`, `libxrandr-dev`, `libxinerama-dev`, `libxcursor-dev`, `libxi-dev`, `libwayland-dev`, `libxkbcommon-dev`)

#### Configure & Build with Presets

```bash
# GCC + Ninja
cmake --preset linux-gcc-release
cmake --build --preset linux-gcc-release

# Or Clang + Ninja
cmake --preset linux-clang-release
cmake --build --preset linux-clang-release
```

Binaries are placed in `build/<preset>/bin/ZealEditor`.

## Testing & Verification

### Headless Unit & Physics Test Suite (`ZealTests`)
`ZealTests` is an independent headless test executable (no GPU window required) registered with CTest:

```powershell
# Run via CTest (Windows VS 2022)
ctest --test-dir build/vs2022 -C Debug --output-on-failure

# Or run the executable directly
.\build\vs2022\bin\Debug\ZealTests.exe
```

### Editor GPU & UI Diagnostics
```powershell
# Verify OpenGL 4.6 Core, DSA, SSBO, and Compute Shaders
.\build\vs2022\bin\Debug\ZealEditor.exe --gl-test

# Verify headless UI rendering
.\build\vs2022\bin\Debug\ZealEditor.exe --ui-preview
```

## Contributing

Contributions, bug reports, and engine improvements are welcome! Feel free to open an issue or submit a pull request.
