# Linka Builds\xex\default.xex: código do jogo (Builds\obj\game) + plataforma (Builds\obj\platform).
# O XEX contém o código do jogo compilado: nunca distribuir.
#   powershell -ExecutionPolicy Bypass -File Xbox360\build_xex.ps1 [-Unresolved]
param([switch]$Unresolved)
$ErrorActionPreference = 'Stop'
$X = $env:XEDK
if (-not $X) { throw 'XEDK nao definido' }
$env:PATH = "$X\bin\win32;$env:PATH"
$env:LIB = "$X\lib\xbox"
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$out = Join-Path $root 'Builds\xex'
$logs = Join-Path $root 'Builds\logs'
New-Item -ItemType Directory -Force $out, $logs | Out-Null
$objs = @(Get-ChildItem "$root\Builds\obj\game", "$root\Builds\obj\platform", "$root\Builds\obj\gx" -Recurse -Filter *.obj -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
$rsp = Join-Path $out 'link.rsp'
Set-Content -Encoding ascii $rsp ($objs | ForEach-Object { '"' + $_ + '"' })
$libs = 'xapilib.lib', 'd3d9.lib', 'd3dx9.lib', 'xgraphics.lib', 'xaudio2.lib', 'x3daudio.lib', 'xmcore.lib', 'xinput2.lib', 'xboxkrnl.lib', 'xmp.lib'
$log = Join-Path $logs 'link.log'
# -Unresolved: sem as ligações de Tools/link_fixups.py, para a lista de não resolvidos sair completa.
$fix = Join-Path $out 'fixups.rsp'
$fixArg = @()
if (-not $Unresolved -and (Test-Path $fix)) { $fixArg = @("@$fix") }
& link /nologo /DEBUG /OPT:REF /OPT:ICF /STACK:0x100000 /OUT:"$out\strikers.exe" /PDB:"$out\strikers.pdb" /MAP:"$out\strikers.map" "@$rsp" @fixArg @libs 2>&1 | Out-File -Encoding utf8 $log
$code = $LASTEXITCODE
$text = Get-Content $log -Raw
if ($null -eq $text) { $text = '' }  # link sem mensagens: log vazio (o PowerShell 5.1 devolve nulo)
# Nome decorado de cada não resolvido (C++: entre parênteses depois do nome legível; C: o próprio nome).
$unres = [regex]::Matches($text, 'unresolved external symbol (?:"[^"]+" \((\S+)\)|(\w+))') |
  ForEach-Object { if ($_.Groups[1].Success) { $_.Groups[1].Value } else { $_.Groups[2].Value } } | Sort-Object -Unique
"{0} objetos; link exit {1}; {2} simbolos nao resolvidos; log {3}" -f $objs.Count, $code, @($unres).Count, $log
if ($Unresolved) { $unres | Out-File -Encoding ascii (Join-Path $logs 'unresolved.txt'); return }
if ($code -ne 0) { exit 1 }
& imagexex /nologo /IN:"$out\strikers.exe" /OUT:"$out\default.xex"
if ($LASTEXITCODE -ne 0) { throw 'imagexex falhou' }
Get-Item "$out\default.xex" | Select-Object FullName, Length
