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

# 3. Localizar el ejecutable del Editor
$exe = Join-Path $root "x64\$Configuration\MyFirstOpenGL.exe"

if (-not (Test-Path $exe)) {
    # Intentar buscar en Release o Debug alternativo
    $alt = if ($Configuration -eq "Release") { "Debug" } else { "Release" }
    $altExe = Join-Path $root "x64\$alt\MyFirstOpenGL.exe"
    if (Test-Path $altExe) {
        $exe = $altExe
        $Configuration = $alt
    }
}

if (-not (Test-Path $exe)) {
    Write-Host "[ERROR] No se encontro el ejecutable en: $exe" -ForegroundColor Red
    Write-Host "Compila la solucion MyFirstOpenGL.sln en Visual Studio primero." -ForegroundColor Yellow
    exit 1
}

Write-Host "[2/3] Configurando directorio de trabajo..." -ForegroundColor Gray
$runDir = (Get-Item $exe).DirectoryName

Write-Host "[3/3] Iniciando Zeal Engine ($Configuration)..." -ForegroundColor Green
Start-Process -FilePath $exe -WorkingDirectory $runDir
