# Gera build\rose-sapi-<versão>.zip: DLLs de 64 e 32 bits, dados e instaladores.
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot)
$ver = (Select-String nvda\addon\manifest.ini -Pattern '^version\s*=\s*(.+)$').Matches[0].Groups[1].Value.Trim()
$src = Get-ChildItem src\*.c | ForEach-Object { $_.FullName }
$out = 'build\sapi'
if (Test-Path $out) { Remove-Item -Recurse -Force $out }
foreach ($t in @(@('x86_64-windows-gnu', 'x64'), @('x86-windows-gnu', 'x86'))) {
    New-Item -ItemType Directory -Force "$out\$($t[1])" | Out-Null
    & zig cc -target $t[0] -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Iinclude -shared @src sapi\rose_sapi.c sapi\rose_sapi.def -o "$out\$($t[1])\rose_sapi.dll" -lole32 -ladvapi32 -luuid
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    Remove-Item "$out\$($t[1])\*" -Include *.lib, *.pdb -ErrorAction SilentlyContinue
}
# dados públicos (sem os pulsos tirados de gravações, que ficam só na máquina)
New-Item -ItemType Directory -Force "$out\data\pt-BR\voices" | Out-Null
Copy-Item data\pt-BR\*.txt "$out\data\pt-BR\" -Exclude 'pulso-*'
Copy-Item data\pt-BR\voices\*.txt "$out\data\pt-BR\voices\" -Exclude '*_pulso.txt', '*_real.txt'
Copy-Item sapi\instalar.cmd, sapi\desinstalar.cmd $out
$zip = "build\rose-sapi-$ver.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path "$out\*" -DestinationPath $zip
Write-Host "ok: $zip"