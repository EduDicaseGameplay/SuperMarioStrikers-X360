# Compila as unidades de Builds\stage\sources.txt (Game, NL, ode, MusyX) com o cl do XDK.
#   powershell -ExecutionPolicy Bypass -File Xbox360\build_game.ps1 [-Debug] [-Filter regex]
# Saída: Builds\obj\game\*.obj e Builds\logs\build_game.log (todas as mensagens do cl).
# -Trace: /Gh, rastro das entradas de funcao da thread do jogo (Source\xenon\platform\xe_trace.cpp). So diagnostico.
param([switch]$Debug, [string]$Filter = '', [switch]$Trace)
$ErrorActionPreference = 'Stop'
$X = $env:XEDK
if (-not $X) { throw 'XEDK nao definido: instale o Xbox 360 SDK' }
$env:PATH = "$X\bin\win32;$env:PATH"
$env:INCLUDE = "$X\include\xbox"
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$stage = Join-Path $root 'Builds\stage'
$obj = Join-Path $root 'Builds\obj\game'
$logs = Join-Path $root 'Builds\logs'
New-Item -ItemType Directory -Force $obj, $logs | Out-Null
$units = Get-Content (Join-Path $stage 'sources.txt') | Where-Object { $_ -and ($Filter -eq '' -or $_ -match $Filter) }
$opt = if ($Debug) { '/Od', '/Zi', '/D_DEBUG' } else { '/O2', '/Zi', '/DNDEBUG=1' }
# /Oc: sem armadilha (twi) de divisão inteira por zero. No Gekko dividir por zero não para o jogo e o código casado
# conta com isso; com a armadilha o console caía de volta no Aurora (STR-26, código C0000094, console 0.0.8).
$opt = @($opt) + '/Oc'
if ($Trace) { $opt = @($opt) + '/Gh' + '/GH' }
$common = @('/nologo', '/c', '/MP', '/EHs-c-', '/GR-', '/Zc:wchar_t-', '/GF', '/Gy', '/W1', '/D_XBOX', '/DVERSION_G4QE01', '/DBUILD_VERSION=0',
  '/DdSINGLE', '/DMUSY_TARGET_PC=0', '/DMUSY_TARGET_DOLPHIN=1', '/DMUSY_TARGET=0',
  '/DMUSY_VERSION_MAJOR=2', '/DMUSY_VERSION_MINOR=0', '/DMUSY_VERSION_PATCH=3',
  "/FI$root\Source\xenon\include\xe_prelude.h", "/I$root\Source\xenon\include",
  "/I$root\Source\xenon\include\msl", "/I$stage\include", "/I$stage\src", "/I$stage\src\ode", "/I$stage\musyx\include", "/Fd$obj\vc.pdb") + $opt
$log = Join-Path $logs 'build_game.log'
Remove-Item $log -ErrorAction SilentlyContinue
$failed = 0
# Uma chamada do cl por pasta, para que objetos de mesmo nome em pastas diferentes não colidam.
foreach ($grp in ($units | Group-Object { Split-Path $_ -Parent })) {
  $sub = Join-Path $obj ($grp.Name -replace '[\/]', '_')
  New-Item -ItemType Directory -Force $sub | Out-Null
  $files = $grp.Group | ForEach-Object { Join-Path $stage $_ }
  # A ODE da decompilação é C++ mesmo nos .c (incluem cabeçalhos do NL), como no port de PC; as declarações
  # da ODE são extern "C", então os nomes continuam com ligação C.
  # O MTX do SDK também: o math.h da decompilação redeclara funções que no C do VS2010 são macros (sqrtf), e o
  # mtx.h é extern "C".
  $isCpp = { param($f) ($f -notlike '*.c') -or ($f -match '\\src\\ode\\') -or ($f -match '\\src\\Dolphin\\') }
  $cfiles = @($files | Where-Object { -not (& $isCpp $_) })
  $cppfiles = @($files | Where-Object { & $isCpp $_ })
  foreach ($set in @(@{ f = $cfiles; lang = '/TC' }, @{ f = $cppfiles; lang = '/TP' })) {
    if ($set.f.Count -eq 0) { continue }
    $out = & cl @common $set.lang "/Fo$sub\\" @($set.f) 2>&1 | Out-String
    Add-Content -Path $log -Value $out
    if ($LASTEXITCODE -ne 0) { $failed++ }
  }
}
$text = Get-Content $log -Raw
$err = ([regex]::Matches($text, ': (fatal )?error ')).Count
"{0} unidades; grupos com falha: {1}; linhas de erro: {2}; log: {3}" -f $units.Count, $failed, $err, $log
