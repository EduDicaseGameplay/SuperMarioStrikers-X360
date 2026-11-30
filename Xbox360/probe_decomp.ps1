# Sonda de viabilidade: compila arquivos da decompilaÃ§Ã£o, sem modificar, com o cl do XDK (VS2010 PPC).
#   powershell -ExecutionPolicy Bypass -File Xbox360\probe_decomp.ps1 -Files src\Game\Ball.cpp,...
param([string[]]$Files, [string]$Version = 'G4QE01')
$X = $env:XEDK
if (-not $X) { throw 'XEDK nao definido' }
$env:PATH = "$X\bin\win32;$env:PATH"
$env:INCLUDE = "$X\include\xbox"
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$dec = Join-Path $root 'Reference\smstrikers-decomp'
$obj = Join-Path $root 'Builds\probe\obj'
$flags = @('/nologo', '/c', '/TP', '/EHs-c-', '/W1', '/D_XBOX', "/DVERSION_$Version", "/DBUILD_VERSION=-1", '/DNDEBUG=1',
  "/I$dec\include", "/I$dec\src", "/I$root\Builds\probe\include", "/I$dec\extern\musyx\include", "/Fo$obj\\")
foreach ($f in $Files) {
  $out = & cl @flags (Join-Path $dec $f) 2>&1 | Out-String
  $errs = @($out -split "`n" | Where-Object { $_ -match ': (fatal )?error ' })
  "{0}: exit {1}, {2} erros" -f $f, $LASTEXITCODE, $errs.Count
  $errs | Select-Object -First 8 | ForEach-Object { '   ' + $_.Trim().Replace($dec, '') }
}
