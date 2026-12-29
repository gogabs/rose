# Compila o módulo do Speech Dispatcher para Linux x86_64 a partir do Windows:
# motor em Rust (biblioteca estática) + sd_rose.c, ligados pelo zig cc.
#   .\speechd\build_linux.ps1   -> build\linux\sd_rose e build\linux\rose
# Precisa: rustup target add x86_64-unknown-linux-gnu, e o zig no PATH.
# No próprio Linux, use o Makefile (make && sudo make install).
param([string]$DataDir = '/usr/share/rose/pt-BR')

$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot)
$t = 'x86_64-unknown-linux-gnu'
$out = 'build\linux'
New-Item -ItemType Directory -Force $out | Out-Null

function Invoke-Tool($exe) {
    $ErrorActionPreference = 'Continue'
    & $exe @args 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE) { throw "$exe falhou ($LASTEXITCODE)" }
}

Invoke-Tool cargo rustc --release -p rose --lib --crate-type staticlib --target $t
# glibc 2.17: roda em qualquer distribuição dos últimos dez anos
Invoke-Tool zig cc -target x86_64-linux-gnu.2.17 -std=c99 -O2 -Iinclude "-DROSE_DATADIR=\`"$DataDir\`"" `
    speechd\sd_rose.c "target\$t\release\librose.a" -o "$out\sd_rose" -lunwind -lpthread -ldl -lm
Write-Host "ok: $out\sd_rose"
