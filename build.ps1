# Compila o plugin para Windows x64 com o MSVC. Baixa o OBS oficial e os cabecalhos da mesma versao, com
# conferencia de integridade. Resultado: build\pacote\celebra-bridge\...
$ErrorActionPreference = 'Stop'
$obsVersion = '33.0.3'
$obsSha256 = '18a68c325adbda6f6082d5281021a8d1e35a6432842800618e8690b71925c107'
$obsCommit = 'f2aa9ce69caa7239ef26660b5889de4f53d9880e'
$root = $PSScriptRoot
$out = Join-Path $root 'build'
New-Item -ItemType Directory -Force $out | Out-Null

function Run($exe) {
    & $exe @args
    if ($LASTEXITCODE -ne 0) { throw "$exe falhou com o codigo $LASTEXITCODE" }
}

# Ambiente do MSVC
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Instale as Build Tools do Visual Studio com C++ x64.' }
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] }
}

$obs = Join-Path $out 'obs'
if (-not (Test-Path "$obs\bin\64bit\obs.dll")) {
    $zip = Join-Path $out 'obs.zip'
    $url = "https://github.com/obsproject/obs-studio/releases/download/$obsVersion/OBS-Studio-$obsVersion-Windows-x64.zip"
    Run curl.exe -fsSL --retry 3 -o $zip $url
    if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne $obsSha256) { throw 'O pacote do OBS nao confere.' }
    Expand-Archive $zip $obs -Force
}
$src = Join-Path $out 'obs-src'
if (-not (Test-Path "$src\libobs\obs.h")) {
    Run git init -q $src
    Run git -C $src sparse-checkout set libobs frontend/api deps/w32-pthreads
    Run git -C $src fetch -q --depth 1 https://github.com/obsproject/obs-studio $obsCommit
    Run git -C $src checkout -q FETCH_HEAD
}

# Bibliotecas de importacao, a partir das DLLs oficiais
foreach ($d in 'obs', 'obs-frontend-api', 'w32-pthreads') {
    $names = & dumpbin /nologo /exports "$obs\bin\64bit\$d.dll" |
        ForEach-Object { if ($_ -match '^\s+\d+\s+[0-9A-F]+\s+[0-9A-F]{8}\s+(\S+)') { $Matches[1] } }
    if (-not $names) { throw "Nao foi possivel ler os simbolos de $d.dll" }
    @("LIBRARY $d.dll", 'EXPORTS') + $names | Set-Content "$out\$d.def" -Encoding ascii
    Run lib /nologo /machine:x64 "/def:$out\$d.def" "/out:$out\$d.lib"
}

New-Item -ItemType Directory -Force "$out\config", "$out\obj" | Out-Null
Set-Content "$out\config\obsconfig.h" "#pragma once`n#define OBS_DATA_PATH `"../../data`"`n#define OBS_PLUGIN_PATH `"../../obs-plugins/64bit`"`n#define OBS_PLUGIN_DESTINATION `"obs-plugins/64bit`"" -Encoding ascii
$files = Get-ChildItem "$root\src" -Recurse -Filter *.c | ForEach-Object FullName
Run cl /nologo /LD /MD /O2 /W3 /WX /std:c11 /utf-8 /Zi /guard:cf /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS `
    "/I$src\libobs" "/I$src\frontend\api" "/I$src\deps\w32-pthreads" "/I$out\config" "/I$root\src" `
    "/Fo$out\obj\" "/Fd$out\celebra-bridge.pdb" @files `
    /link /DEBUG /OPT:REF /OPT:ICF /guard:cf "/OUT:$out\celebra-bridge.dll" "/IMPLIB:$out\celebra-bridge.lib" `
    "$out\obs.lib" "$out\obs-frontend-api.lib" "$out\w32-pthreads.lib" bcrypt.lib advapi32.lib

# Estrutura aceita pelo OBS 33 em %ProgramData%\obs-studio\plugins
$pack = Join-Path $out 'pacote\celebra-bridge'
New-Item -ItemType Directory -Force "$pack\bin\64bit" | Out-Null
Copy-Item "$out\celebra-bridge.dll" "$pack\bin\64bit"
Copy-Item "$root\LICENSE" $pack
Write-Host "Pronto: $pack"
