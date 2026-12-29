# Abre o OBS oficial em modo portatil com o plugin e fala com ele pelo named pipe.
# Uso: powershell -File tests\windows.ps1  (depois de build.ps1)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$obs = Join-Path $root 'build\obs'
$info = Join-Path $root 'build\bridge.json'
Remove-Item $info -ErrorAction Ignore
New-Item -ItemType File -Force "$obs\portable_mode.txt" | Out-Null
$plug = "$obs\plugins\celebra-bridge"
New-Item -ItemType Directory -Force $plug | Out-Null
Copy-Item "$root\build\celebra-bridge.dll" $plug -Force
$cfg = "$obs\config\obs-studio"
New-Item -ItemType Directory -Force "$cfg\basic\profiles\T", "$cfg\basic\scenes" | Out-Null
# Sem assistente de primeira execucao
$g = "[General]`nFirstRun=true`nLastVersion=553648131`nInfoIncrement=99`n[Basic]`nProfile=T`nProfileDir=T`nConfigOnNewProfile=false`n"
Set-Content "$cfg\global.ini" $g; Set-Content "$cfg\user.ini" $g
Set-Content "$cfg\basic\profiles\T\basic.ini" "[General]`nName=T`n[Video]`nBaseCX=1280`nBaseCY=720`nOutputCX=1280`nOutputCY=720`nFPSCommon=30`n"
$env:CELEBRA_BRIDGE_FILE = $info
$p = Start-Process "$obs\bin\64bit\obs64.exe" '--portable --multi --minimize-to-tray --disable-updater --disable-shutdown-check' -WorkingDirectory "$obs\bin\64bit" -PassThru
try {
    foreach ($i in 1..60) { if ((Test-Path $info) -or $p.HasExited) { break }; Start-Sleep 1 }
    if (-not (Test-Path $info)) { throw 'o plugin nao abriu o canal' }
    $acl = (Get-Acl $info).Access
    if (@($acl).Count -ne 1) { throw "o arquivo do canal deveria ter uma unica permissao: $($acl | Out-String)" }
    $d = Get-Content $info -Raw | ConvertFrom-Json
    function Connect($token) {
        $script:pipe = [IO.Pipes.NamedPipeClientStream]::new('.', $d.address.Substring(9), 'InOut')
        $pipe.Connect(5000)
        $script:r = [IO.StreamReader]::new($pipe); $script:w = [IO.StreamWriter]::new($pipe); $w.AutoFlush = $true
        Send @{ token = $token }
    }
    function Send($o) { $w.WriteLine(($o | ConvertTo-Json -Depth 8 -Compress)); $r.ReadLine() | ConvertFrom-Json }
    if ((Connect 'errado').error -ne 'unauthorized') { throw 'token errado foi aceito' }
    $pipe.Dispose()
    if (-not (Connect $d.token).ok) { throw 'token certo foi recusado' }
    $h = Send @{ id = 1; cmd = 'hello' }
    $h.data | ConvertTo-Json -Depth 5 | Write-Host
    if ($h.data.obs_version -notlike '33.*') { throw 'versao inesperada' }
    $f = Send @{ id = 2; cmd = 'format.apply'; config = @{ id = 'vertical'; width = 360; height = 640; items = @() } }
    if (-not $f.ok) { throw "formato recusado: $($f.error)" }
    $v = Send @{ id = 3; cmd = 'preview'; target = 'vertical'; width = 180 }
    if ($v.data.height -ne 320) { throw 'previa errada' }
    $pipe.Dispose()
    # Encerramento normal: o arquivo some e o processo sai sozinho.
    $null = $p.CloseMainWindow()
    if (-not $p.WaitForExit(20000)) { Write-Host 'aviso: a janela nao fechou sem interacao' } elseif (Test-Path $info) { throw 'o arquivo do canal sobrou' }
    Write-Host 'TUDO CERTO'
} finally {
    if (-not $p.HasExited) { $p.Kill() }
    Get-ChildItem "$cfg\logs" -ErrorAction Ignore | ForEach-Object { Get-Content $_.FullName | Select-String 'celebra|error|leaks' }
}
