$ErrorActionPreference='Stop'
$projectRoot=Split-Path -Parent $PSScriptRoot
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
if(!(Test-Path -LiteralPath $vswhere)){throw 'Se necesita Visual Studio 2022 con desarrollo de escritorio C++.'}
$installation=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$cmake=Join-Path $installation 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
if(!(Test-Path -LiteralPath $cmake)){throw 'Instala las herramientas CMake de Visual Studio.'}
$source=Join-Path $projectRoot 'Dependencies\GLFW\source\glfw-3.3.9'
$output=Join-Path $projectRoot 'x64\GLFW'
& $cmake -S $source -B $output -G 'Visual Studio 17 2022' -A x64 -DGLFW_BUILD_EXAMPLES=OFF -DGLFW_BUILD_TESTS=OFF -DGLFW_BUILD_DOCS=OFF -DGLFW_INSTALL=OFF -DUSE_MSVC_RUNTIME_LIBRARY_DLL=ON
if($LASTEXITCODE -ne 0){throw 'No se pudo configurar GLFW.'}
& $cmake --build $output --config Debug
if($LASTEXITCODE -ne 0){throw 'No se pudo compilar GLFW.'}
$destination=Join-Path $projectRoot 'Dependencies\GLFW\lib-vc2022-debug'
New-Item -ItemType Directory -Force $destination | Out-Null
Copy-Item -LiteralPath (Join-Path $output 'src\Debug\glfw3.lib') -Destination (Join-Path $destination 'glfw3.lib')
Write-Output 'GLFW Debug regenerado correctamente.'
