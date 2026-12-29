# Gera build\rose-<versão>.apk sem Gradle: NDK (clang) para o motor, aapt2,
# javac, d8, zipalign e apksigner do Android SDK.
#
#   $env:ANDROID_HOME = 'C:\caminho\do\sdk'   (ou android\sdk dentro do repo)
#   .\android\build_apk.ps1
#
# Precisa no SDK: platforms;android-35, build-tools;35.0.0 e um ndk.
# Versão: a de nvda/addon/manifest.ini (versionCode = maior*10000 + menor*100 + correção).
# Assinatura: $env:ROSE_KEYSTORE / ROSE_KEYSTORE_PASS / ROSE_KEY_ALIAS (chave de release);
# sem elas, a chave de depuração em ~\.android\debug.keystore (criada se faltar).
param([string[]]$Abis = @('arm64-v8a', 'armeabi-v7a', 'x86_64'))

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root

$sdk = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } elseif ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT } else { Join-Path $PSScriptRoot 'sdk' }
if (-not (Test-Path $sdk)) { throw "Android SDK não encontrado ($sdk). Defina ANDROID_HOME." }
$platform = Get-Item "$sdk\platforms\android-35" -ErrorAction SilentlyContinue
if (-not $platform) { $platform = Get-ChildItem "$sdk\platforms" -Directory | Sort-Object Name | Select-Object -Last 1 }
$bt = Get-ChildItem "$sdk\build-tools" -Directory | Where-Object Name -NotMatch 'rc' | Sort-Object { [version]$_.Name } | Select-Object -Last 1
$ndk = Get-ChildItem "$sdk\ndk" -Directory | Sort-Object { [version]$_.Name } | Select-Object -Last 1
if (-not $platform -or -not $bt -or -not $ndk) { throw 'faltam platforms, build-tools ou ndk no SDK' }
$androidJar = Join-Path $platform.FullName 'android.jar'
$tc = Join-Path $ndk.FullName 'toolchains\llvm\prebuilt\windows-x86_64\bin'

$version = (Select-String nvda\addon\manifest.ini -Pattern '^version\s*=\s*(.+)$').Matches[0].Groups[1].Value.Trim()
$vp = @($version.Split('.') | ForEach-Object { [int]$_ }) + @(0, 0, 0)
$versionCode = $vp[0] * 10000 + $vp[1] * 100 + $vp[2]
$out = Join-Path $root 'build\android'
if (Test-Path $out) { Remove-Item -Recurse -Force $out }
New-Item -ItemType Directory -Force "$out\classes", "$out\gen", "$out\lib" | Out-Null

function Invoke-Tool($exe) {
    # avisos no stderr não são erro (no PowerShell 5.1 viram exceção com Stop)
    $ErrorActionPreference = 'Continue'
    & $exe @args 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE) { throw "$exe falhou ($LASTEXITCODE)" }
}

# ---- motor nativo ----
# motor em Rust (biblioteca estática, rustup target add <alvo>) + JNI em C, ligados pelo clang do NDK
$triples = @{ 'arm64-v8a' = 'aarch64-linux-android'; 'armeabi-v7a' = 'armv7a-linux-androideabi';
              'x86_64' = 'x86_64-linux-android'; 'x86' = 'i686-linux-android' }
$rustTargets = @{ 'arm64-v8a' = 'aarch64-linux-android'; 'armeabi-v7a' = 'armv7-linux-androideabi';
                  'x86_64' = 'x86_64-linux-android'; 'x86' = 'i686-linux-android' }
$jni = (Resolve-Path android\jni\rose_jni.c).Path
foreach ($abi in $Abis) {
    New-Item -ItemType Directory -Force "$out\lib\$abi" | Out-Null
    $rt = $rustTargets[$abi]
    Invoke-Tool cargo rustc --release -p rose --lib --crate-type staticlib --target $rt
    $clang = Join-Path $tc "$($triples[$abi])21-clang.cmd"
    Invoke-Tool $clang -std=c99 -O2 -fPIC -shared -Iinclude -Wall -Wno-unused-parameter `
        $jni "target\$rt\release\librose.a" -o "$out\lib\$abi\librose.so" -llog -ldl -lm `
        '-Wl,--gc-sections' '-Wl,--exclude-libs,ALL' '-Wl,-z,max-page-size=16384' '-Wl,--build-id=sha1' -s
    Write-Host "ok: lib/$abi/librose.so"
}

# ---- dados (sem os arquivos derivados da gravação, que não são públicos) ----
# lista explícita de (arquivo de origem, nome no APK), sem cópia intermediária
$assets = @()
foreach ($lang in 'pt-BR', 'en-US') {
    $base = (Resolve-Path (Join-Path $root "data\$lang")).Path
    foreach ($f in Get-ChildItem -LiteralPath $base -Recurse -File) {
        if ($f.Name -like 'pulso-*' -or $f.Name -like '*_pulso.txt' -or $f.Name -like '*_real.txt') { continue }
        $assets += ,@($f.FullName, ('assets/data/' + $lang + '/' + $f.FullName.Substring($base.Length + 1).Replace('\', '/')))
    }
}
Write-Host "dados: $($assets.Count) arquivos"
if ($assets.Count -lt 20) { throw "poucos arquivos de dados ($($assets.Count))" }

# ---- recursos e manifesto ----
$aapt2 = Join-Path $bt.FullName 'aapt2.exe'
Invoke-Tool $aapt2 compile --dir android\res -o "$out\res.zip"
Invoke-Tool $aapt2 link -I $androidJar --manifest android\AndroidManifest.xml `
    --java "$out\gen" -o "$out\base.apk" "$out\res.zip" --min-sdk-version 21 --target-sdk-version 35 `
    --version-code $versionCode --version-name $version

# ---- Java ----
$java = @(Get-ChildItem android\src -Recurse -Filter *.java | ForEach-Object FullName) +
        @(Get-ChildItem "$out\gen" -Recurse -Filter *.java | ForEach-Object FullName)
Invoke-Tool javac -encoding UTF-8 -source 8 -target 8 '-Xlint:-options' -bootclasspath $androidJar `
    -d "$out\classes" @java
$classes = Get-ChildItem "$out\classes" -Recurse -Filter *.class | ForEach-Object FullName
Invoke-Tool (Join-Path $bt.FullName 'd8.bat') --release --min-api 21 --lib $androidJar --output $out @classes

# ---- monta o APK ----
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::Open("$out\base.apk", 'Update')
try {
    [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, "$out\classes.dex", 'classes.dex') | Out-Null
    # assets entram aqui, não pelo aapt2 -A: no Windows ele grava "assets/data\pt-BR\..."
    # com barra invertida, e o Android não acha a pasta
    foreach ($a in $assets) {
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $a[0], $a[1]) | Out-Null
    }
    foreach ($abi in $Abis) {
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, "$out\lib\$abi\librose.so", "lib/$abi/librose.so") | Out-Null
    }
} finally { $zip.Dispose() }

Invoke-Tool (Join-Path $bt.FullName 'zipalign.exe') -f -p 4 "$out\base.apk" "$out\aligned.apk"

$ks = $env:ROSE_KEYSTORE; $ksPass = $env:ROSE_KEYSTORE_PASS; $alias = $env:ROSE_KEY_ALIAS
if (-not $ks) { $ks = Join-Path $env:USERPROFILE '.android\debug.keystore'; $ksPass = 'android'; $alias = 'androiddebugkey' }
if (-not $alias) { $alias = 'rose' }
if (-not (Test-Path $ks) -and -not $env:ROSE_KEYSTORE) {
    New-Item -ItemType Directory -Force (Split-Path $ks) | Out-Null
    Invoke-Tool keytool -genkeypair -keystore $ks -storepass android -keypass android -alias androiddebugkey `
        -keyalg RSA -keysize 2048 -validity 10000 -dname 'CN=Android Debug,O=Android,C=US'
}
$apk = Join-Path $root "build\rose-$version.apk"
$env:ROSE_KS_PASS_ = $ksPass   # pelo ambiente, para a senha não aparecer na linha de comando
Invoke-Tool (Join-Path $bt.FullName 'apksigner.bat') sign --ks $ks --ks-key-alias $alias --ks-pass env:ROSE_KS_PASS_ `
    --key-pass env:ROSE_KS_PASS_ --out $apk "$out\aligned.apk"
# confere o APK final: sem os dados o app não fala (aconteceu na 0.7.0)
$z = [IO.Compression.ZipFile]::OpenRead($apk)
try {
    $names = @($z.Entries | ForEach-Object FullName)
} finally { $z.Dispose() }
$need = @('classes.dex') + ($Abis | ForEach-Object { "lib/$_/librose.so" }) + ($assets | ForEach-Object { $_[1] })
$miss = @($need | Where-Object { $names -notcontains $_ })
if ($miss.Count) { throw "faltam no APK: $($miss -join ', ')" }
Write-Host "ok: $apk ($($names.Count) arquivos, $($assets.Count) de dados)"
