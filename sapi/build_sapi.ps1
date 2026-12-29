# Gera build\rose-sapi-<versão>.zip: DLLs de 64 e 32 bits, dados e instaladores.
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot)
$ver = (Select-String nvda\addon\manifest.ini -Pattern '^version\s*=\s*(.+)$').Matches[0].Groups[1].Value.Trim()
$out = 'build\sapi'
if (Test-Path $out) { Remove-Item -Recurse -Force $out }

function Invoke-Cargo {
    # o cargo escreve o progresso no stderr: no PowerShell 5.1 com Stop isso vira exceção
    $ErrorActionPreference = 'Continue'
    & cargo @args 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE) { throw "cargo $($args -join ' ') falhou ($LASTEXITCODE)" }
}

# crate sapi/: rose_sapi.c (servidor COM) + motor em Rust numa DLL só, CRT estática.
# Precisa do Visual Studio Build Tools (cl.exe) e: rustup target add i686-pc-windows-msvc
foreach ($t in @(@('x86_64-pc-windows-msvc', 'x64'), @('i686-pc-windows-msvc', 'x86'))) {
    New-Item -ItemType Directory -Force "$out\$($t[1])" | Out-Null
    Invoke-Cargo build --release -p rose-sapi --target $t[0]
    Copy-Item "target\$($t[0])\release\rose_sapi.dll" "$out\$($t[1])\"
}
# dados públicos (sem os pulsos tirados de gravações, que ficam só na máquina)
foreach ($lang in 'pt-BR', 'en-US') {
    New-Item -ItemType Directory -Force "$out\data\$lang\voices" | Out-Null
    Copy-Item "data\$lang\*.txt" "$out\data\$lang\" -Exclude 'pulso-*'
    Copy-Item "data\$lang\voices\*.txt" "$out\data\$lang\voices\" -Exclude '*_pulso.txt', '*_real.txt'
}
Copy-Item sapi\instalar.cmd, sapi\desinstalar.cmd $out
$zip = "build\rose-sapi-$ver.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path "$out\*" -DestinationPath $zip
Write-Host "ok: $zip"