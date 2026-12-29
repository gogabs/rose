# Compila o Rose com o cargo (Rust).
#   .\build.ps1          -> build\rose.exe e build\rose.dll
#   .\build.ps1 -Debug   -> sem otimização
param([switch]$Debug)

$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
New-Item -ItemType Directory -Force build | Out-Null

function Invoke-Cargo {
    # o cargo escreve o progresso no stderr: no PowerShell 5.1 com Stop isso vira exceção
    $ErrorActionPreference = 'Continue'
    & cargo @args 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE) { throw "cargo $($args -join ' ') falhou ($LASTEXITCODE)" }
}

$prof = if ($Debug) { 'debug' } else { 'release' }
$cargoArgs = @('build', '-p', 'rose', '-p', 'rose-cli')
if (-not $Debug) { $cargoArgs += '--release' }
Invoke-Cargo @cargoArgs

Copy-Item "target\$prof\rose.exe", "target\$prof\rose.dll" build\
Write-Host 'ok: build\rose.exe, build\rose.dll'
