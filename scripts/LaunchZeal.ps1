# LaunchZeal.ps1 - Lanzador inteligente para Zeal Engine
# Play detects native C++ tools when scripts need compilation.


param(
    [string]$Configuration = "Release"
)

$ErrorActionPreference = "Stop"
$root = (Get-Item $PSScriptRoot).Parent.FullName

Write-Host "=========================================" -ForegroundColor Red
Write-Host "         ZEAL ENGINE LAUNCHER            " -ForegroundColor White
Write-Host "=========================================" -ForegroundColor Red

# 3. Localizar el ejecutable del Editor (CMake build/vs2022/bin o solucion legacy x64)
$alt = if ($Configuration -eq "Release") { "Debug" } else { "Release" }
$candidates = @(
    @{ Path = (Join-Path $root "build\vs2022\bin\$Configuration\ZealEditor.exe"); Config = $Configuration },
    @{ Path = (Join-Path $root "x64\$Configuration\ZealEditor.exe"); Config = $Configuration },
    @{ Path = (Join-Path $root "build\vs2022\bin\$alt\ZealEditor.exe"); Config = $alt },
    @{ Path = (Join-Path $root "x64\$alt\ZealEditor.exe"); Config = $alt }
)
$exe = $null
foreach ($candidate in $candidates) {
    if (Test-Path $candidate.Path) {
        $exe = $candidate.Path
        $Configuration = $candidate.Config
        break
    }
}

if (-not $exe) {
    Write-Host "[ERROR] No se encontro ZealEditor.exe en build\vs2022\bin ni en x64." -ForegroundColor Red
    Write-Host "Compila con: cmake --preset windows-vs2022 && cmake --build --preset windows-vs2022-release" -ForegroundColor Yellow
    exit 1
}

Write-Host "[2/3] Configurando directorio de trabajo..." -ForegroundColor Gray
$runDir = (Get-Item $exe).DirectoryName

Write-Host "[3/3] Iniciando Zeal Engine ($Configuration)..." -ForegroundColor Green
Start-Process -FilePath $exe -WorkingDirectory $runDir
