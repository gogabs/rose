# Compila o Rose com zig cc (ou outro compilador C via $env:CC).
#   .\build.ps1          -> build\rose.exe e build\rose.dll
param([switch]$Debug)

$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
New-Item -ItemType Directory -Force build | Out-Null

$cc = if ($env:CC) { $env:CC } else { 'zig cc' }
$opt = if ($Debug) { '-O0', '-g' } else { '-O2' }
$src = Get-ChildItem src\*.c | ForEach-Object { $_.FullName }
$flags = @('-std=c99', '-Wall', '-Wextra', '-Wno-unused-parameter', '-Iinclude') + $opt

$ccParts = $cc -split ' '
$exe = $ccParts[0]
$pre = @($ccParts | Select-Object -Skip 1)

& $exe @pre @flags @src cli\rose_cli.c -o build\rose.exe -lshell32 -lwinmm
if ($LASTEXITCODE) { exit $LASTEXITCODE }

& $exe @pre @flags -shared -DROSE_BUILD_DLL @src -o build\rose.dll
if ($LASTEXITCODE) { exit $LASTEXITCODE }

Write-Host 'ok: build\rose.exe, build\rose.dll'

