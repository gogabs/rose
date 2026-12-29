# Monta o complemento do NVDA: build\rose-<versão>.nvda-addon
#   DLL de 64 bits (NVDA 2026.1 em diante) e de 32 bits (NVDA anteriores),
#   driver em nvda\addon e os dados de data\pt-BR e data\en-US.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root

$stage = Join-Path $root 'build\addon'
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
Copy-Item -Recurse nvda\addon $stage
$drv = Join-Path $stage 'synthDrivers\rose'
Get-ChildItem $drv -Recurse -Include __pycache__ | Remove-Item -Recurse -Force

function Invoke-Cargo {
    # o cargo escreve o progresso no stderr: no PowerShell 5.1 com Stop isso vira exceção
    $ErrorActionPreference = 'Continue'
    & cargo @args 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE) { throw "cargo $($args -join ' ') falhou ($LASTEXITCODE)" }
}
# motor em Rust: x86_64 e i686 (rustup target add i686-pc-windows-msvc), CRT estática
foreach ($t in @(@('x86_64-pc-windows-msvc', 'rose.dll'), @('i686-pc-windows-msvc', 'rose32.dll'))) {
    Invoke-Cargo build --release -p rose --lib --target $t[0]
    Copy-Item "target\$($t[0])\release\rose.dll" (Join-Path $drv $t[1])
}

New-Item -ItemType Directory -Force (Join-Path $drv 'data') | Out-Null
foreach ($lang in 'pt-BR', 'en-US') {
    Copy-Item -Recurse data\$lang (Join-Path $drv "data\$lang")
}
# pulso da gravação (privado, fora do Git) não vai no pacote
Get-ChildItem (Join-Path $drv 'data') -Recurse -Include 'pulso-*.txt', '*_pulso.txt', '*_real.txt' | Remove-Item -Force

$ver = (Select-String nvda\addon\manifest.ini -Pattern '^version\s*=\s*(.+)$').Matches[0].Groups[1].Value.Trim()
$out = Join-Path $root "build\rose-$ver.nvda-addon"
if (Test-Path $out) { Remove-Item $out }
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($stage, $out)
Write-Host "ok: $out"
