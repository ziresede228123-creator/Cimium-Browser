# cimium v0.1.0 — локальная сборка exe под Windows
# Запуск из корня репозитория:
#   powershell -ExecutionPolicy Bypass -File .\build.ps1
#   powershell -ExecutionPolicy Bypass -File .\build.ps1 -Arch Win32
param(
    [ValidateSet("x64", "Win32", "ARM64")]
    [string]$Arch = "x64",
    [string]$Configuration = "Release"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
Push-Location $root
try {
    if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
        throw "CMake не найден в PATH. Установите CMake 3.21+ или запустите из 'Developer PowerShell for VS 2022'."
    }

    Write-Host "== Конфигурация ($Arch, $Configuration) ==" -ForegroundColor Cyan
    cmake -S . -B build -G "Visual Studio 17 2022" -A $Arch -DCMAKE_BUILD_TYPE=$Configuration
    if ($LASTEXITCODE -ne 0) { throw "CMake configure завершился с ошибкой" }

    Write-Host "== Сборка ==" -ForegroundColor Cyan
    cmake --build build --config $Configuration --parallel
    if ($LASTEXITCODE -ne 0) { throw "Сборка завершилась с ошибкой" }

    $exe = Get-ChildItem build\bin -Filter cimium.exe -Recurse | Select-Object -First 1
    if (-not $exe) { throw "cimium.exe не найден в build\bin" }

    Write-Host ""
    Write-Host "Готово: $($exe.FullName)" -ForegroundColor Green
    Write-Host "Размер: $([math]::Round($exe.Length / 1MB, 2)) МБ"
    Write-Host "Для запуска нужен Microsoft Edge WebView2 Evergreen Runtime (обычно уже стоит вместе с Edge)."
} finally {
    Pop-Location
}
