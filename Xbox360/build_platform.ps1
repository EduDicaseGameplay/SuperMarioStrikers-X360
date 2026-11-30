# Compila a camada de plataforma do Xbox 360 (Source\xenon\platform) em Builds\obj\platform.
#   powershell -ExecutionPolicy Bypass -File Xbox360\build_platform.ps1 [-Debug]
param([switch]$Debug)
$ErrorActionPreference = 'Stop'
$X = $env:XEDK
if (-not $X) { throw 'XEDK nao definido' }
$env:PATH = "$X\bin\win32;$env:PATH"
$env:INCLUDE = "$X\include\xbox"
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$stage = Join-Path $root 'Builds\stage'
$obj = Join-Path $root 'Builds\obj\platform'
New-Item -ItemType Directory -Force $obj | Out-Null
Remove-Item "$obj\*.obj" -ErrorAction SilentlyContinue
$ver = (Get-Content (Join-Path $root 'VERSION.txt') | Select-Object -First 1)
$opt = if ($Debug) { '/Od', '/Zi', '/D_DEBUG' } else { '/O2', '/Zi', '/DNDEBUG=1' }
# Mesmas definições do jogo: a plataforma implementa as APIs que o jogo declara nos cabeçalhos da decompilação.
$common = @('/nologo', '/c', '/MP', '/EHs-c-', '/GR-', '/Zc:wchar_t-', '/GF', '/Gy', '/W3', '/wd4996', '/wd4100', '/D_XBOX',
  '/DVERSION_G4QE01', '/DBUILD_VERSION=0', '/DdSINGLE', '/DMUSY_TARGET_PC=0', '/DMUSY_TARGET_DOLPHIN=1', '/DMUSY_TARGET=0',
  '/DMUSY_VERSION_MAJOR=2', '/DMUSY_VERSION_MINOR=0', '/DMUSY_VERSION_PATCH=3', "/DSTR_VERSION=\`"$ver\`"",
  "/I$root\Source\xenon\include", "/I$root\Source\xenon\include\msl", "/I$root\Source\xenon\platform", "/I$root\Source\thirdparty\strikers_pc_audio",
  "/I$stage\include", "/I$stage\src", "/I$stage\musyx\include", "/Fo$obj\\", "/Fd$obj\vc.pdb") + $opt
# Plataforma própria + áudio do port de PC (Source\thirdparty\strikers_pc_audio, CC0).
$dirs = @("$root\Source\xenon\platform", "$root\Source\thirdparty\strikers_pc_audio")
$c = @(Get-ChildItem $dirs -Recurse -Filter *.c | ForEach-Object { $_.FullName })
$cpp = @(Get-ChildItem $dirs -Recurse -Filter *.cpp | ForEach-Object { $_.FullName })
# Stubs gerados por Tools/link_fixups.py (código morto do jogo original).
$gen = Join-Path $root 'Builds\gen\xe_link_stubs.cpp'
if (Test-Path $gen) { $cpp += $gen }
$fail = 0
if ($c.Count) { & cl @common "/FI$root\Source\xenon\include\xe_prelude.h" /TC @c 2>&1 | Where-Object { $_ -match 'error|warning C4' } | ForEach-Object { Write-Host $_ }; if ($LASTEXITCODE) { $fail = 1 } }
if ($cpp.Count) { & cl @common "/FI$root\Source\xenon\include\xe_prelude.h" /TP @cpp 2>&1 | Where-Object { $_ -match 'error|warning C4' } | ForEach-Object { Write-Host $_ }; if ($LASTEXITCODE) { $fail = 1 } }
"{0} arquivos de plataforma, falha {1}" -f ($c.Count + $cpp.Count), $fail
if ($fail) { exit 1 }
