cmake_minimum_required(VERSION 3.21)

project(ZealEngine VERSION 1.0.0 LANGUAGES C CXX)

# ------------------------------------------------------------------------------
# Global C++17 & Toolchain Configuration
# ------------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Keep Visual Studio / Xcode folder organization tidy
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# Use dynamic CRT (/MD and /MDd) across all targets on MSVC
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

# Place executables and shared libraries together so ZealEditor finds EngineRuntimeZeal.dll
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

option(ZEAL_USE_PREBUILT_DEPS "Use vendored prebuilt Windows .lib files for Jolt and GLFW instead of building from source" OFF)

# ------------------------------------------------------------------------------
# Threads & OpenGL
# ------------------------------------------------------------------------------
find_package(Threads REQUIRED)
find_package(OpenGL REQUIRED)

# ------------------------------------------------------------------------------
# Third-Party Dependencies
# ------------------------------------------------------------------------------
set(ZEAL_DEPS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Dependencies")
add_subdirectory(Dependencies/NvBlast)
file(READ "${ZEAL_DEPS_DIR}/NvBlast/blast-sdk-LICENSE.md" ZEAL_BLAST_NOTICE)
configure_file(Dependencies/NvBlast/Notice.h.in "${CMAKE_CURRENT_BINARY_DIR}/NvBlastNotice.h" @ONLY)
set_property(SOURCE ZealEditor/GamePackager.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}")

# --- GLFW ---
if(WIN32 AND ZEAL_USE_PREBUILT_DEPS
   AND EXISTS "${ZEAL_DEPS_DIR}/GLFW/lib-vc2022/glfw3.lib"
   AND EXISTS "${ZEAL_DEPS_DIR}/GLFW/lib-vc2022-debug/glfw3.lib")
    add_library(zeal_glfw STATIC IMPORTED)
    set_target_properties(zeal_glfw PROPERTIES
        IMPORTED_LOCATION_DEBUG "${ZEAL_DEPS_DIR}/GLFW/lib-vc2022-debug/glfw3.lib"
        IMPORTED_LOCATION_RELEASE "${ZEAL_DEPS_DIR}/GLFW/lib-vc2022/glfw3.lib"
        IMPORTED_LOCATION_RELWITHDEBINFO "${ZEAL_DEPS_DIR}/GLFW/lib-vc2022/glfw3.lib"
        IMPORTED_LOCATION_MINSIZEREL "${ZEAL_DEPS_DIR}/GLFW/lib-vc2022/glfw3.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${ZEAL_DEPS_DIR}/GLFW/include"
    )
else()
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
    set(USE_MSVC_RUNTIME_LIBRARY_DLL ON CACHE BOOL "" FORCE)
    add_subdirectory("${ZEAL_DEPS_DIR}/GLFW/source/glfw-3.3.9" "${CMAKE_BINARY_DIR}/deps/glfw" EXCLUDE_FROM_ALL)
    set_target_properties(glfw PROPERTIES FOLDER "Dependencies")
    add_library(zeal_glfw ALIAS glfw)
endif()

# --- GLEW ---
if(WIN32)
    add_library(zeal_glew UNKNOWN IMPORTED)
    set_target_properties(zeal_glew PROPERTIES
        IMPORTED_LOCATION "${ZEAL_DEPS_DIR}/GLEW/lib/glew32.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${ZEAL_DEPS_DIR}/GLEW/include"
    )
else()
    find_package(GLEW REQUIRED)
    add_library(zeal_glew ALIAS GLEW::GLEW)
endif()

# --- JoltPhysics ---
if(WIN32 AND ZEAL_USE_PREBUILT_DEPS
   AND EXISTS "${ZEAL_DEPS_DIR}/JoltPhysics/lib/Debug/Jolt.lib"
   AND EXISTS "${ZEAL_DEPS_DIR}/JoltPhysics/lib/Release/Jolt.lib")
    add_library(zeal_jolt STATIC IMPORTED)
    set_target_properties(zeal_jolt PROPERTIES
        IMPORTED_LOCATION_DEBUG "${ZEAL_DEPS_DIR}/JoltPhysics/lib/Debug/Jolt.lib"
        IMPORTED_LOCATION_RELEASE "${ZEAL_DEPS_DIR}/JoltPhysics/lib/Release/Jolt.lib"
        IMPORTED_LOCATION_RELWITHDEBINFO "${ZEAL_DEPS_DIR}/JoltPhysics/lib/Release/Jolt.lib"
        IMPORTED_LOCATION_MINSIZEREL "${ZEAL_DEPS_DIR}/JoltPhysics/lib/Release/Jolt.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${ZEAL_DEPS_DIR}/JoltPhysics"
        INTERFACE_COMPILE_DEFINITIONS "JPH_CROSS_PLATFORM_DETERMINISTIC"
    )
else()
    set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "" FORCE)
    set(TARGET_UNIT_TESTS OFF CACHE BOOL "" FORCE)
    set(TARGET_HELLO_WORLD OFF CACHE BOOL "" FORCE)
    set(TARGET_PERFORMANCE_TEST OFF CACHE BOOL "" FORCE)
    set(TARGET_SAMPLES OFF CACHE BOOL "" FORCE)
    set(TARGET_VIEWER OFF CACHE BOOL "" FORCE)
    set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
    set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
    set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
    set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
    set(ENABLE_OBJECT_STREAM OFF CACHE BOOL "" FORCE)
    set(FLOATING_POINT_EXCEPTIONS_ENABLED OFF CACHE BOOL "" FORCE)
    set(CROSS_PLATFORM_DETERMINISTIC ON CACHE BOOL "" FORCE)
    set(USE_SSE4_1 OFF CACHE BOOL "" FORCE)
    set(USE_SSE4_2 OFF CACHE BOOL "" FORCE)
    set(USE_AVX OFF CACHE BOOL "" FORCE)
    set(USE_AVX2 OFF CACHE BOOL "" FORCE)
    set(USE_AVX512 OFF CACHE BOOL "" FORCE)
    set(USE_LZCNT OFF CACHE BOOL "" FORCE)
    set(USE_TZCNT OFF CACHE BOOL "" FORCE)
    set(USE_F16C OFF CACHE BOOL "" FORCE)
    set(USE_FMADD OFF CACHE BOOL "" FORCE)
    add_subdirectory("${ZEAL_DEPS_DIR}/JoltPhysics/Build" "${CMAKE_BINARY_DIR}/deps/jolt" EXCLUDE_FROM_ALL)
    set_target_properties(Jolt PROPERTIES FOLDER "Dependencies")
    add_library(zeal_jolt ALIAS Jolt)
endif()

# --- ImGui + ImGuizmo ---
add_library(zeal_imgui STATIC
    "${ZEAL_DEPS_DIR}/ImGui/imgui.cpp"
    "${ZEAL_DEPS_DIR}/ImGui/imgui_draw.cpp"
    "${ZEAL_DEPS_DIR}/ImGui/imgui_tables.cpp"
    "${ZEAL_DEPS_DIR}/ImGui/imgui_widgets.cpp"
    "${ZEAL_DEPS_DIR}/ImGui/backends/imgui_impl_glfw.cpp"
    "${ZEAL_DEPS_DIR}/ImGui/backends/imgui_impl_opengl3.cpp"
    "${ZEAL_DEPS_DIR}/ImGuizmo/ImGuizmo.cpp"
)
target_include_directories(zeal_imgui PUBLIC
    "${ZEAL_DEPS_DIR}/ImGui"
    "${ZEAL_DEPS_DIR}/ImGui/backends"
    "${ZEAL_DEPS_DIR}/ImGuizmo"
)
target_link_libraries(zeal_imgui PUBLIC zeal_glfw OpenGL::GL)
if(MSVC)
    target_compile_options(zeal_imgui PRIVATE /W0 /utf-8)
else()
    target_compile_options(zeal_imgui PRIVATE -w)
endif()
set_target_properties(zeal_imgui PROPERTIES FOLDER "Dependencies")

# --- meshoptimizer (Auto-LODs & vertex cache optimization, MIT) ---
add_library(zeal_meshoptimizer STATIC
    "${ZEAL_DEPS_DIR}/meshoptimizer/src/allocator.cpp"
    "${ZEAL_DEPS_DIR}/meshoptimizer/src/indexgenerator.cpp"
    "${ZEAL_DEPS_DIR}/meshoptimizer/src/overdrawoptimizer.cpp"
    "${ZEAL_DEPS_DIR}/meshoptimizer/src/simplifier.cpp"
    "${ZEAL_DEPS_DIR}/meshoptimizer/src/vcacheoptimizer.cpp"
    "${ZEAL_DEPS_DIR}/meshoptimizer/src/vfetchoptimizer.cpp"
)
target_include_directories(zeal_meshoptimizer PUBLIC
    "${ZEAL_DEPS_DIR}/meshoptimizer/src"
)
if(MSVC)
    target_compile_options(zeal_meshoptimizer PRIVATE /W0 /utf-8)
else()
    target_compile_options(zeal_meshoptimizer PRIVATE -w)
endif()
set_target_properties(zeal_meshoptimizer PROPERTIES FOLDER "Dependencies")

# --- miniaudio + stb_vorbis (Cross-platform Audio Engine, MIT-0 / Public Domain) ---
add_library(zeal_miniaudio STATIC
    "${ZEAL_DEPS_DIR}/miniaudio/miniaudio_impl.c"
)
target_include_directories(zeal_miniaudio PUBLIC
    "${ZEAL_DEPS_DIR}/miniaudio"
)
target_include_directories(zeal_miniaudio PRIVATE
    "${ZEAL_DEPS_DIR}/STB/include"
)
if(MSVC)
    target_compile_options(zeal_miniaudio PRIVATE /W0 /utf-8)
else()
    target_compile_options(zeal_miniaudio PRIVATE -w)
endif()
set_target_properties(zeal_miniaudio PROPERTIES FOLDER "Dependencies")

# --- RecastNavigation v1.6.0 (Recast + Detour + DetourCrowd, Zlib) ---
set(ZEAL_RECAST_DIR "${ZEAL_DEPS_DIR}/RecastNavigation")
add_library(zeal_recast STATIC
    "${ZEAL_RECAST_DIR}/Recast/Source/Recast.cpp"
    "${ZEAL_RECAST_DIR}/Recast/Source/RecastAlloc.cpp"
    "${ZEAL_RECAST_DIR}/Recast/Source/RecastArea.cpp"
    "${ZEAL_RECAST_DIR}/Recast/Source/RecastAssert.cpp"
    "${ZEAL_RECAST_DIR}/Recast/Source/RecastContour.cpp"
    "${ZEAL_RECAST_DIR}/Recast/Source/RecastFilter.cpp"
    "${ZEAL_RECAST_DIR}/Recast/Source/RecastLayers.cpp"
    "${ZEAL_RECAST_DIR}/Recast/Source/RecastMesh.cpp"
    "${ZEAL_RECAST_DIR}/Recast/Source/RecastMeshDetail.cpp"
    "${ZEAL_RECAST_DIR}/Recast/Source/RecastRasterization.cpp"
    "${ZEAL_RECAST_DIR}/Recast/Source/RecastRegion.cpp"
    "${ZEAL_RECAST_DIR}/Detour/Source/DetourAlloc.cpp"
    "${ZEAL_RECAST_DIR}/Detour/Source/DetourAssert.cpp"
    "${ZEAL_RECAST_DIR}/Detour/Source/DetourCommon.cpp"
    "${ZEAL_RECAST_DIR}/Detour/Source/DetourNavMesh.cpp"
    "${ZEAL_RECAST_DIR}/Detour/Source/DetourNavMeshBuilder.cpp"
    "${ZEAL_RECAST_DIR}/Detour/Source/DetourNavMeshQuery.cpp"
    "${ZEAL_RECAST_DIR}/Detour/Source/DetourNode.cpp"
    "${ZEAL_RECAST_DIR}/DetourCrowd/Source/DetourCrowd.cpp"
    "${ZEAL_RECAST_DIR}/DetourCrowd/Source/DetourLocalBoundary.cpp"
    "${ZEAL_RECAST_DIR}/DetourCrowd/Source/DetourObstacleAvoidance.cpp"
    "${ZEAL_RECAST_DIR}/DetourCrowd/Source/DetourPathCorridor.cpp"
    "${ZEAL_RECAST_DIR}/DetourCrowd/Source/DetourPathQueue.cpp"
    "${ZEAL_RECAST_DIR}/DetourCrowd/Source/DetourProximityGrid.cpp"
)
target_include_directories(zeal_recast PUBLIC
    "${ZEAL_RECAST_DIR}/Recast/Include"
    "${ZEAL_RECAST_DIR}/Detour/Include"
    "${ZEAL_RECAST_DIR}/DetourCrowd/Include"
)
if(MSVC)
    target_compile_options(zeal_recast PRIVATE /W0 /utf-8)
else()
    target_compile_options(zeal_recast PRIVATE -w)
endif()
set_target_properties(zeal_recast PROPERTIES FOLDER "Dependencies")

# ------------------------------------------------------------------------------
# EngineRuntimeZeal (Shared Runtime Library + Platform Abstraction Layer)
# ------------------------------------------------------------------------------
set(ZEAL_RUNTIME_SOURCES
    EngineRuntimeZeal/Animation.cpp
    EngineRuntimeZeal/AnimationStudio.cpp
    EngineRuntimeZeal/AnimationRig.cpp
    EngineRuntimeZeal/AnimatorGraph.cpp
    EngineRuntimeZeal/AssetRegistry.cpp
    EngineRuntimeZeal/Assets.cpp
    EngineRuntimeZeal/Audio.cpp
    EngineRuntimeZeal/ClusteredLighting.cpp
    EngineRuntimeZeal/Component.cpp
    EngineRuntimeZeal/ComponentReflection.cpp
    EngineRuntimeZeal/CrashHandler.cpp
    EngineRuntimeZeal/Csg.cpp
    EngineRuntimeZeal/Debug.cpp
    EngineRuntimeZeal/Cloth.cpp
    EngineRuntimeZeal/VirtualCamera.cpp
    EngineRuntimeZeal/Destruction.cpp
    EngineRuntimeZeal/BlastFracture.cpp
    EngineRuntimeZeal/EngineAPI.cpp
    EngineRuntimeZeal/GpuCulling.cpp
    EngineRuntimeZeal/Impostor.cpp
    EngineRuntimeZeal/ImpostorBaker.cpp
    EngineRuntimeZeal/Input.cpp
    EngineRuntimeZeal/JobSystem.cpp
    EngineRuntimeZeal/LightProbes.cpp
    EngineRuntimeZeal/LoadProfiler.cpp
    EngineRuntimeZeal/Localization.cpp
    EngineRuntimeZeal/Material.cpp
    EngineRuntimeZeal/Mesh.cpp
    EngineRuntimeZeal/Model.cpp
    EngineRuntimeZeal/NavMeshSerialization.cpp
    EngineRuntimeZeal/NavMeshWorld.cpp
    EngineRuntimeZeal/Particles.cpp
    EngineRuntimeZeal/Platform.cpp
    EngineRuntimeZeal/PlatformServices.cpp
    EngineRuntimeZeal/PlayerPrefs.cpp
    EngineRuntimeZeal/PhysicsWorld.cpp
    EngineRuntimeZeal/PrefabSystem.cpp
    EngineRuntimeZeal/RHI.cpp
    EngineRuntimeZeal/SaveSystem.cpp
    EngineRuntimeZeal/Scene.cpp
    EngineRuntimeZeal/SceneManager.cpp
    EngineRuntimeZeal/ScriptFields.cpp
    EngineRuntimeZeal/ScriptRunner.cpp
    EngineRuntimeZeal/SplashScreen.cpp
    EngineRuntimeZeal/Stb.cpp
    EngineRuntimeZeal/TextureCompression.cpp
    EngineRuntimeZeal/Transform.cpp
    EngineRuntimeZeal/UIFont.cpp
    EngineRuntimeZeal/UIRenderer.cpp
    EngineRuntimeZeal/UISerialization.cpp
    EngineRuntimeZeal/UISystem.cpp
    EngineRuntimeZeal/ZealBoot.cpp
    EngineRuntimeZeal/ZealTime.cpp
    EngineRuntimeZeal/ComponentRegistry.cpp
)
set(ZEAL_RUNTIME_HEADERS
    EngineRuntimeZeal/Animation.h
    EngineRuntimeZeal/AssetRegistry.h
    EngineRuntimeZeal/Assets.h
    EngineRuntimeZeal/Audio.h
    EngineRuntimeZeal/CameraView.h
    EngineRuntimeZeal/ClusteredLighting.h
    EngineRuntimeZeal/Component.h
    EngineRuntimeZeal/ComponentReflection.h
    EngineRuntimeZeal/CrashHandler.h
    EngineRuntimeZeal/Csg.h
    EngineRuntimeZeal/Debug.h
    EngineRuntimeZeal/Cloth.h
    EngineRuntimeZeal/Destruction.h
    EngineRuntimeZeal/EngineAPI.h
    EngineRuntimeZeal/EngineExport.h
    EngineRuntimeZeal/GpuCulling.h
    EngineRuntimeZeal/Impostor.h
    EngineRuntimeZeal/ImpostorBaker.h
    EngineRuntimeZeal/Input.h
    EngineRuntimeZeal/InputState.h
    EngineRuntimeZeal/JobSystem.h
    EngineRuntimeZeal/LightProbes.h
    EngineRuntimeZeal/LoadProfiler.h
    EngineRuntimeZeal/Localization.h
    EngineRuntimeZeal/Material.h
    EngineRuntimeZeal/Mesh.h
    EngineRuntimeZeal/Model.h
    EngineRuntimeZeal/NavMeshComponents.h
    EngineRuntimeZeal/NavMeshSerialization.h
    EngineRuntimeZeal/NavMeshWorld.h
    EngineRuntimeZeal/Particles.h
    EngineRuntimeZeal/Platform.h
    EngineRuntimeZeal/PlatformServices.h
    EngineRuntimeZeal/PlayerPrefs.h
    EngineRuntimeZeal/PhysicsWorld.h
    EngineRuntimeZeal/Polar.h
    EngineRuntimeZeal/PrefabData.h
    EngineRuntimeZeal/PrefabSerialization.h
    EngineRuntimeZeal/PrefabSystem.h
    EngineRuntimeZeal/Quaternion.h
    EngineRuntimeZeal/RHI.h
    EngineRuntimeZeal/SaveSystem.h
    EngineRuntimeZeal/Scene.h
    EngineRuntimeZeal/SceneManager.h
    EngineRuntimeZeal/ScriptFields.h
    EngineRuntimeZeal/ScriptRunner.h
    EngineRuntimeZeal/SplashScreen.h
    EngineRuntimeZeal/TextureCompression.h
    EngineRuntimeZeal/Transform.h
    EngineRuntimeZeal/UIComponents.h
    EngineRuntimeZeal/UIFont.h
    EngineRuntimeZeal/UIRenderer.h
    EngineRuntimeZeal/UISerialization.h
    EngineRuntimeZeal/UISystem.h
    EngineRuntimeZeal/Vector2.h
    EngineRuntimeZeal/Vector3.h
    EngineRuntimeZeal/ZealBoot.h
    EngineRuntimeZeal/ZealTime.h
    EngineRuntimeZeal/ComponentRegistry.h
)

add_library(EngineRuntimeZeal SHARED
    ${ZEAL_RUNTIME_SOURCES}
    ${ZEAL_RUNTIME_HEADERS}
)
# Place EngineRuntimeZeal.lib alongside EngineRuntimeZeal.dll / ZealEditor.exe so GameModule links only against it.
set_target_properties(EngineRuntimeZeal PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
target_include_directories(EngineRuntimeZeal PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/EngineRuntimeZeal"
    "${ZEAL_DEPS_DIR}/GLM/include"
)
target_include_directories(EngineRuntimeZeal PRIVATE
    "${ZEAL_DEPS_DIR}/JSON"
    "${ZEAL_DEPS_DIR}/STB/include"
    "${ZEAL_DEPS_DIR}/cgltf"
)
target_compile_definitions(EngineRuntimeZeal PRIVATE ENGINE_RUNTIME_EXPORTS)
add_custom_command(TARGET EngineRuntimeZeal POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ZEAL_DEPS_DIR}/NvBlast/blast-sdk-LICENSE.md"
            "$<TARGET_FILE_DIR:EngineRuntimeZeal>/NVIDIA-Blast-LICENSE.txt")
target_link_libraries(EngineRuntimeZeal PUBLIC zeal_glew OpenGL::GL)
target_link_libraries(EngineRuntimeZeal PRIVATE Threads::Threads zeal_jolt zeal_meshoptimizer zeal_miniaudio zeal_recast zeal_blast)

if(WIN32)
    target_compile_definitions(EngineRuntimeZeal PRIVATE
        _WIN32_WINNT=0x0A00
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
    target_link_libraries(EngineRuntimeZeal PRIVATE Shell32 Comdlg32 Ole32 User32 Psapi)
else()
    target_link_libraries(EngineRuntimeZeal PRIVATE ${CMAKE_DL_LIBS} m)
endif()

if(MSVC)
    target_compile_options(EngineRuntimeZeal PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(EngineRuntimeZeal PRIVATE -Wall -Wextra)
    set_target_properties(EngineRuntimeZeal PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
    )
endif()


source_group("Source Files" FILES ${ZEAL_RUNTIME_SOURCES})
source_group("Header Files" FILES ${ZEAL_RUNTIME_HEADERS})


# ------------------------------------------------------------------------------
# zeal_player_core (ImGui-free shared rendering, input, physics, and script host)
# ------------------------------------------------------------------------------
set(ZEAL_PLAYER_CORE_SOURCES
    ZealEditor/ClusteredLightManager.cpp
    ZealEditor/GpuCuller.cpp
    ZealEditor/LiveScripts.cpp
    ZealEditor/Physics.cpp
    ZealEditor/Renderer.cpp
    ZealEditor/ViewportInput.cpp
)
set(ZEAL_PLAYER_CORE_HEADERS
    ZealEditor/ClusteredLightManager.h
    ZealEditor/GpuCuller.h
    ZealEditor/LiveScripts.h
    ZealEditor/Physics.h
    ZealEditor/Renderer.h
    ZealEditor/ViewportInput.h
)

add_library(zeal_player_core STATIC
    ${ZEAL_PLAYER_CORE_SOURCES}
    ${ZEAL_PLAYER_CORE_HEADERS}
)
target_include_directories(zeal_player_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/ZealEditor"
    "${ZEAL_DEPS_DIR}/GLM/include"
    "${ZEAL_DEPS_DIR}/JSON"
    "${ZEAL_DEPS_DIR}/STB/include"
)
target_compile_definitions(zeal_player_core PUBLIC
    JPH_CROSS_PLATFORM_DETERMINISTIC
)
target_link_libraries(zeal_player_core PUBLIC
    EngineRuntimeZeal
    zeal_jolt
    zeal_glfw
    zeal_glew
    OpenGL::GL
    Threads::Threads
)
if(WIN32)
    target_compile_definitions(zeal_player_core PRIVATE
        _WIN32_WINNT=0x0A00
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
    target_link_libraries(zeal_player_core PRIVATE Shell32)
else()
    target_link_libraries(zeal_player_core PRIVATE ${CMAKE_DL_LIBS})
endif()
if(MSVC)
    target_compile_options(zeal_player_core PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(zeal_player_core PRIVATE -Wall -Wextra)
endif()
set_target_properties(zeal_player_core PROPERTIES FOLDER "Runtime")
source_group("Source Files" FILES ${ZEAL_PLAYER_CORE_SOURCES})
source_group("Header Files" FILES ${ZEAL_PLAYER_CORE_HEADERS})

# ------------------------------------------------------------------------------
# ZealPlayer (Standalone Game Executable — Zero ImGui / Zero Editor Code)
# ------------------------------------------------------------------------------
set(ZEAL_PLAYER_SOURCES
    ZealPlayer/Main.cpp
    ZealPlayer/PlayerApp.cpp
)
set(ZEAL_PLAYER_HEADERS
    ZealPlayer/PlayerApp.h
)

add_executable(ZealPlayer
    ${ZEAL_PLAYER_SOURCES}
    ${ZEAL_PLAYER_HEADERS}
)
target_link_libraries(ZealPlayer PRIVATE
    zeal_player_core
    EngineRuntimeZeal
)
if(WIN32)
    target_compile_definitions(ZealPlayer PRIVATE
        _WIN32_WINNT=0x0A00
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
    target_link_libraries(ZealPlayer PRIVATE User32 Gdi32 Shell32)
    set_target_properties(ZealPlayer PROPERTIES WIN32_EXECUTABLE TRUE)
    if(MSVC)
        target_link_options(ZealPlayer PRIVATE /ENTRY:mainCRTStartup)
    endif()
else()
    target_link_libraries(ZealPlayer PRIVATE ${CMAKE_DL_LIBS})
    set_target_properties(ZealPlayer PROPERTIES
        BUILD_RPATH "$ORIGIN"
        INSTALL_RPATH "$ORIGIN"
    )
endif()
if(MSVC)
    target_compile_options(ZealPlayer PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(ZealPlayer PRIVATE -Wall -Wextra)
endif()
set_target_properties(ZealPlayer PROPERTIES
    FOLDER "Runtime"
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:ZealPlayer>"
)
source_group("Source Files" FILES ${ZEAL_PLAYER_SOURCES})
source_group("Header Files" FILES ${ZEAL_PLAYER_HEADERS})

add_custom_command(TARGET ZealPlayer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/ZealEditor/Shaders"
        "$<TARGET_FILE_DIR:ZealPlayer>/Shaders"
    COMMENT "Copying shaders for ZealPlayer..."
)
if(WIN32)
    add_custom_command(TARGET ZealPlayer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/ZealEditor/glew32.dll"
            "$<TARGET_FILE_DIR:ZealPlayer>/glew32.dll"
        COMMENT "Copying glew32.dll for ZealPlayer..."
    )
endif()

# ------------------------------------------------------------------------------
# ZealEditor (Main 3D Editor Application)
# ------------------------------------------------------------------------------
file(GLOB_RECURSE ZEAL_EDITOR_SCRIPTS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/ZealEditor/Scripts/*.cpp"
)

set(ZEAL_EDITOR_SOURCES
    ZealEditor/ActionRegistry.cpp
    ZealEditor/ActionRegistryUI.cpp
    ZealEditor/AssetField.cpp
    ZealEditor/AssetOperations.cpp
    ZealEditor/CollabClient.cpp
    ZealEditor/CollabCommand.cpp
    ZealEditor/CollabFrame.cpp
    ZealEditor/CollabPeerBridge.cpp
    ZealEditor/CollabServer.cpp
    ZealEditor/ComponentInspectorDrawer.cpp
    ZealEditor/EditCommand.cpp
    ZealEditor/Editor.cpp
    ZealEditor/EditorCsg.cpp
    ZealEditor/EditorSelection.cpp
    ZealEditor/GamePackager.cpp
    ZealEditor/Panels/AnimationPanel.cpp
    ZealEditor/Panels/AnimationControls.cpp
    ZealEditor/Panels/AnimationTimeline.cpp
    ZealEditor/Panels/AnimationGraphEditor.cpp
    ZealEditor/Panels/AnimationPreview.cpp
    ZealEditor/Panels/BuildGameDialog.cpp
    ZealEditor/Panels/ConsolePanel.cpp
    ZealEditor/Panels/CsgInspector.cpp
    ZealEditor/Panels/CsgViewportTools.cpp
    ZealEditor/Panels/HierarchyPanel.cpp
    ZealEditor/Panels/HistoryPanel.cpp
    ZealEditor/Panels/ImpostorInspector.cpp
    ZealEditor/Panels/InspectorComponents.cpp
    ZealEditor/Panels/InspectorPanel.cpp
    ZealEditor/Panels/MaterialsInspector.cpp
    ZealEditor/Panels/PrefabInspector.cpp
    ZealEditor/Panels/ProfilerPanel.cpp
    ZealEditor/Panels/ProjectPanel.cpp
    ZealEditor/Panels/SceneSettingsPanel.cpp
    ZealEditor/Panels/ViewportPanel.cpp
    ZealEditor/LightManager.cpp
    ZealEditor/Project.cpp
    ZealEditor/ScriptInspector.cpp
    ZealEditor/Source.cpp
    ZealEditor/UIEditorActions.cpp
    ${ZEAL_EDITOR_SCRIPTS}
)

set(ZEAL_EDITOR_HEADERS
    ZealEditor/ActionRegistry.h
    ZealEditor/ActionRegistryUI.h
    ZealEditor/AssetField.h
    ZealEditor/AssetOperations.h
    ZealEditor/ToastManager.h
    ZealEditor/CollabClient.h
    ZealEditor/CollabCommand.h
    ZealEditor/CollabFrame.h
    ZealEditor/CollabPeerBridge.h
    ZealEditor/CollabServer.h
    ZealEditor/ComponentInspectorDrawer.h
    ZealEditor/EditCommand.h
    ZealEditor/Editor.h
    ZealEditor/EditorPreferences.h
    ZealEditor/EditorProfiler.h
    ZealEditor/EditorSelection.h
    ZealEditor/GamePackager.h
    ZealEditor/Panels/BuildGameDialog.h
    ZealEditor/Panels/EditorPanel.h
    ZealEditor/Panels/EditorPanelHelpers.h
    ZealEditor/LightManager.h
    ZealEditor/Project.h
    ZealEditor/RebelUI.h
    ZealEditor/ScriptInspector.h
    ZealEditor/UIEditorActions.h
)

set(ZEAL_EDITOR_SHADERS
    ZealEditor/Shaders/BloomBlur.frag
    ZealEditor/Shaders/BloomExtract.frag
    ZealEditor/Shaders/ClusterBounds.comp
    ZealEditor/Shaders/ClusterCullLights.comp
    ZealEditor/Shaders/Color.glsl
    ZealEditor/Shaders/Decal.frag
    ZealEditor/Shaders/Decal.vert
    ZealEditor/Shaders/DepthNormal.frag
    ZealEditor/Shaders/DepthNormal.vert
    ZealEditor/Shaders/Fullscreen.vert
    ZealEditor/Shaders/GameUI.frag
    ZealEditor/Shaders/GameUI.vert
    ZealEditor/Shaders/GpuCull.comp
    ZealEditor/Shaders/GpuInstance.glsl
    ZealEditor/Shaders/Grid.frag
    ZealEditor/Shaders/Grid.vert
    ZealEditor/Shaders/HiZDownsample.comp
    ZealEditor/Shaders/Impostor.frag
    ZealEditor/Shaders/Impostor.vert
    ZealEditor/Shaders/ImpostorBake.frag
    ZealEditor/Shaders/ImpostorBake.vert
    ZealEditor/Shaders/ImpostorCommon.glsl
    ZealEditor/Shaders/ImpostorShadow.frag
    ZealEditor/Shaders/ImpostorShadow.vert
    ZealEditor/Shaders/Particle.frag
    ZealEditor/Shaders/Particle.vert
    ZealEditor/Shaders/PostProcess.frag
    ZealEditor/Shaders/Scene.frag
    ZealEditor/Shaders/Scene.vert
    ZealEditor/Shaders/ShadowDepth.frag
    ZealEditor/Shaders/ShadowDepth.vert
    ZealEditor/Shaders/Skybox.frag
    ZealEditor/Shaders/Skybox.vert
    ZealEditor/Shaders/SSAO.frag
    ZealEditor/Shaders/SSAOBlur.frag
    ZealEditor/Shaders/StandardPBR.vert
    ZealEditor/Shaders/StandardPBR.frag
    ZealEditor/Shaders/StylizedToon.frag
    ZealEditor/Shaders/Unlit.frag
    ZealEditor/Shaders/ZealCamera.glsl
    ZealEditor/Shaders/ZealFog.glsl
    ZealEditor/Shaders/ZealLighting.glsl
    ZealEditor/Shaders/ZealProbes.glsl
    ZealEditor/Shaders/ZealSkinning.glsl
)

add_executable(ZealEditor
    ${ZEAL_EDITOR_SOURCES}
    ${ZEAL_EDITOR_HEADERS}
    ${ZEAL_EDITOR_SHADERS}
)

set_target_properties(ZealEditor PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:ZealEditor>"
)

target_include_directories(ZealEditor PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/ZealEditor"
    "${ZEAL_DEPS_DIR}/Asio/include"
    "${ZEAL_DEPS_DIR}/GLM/include"
    "${ZEAL_DEPS_DIR}/JSON"
    "${ZEAL_DEPS_DIR}/STB/include"
)

target_compile_definitions(ZealEditor PRIVATE
    JPH_CROSS_PLATFORM_DETERMINISTIC
)

target_link_libraries(ZealEditor PRIVATE
    zeal_player_core
    EngineRuntimeZeal
    zeal_imgui
    zeal_jolt
    zeal_glfw
    zeal_glew
    OpenGL::GL
    Threads::Threads
)

if(WIN32)
    target_compile_definitions(ZealEditor PRIVATE
        _WIN32_WINNT=0x0A00
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
    target_link_libraries(ZealEditor PRIVATE Ws2_32 User32 Gdi32 Shell32)
    set_target_properties(ZealEditor PROPERTIES WIN32_EXECUTABLE TRUE)
    if(MSVC)
        target_link_options(ZealEditor PRIVATE /ENTRY:mainCRTStartup)
    endif()
else()
    target_link_libraries(ZealEditor PRIVATE ${CMAKE_DL_LIBS})
    set_target_properties(ZealEditor PROPERTIES
        BUILD_RPATH "$ORIGIN"
        INSTALL_RPATH "$ORIGIN"
    )
endif()

if(MSVC)
    target_compile_options(ZealEditor PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(ZealEditor PRIVATE -Wall -Wextra)
endif()

source_group("Source Files" FILES ${ZEAL_EDITOR_SOURCES})
source_group("Header Files" FILES ${ZEAL_EDITOR_HEADERS})
source_group("Shaders" FILES ${ZEAL_EDITOR_SHADERS})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/ZealEditor/Scripts" PREFIX "Scripts" FILES ${ZEAL_EDITOR_SCRIPTS})


# ------------------------------------------------------------------------------
# Post-Build Runtime Resource Deployment
# ------------------------------------------------------------------------------
add_custom_command(TARGET ZealEditor POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/ZealEditor/Shaders"
        "$<TARGET_FILE_DIR:ZealEditor>/Shaders"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/ZealEditor/CollabWeb"
        "$<TARGET_FILE_DIR:ZealEditor>/CollabWeb"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/ZealEditor/Assets"
        "$<TARGET_FILE_DIR:ZealEditor>/Assets"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${ZEAL_DEPS_DIR}/JoltPhysics/LICENSE"
        "$<TARGET_FILE_DIR:ZealEditor>/JoltPhysics-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${ZEAL_DEPS_DIR}/cgltf/LICENSE"
        "$<TARGET_FILE_DIR:ZealEditor>/cgltf-LICENSE.txt"
    COMMENT "Copying ZealEditor shaders, CollabWeb, assets, and licenses..."
)

if(WIN32)
    add_custom_command(TARGET ZealEditor POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/ZealEditor/glew32.dll"
            "$<TARGET_FILE_DIR:ZealEditor>/glew32.dll"
        COMMENT "Copying glew32.dll..."
    )
endif()

set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" PROPERTY VS_STARTUP_PROJECT ZealEditor)

# ------------------------------------------------------------------------------
# Optional External Platform Plugins (decoupled from LGPL EngineRuntimeZeal)
# ------------------------------------------------------------------------------
set(ZEAL_STEAMWORKS_SDK_DIR "" CACHE PATH "Optional path to Steamworks SDK (folder containing public/steam/steam_api.h)")

add_library(ZealPlatformSteam SHARED
    Plugins/ZealPlatformSteam/ZealPlatformSteam.cpp
)
target_link_libraries(ZealPlatformSteam PRIVATE EngineRuntimeZeal)
if(ZEAL_STEAMWORKS_SDK_DIR AND EXISTS "${ZEAL_STEAMWORKS_SDK_DIR}/public/steam/steam_api.h")
    target_compile_definitions(ZealPlatformSteam PRIVATE ZEAL_HAS_STEAMWORKS_SDK)
    target_include_directories(ZealPlatformSteam PRIVATE "${ZEAL_STEAMWORKS_SDK_DIR}/public")
    if(WIN32)
        target_link_libraries(ZealPlatformSteam PRIVATE "${ZEAL_STEAMWORKS_SDK_DIR}/redistributable_bin/win64/steam_api64.lib")
    else()
        target_link_libraries(ZealPlatformSteam PRIVATE "${ZEAL_STEAMWORKS_SDK_DIR}/redistributable_bin/linux64/libsteam_api.so")
    endif()
endif()
if(MSVC)
    target_compile_options(ZealPlatformSteam PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(ZealPlatformSteam PRIVATE -Wall -Wextra)
    set_target_properties(ZealPlatformSteam PROPERTIES
        BUILD_RPATH "$ORIGIN"
        INSTALL_RPATH "$ORIGIN"
    )
endif()
set_target_properties(ZealPlatformSteam PROPERTIES FOLDER "Plugins")

# ------------------------------------------------------------------------------
# ZealTests (Independent Headless Unit & Physics Test Suite)
# ------------------------------------------------------------------------------
enable_testing()

set(ZEAL_TESTS_SOURCES
    ZealTests/Main.cpp
    ZealTests/AnimationStudioTests.cpp
    ZealTests/PhysicsTests.cpp
    ZealTests/UITests.cpp
    ZealTests/CollabTests.cpp
    ZealTests/ClothTests.cpp
    ZealTests/CameraRigTests.cpp
    ZealTests/DestructionTests.cpp
    ZealTests/PrefabTests.cpp
    ZealTests/NavMeshTests.cpp
    ZealTests/ImpostorTests.cpp
    ZealTests/GpuCullingTests.cpp
    ZealTests/RenderV2Tests.cpp
    ZealTests/PlayerBuildTests.cpp
    ZealTests/SurvivalTests.cpp
    ZealTests/CsgTests.cpp
    ZealEditor/ActionRegistry.cpp
    ZealEditor/AssetOperations.cpp
    ZealEditor/CollabClient.cpp
    ZealEditor/CollabCommand.cpp
    ZealEditor/CollabFrame.cpp
    ZealEditor/CollabPeerBridge.cpp
    ZealEditor/CollabServer.cpp
    ZealEditor/EditCommand.cpp
    ZealEditor/EditorSelection.cpp
    ZealEditor/GamePackager.cpp
    ZealEditor/LiveScripts.cpp
    ZealEditor/Physics.cpp
    ZealEditor/Project.cpp
)

add_executable(ZealTests ${ZEAL_TESTS_SOURCES})

target_include_directories(ZealTests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/ZealEditor"
    "${ZEAL_DEPS_DIR}/Asio/include"
    "${ZEAL_DEPS_DIR}/GLM/include"
    "${ZEAL_DEPS_DIR}/JSON"
    "${ZEAL_DEPS_DIR}/STB/include"
)

target_compile_definitions(ZealTests PRIVATE
    JPH_CROSS_PLATFORM_DETERMINISTIC
)

target_link_libraries(ZealTests PRIVATE
    EngineRuntimeZeal
    zeal_jolt
    zeal_glew
    OpenGL::GL
    Threads::Threads
)

if(WIN32)
    target_compile_definitions(ZealTests PRIVATE
        _WIN32_WINNT=0x0A00
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CONSOLE
    )
    target_link_libraries(ZealTests PRIVATE Ws2_32 Shell32 User32 Gdi32)
    add_custom_command(TARGET ZealTests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/ZealEditor/glew32.dll"
            "$<TARGET_FILE_DIR:ZealTests>/glew32.dll"
    )
else()
    target_link_libraries(ZealTests PRIVATE ${CMAKE_DL_LIBS})
    set_target_properties(ZealTests PROPERTIES
        BUILD_RPATH "$ORIGIN"
        INSTALL_RPATH "$ORIGIN"
    )
endif()

add_custom_command(TARGET ZealTests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/ZealEditor/Shaders"
        "$<TARGET_FILE_DIR:ZealTests>/Shaders"
    COMMENT "Copying shaders for ZealTests..."
)

if(MSVC)
    target_compile_options(ZealTests PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(ZealTests PRIVATE -Wall -Wextra)
endif()

set_target_properties(ZealTests PROPERTIES
    FOLDER "Tests"
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:ZealTests>"
)
add_dependencies(ZealTests ZealPlatformSteam)

add_test(NAME ZealTests COMMAND ZealTests)
