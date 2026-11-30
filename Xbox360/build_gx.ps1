# Compila o nucleo GX e o back end Xenos do port do Super Mario Sunshine 360 (Source\thirdparty\sms_gx, MIT; copia
# do LuigisMansion-X360) e a cola do Strikers (Source\xenon\gx) em Builds\obj\gx.
# Os cabecalhos do SDK (dolphin/gx.h, os.h, types.h) sao os do Strikers (Builds\stage\include): as assinaturas da API GX
# ficam iguais as que o jogo compila.
#   powershell -ExecutionPolicy Bypass -File Xbox360\build_gx.ps1 [-Only xe_gx_render] [-Errors 40]
# -Trace: /Gh /GH, rastro de entradas e saidas de funcao (Source\xenon\platform\xe_trace.cpp, STR_TRACE_THREAD=gx).
param([string]$Only, [int]$Errors = 40, [switch]$Trace)
$ErrorActionPreference = 'Stop'
$X = $env:XEDK
if (-not $X) { throw 'XEDK nao definido' }
$env:PATH = "$X\bin\win32;$env:PATH"
$env:INCLUDE = "$X\include\xbox"
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$D = Join-Path $root 'Source\thirdparty\sms_gx'
$stage = Join-Path $root 'Builds\stage'
$obj = Join-Path $root 'Builds\obj\gx'
$logs = Join-Path $root 'Builds\logs'
New-Item -ItemType Directory -Force $obj, $logs | Out-Null
$units = @("$D\platform\gx\src\gx_fifo.cpp", "$D\platform\gx\src\gx_api.cpp", "$D\platform\gx\src\gx_vert.cpp",
           "$D\xenon\gx\xe_gx_codec.cpp", "$D\xenon\gx\xe_gx_exec.cpp", "$D\xenon\gx\xe_gx_hlsl.cpp",
           "$D\xenon\gx\xe_gx_queue.cpp", "$D\xenon\gx\xe_gx_render.cpp", "$D\xenon\gx\xe_gx_tex.cpp") +
         @(Get-ChildItem "$root\Source\xenon\gx" -Filter *.cpp -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
if ($Only) { $units = @($units | Where-Object { [IO.Path]::GetFileNameWithoutExtension($_) -eq $Only }) }
# STR360: mudancas do Strikers no nucleo; TARGET_XENON: o ramo do Xenon nos cabecalhos do Strikers (patch 01 e outros).
# str_gx_prelude.h: PTR32 e PORT_GAME_HI, que o nucleo espera do types.h do Sunshine.
$flags = @('/nologo', '/c', '/O2', '/Zi', '/MP', '/TP', '/EHsc', '/GF', '/Gy', '/W1', '/Zc:wchar_t-', '/D_XBOX', '/DNDEBUG=1',
           '/DSTR360', '/DTARGET_XENON', '/DVERSION_G4QE01', '/DBUILD_VERSION=0',
           "/FI$D\xenon\msvc\xe_prelude.h", "/FI$root\Source\xenon\gx\str_gx_prelude.h",
           "/I$D\xenon\msvc\include", "/I$D\platform\gx\port_include",
           "/I$D\platform\gx\include", "/I$D\platform\gx\src", "/I$D\port_include", "/I$root\Source\xenon\gx",
           "/I$root\Source\xenon\platform", "/I$stage\include", "/Fo$obj\\", "/Fd$obj\vc.pdb")
if ($Trace) { $flags += '/Gh', '/GH' }
$log = Join-Path $logs 'build_gx.log'
& cl @flags @units 2>&1 | Out-File -Encoding utf8 $log
$code = $LASTEXITCODE
$errs = Get-Content $log | Where-Object { $_ -match ': (fatal )?error ' }
$errs | Select-Object -First $Errors | ForEach-Object { Write-Host ($_.Trim() -replace '^.*\\(sms_gx|Source|stage)\\', '') }
"{0} unidades, {1} erros, exit {2}; log {3}" -f $units.Count, @($errs).Count, $code, $log
if ($code -ne 0) { exit 1 }
