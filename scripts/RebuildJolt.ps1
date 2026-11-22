param([ValidateSet('Release','Debug')][string]$Configuration='Release')
$ErrorActionPreference='Stop'
$projectRoot=Split-Path -Parent $PSScriptRoot
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$installation=& $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild -property installationPath
$cmake=Join-Path $installation 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$build=Join-Path $projectRoot 'x64\JoltBuild'
& $cmake -S (Join-Path $projectRoot 'Dependencies\JoltPhysics\Build') -B $build -G 'Visual Studio 17 2022' -A x64 -DTARGET_UNIT_TESTS=OFF -DTARGET_HELLO_WORLD=OFF -DTARGET_PERFORMANCE_TEST=OFF -DTARGET_SAMPLES=OFF -DTARGET_VIEWER=OFF -DUSE_STATIC_MSVC_RUNTIME_LIBRARY=OFF -DINTERPROCEDURAL_OPTIMIZATION=OFF -DDEBUG_RENDERER_IN_DEBUG_AND_RELEASE=OFF -DPROFILER_IN_DEBUG_AND_RELEASE=OFF -DENABLE_OBJECT_STREAM=OFF -DFLOATING_POINT_EXCEPTIONS_ENABLED=OFF -DCROSS_PLATFORM_DETERMINISTIC=ON -DUSE_SSE4_1=OFF -DUSE_SSE4_2=OFF -DUSE_AVX=OFF -DUSE_AVX2=OFF -DUSE_AVX512=OFF -DUSE_LZCNT=OFF -DUSE_TZCNT=OFF -DUSE_F16C=OFF -DUSE_FMADD=OFF
if($LASTEXITCODE -ne 0){throw 'No se pudo configurar Jolt.'}
& $cmake --build $build --config $Configuration --target Jolt --parallel 5
if($LASTEXITCODE -ne 0){throw 'No se pudo compilar Jolt.'}
$destination=Join-Path $projectRoot ('Dependencies\JoltPhysics\lib\'+$Configuration)
New-Item -ItemType Directory -Path $destination -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $build ($Configuration+'\Jolt.lib')) -Destination $destination -Force