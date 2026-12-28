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

$src = Get-ChildItem src\*.c | ForEach-Object { $_.FullName }
$flags = @('-std=c99', '-O2', '-Wall', '-Wno-unused-parameter', '-Iinclude', '-shared', '-DROSE_BUILD_DLL')
& zig cc -target x86_64-windows-gnu @flags @src -o (Join-Path $drv 'rose.dll')
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& zig cc -target x86-windows-gnu @flags @src -o (Join-Path $drv 'rose32.dll')
if ($LASTEXITCODE) { exit $LASTEXITCODE }
Get-ChildItem $drv -Include *.pdb, *.lib, *.exp -Recurse | Remove-Item -Force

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
