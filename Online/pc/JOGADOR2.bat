@echo off
title Strikers online - jogador 2
where python >nul 2>nul
if errorlevel 1 (
  echo O Python nao esta instalado neste PC. Instale em python.org e marque "Add python.exe to PATH".
  pause
  exit /b
)
echo Abra o jogo no console ANTES (ele fica parado no inicio esperando o PC).
echo Este programa procura o console sozinho na rede de casa.
echo.
python -I -u "%~dp0..\..\Tools\online_client.py" %*
echo.
echo O programa terminou.
pause
