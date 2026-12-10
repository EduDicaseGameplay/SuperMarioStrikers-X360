@echo off
title Strikers online - PC como host (jogador 1)
where python >nul 2>nul
if errorlevel 1 (
  echo O Python nao esta instalado neste PC. Instale em python.org e marque "Add python.exe to PATH".
  pause
  exit /b
)
echo O PC faz o papel do console HOST. Abra o jogo no console com o strikers_online.txt de CLIENTE.
echo.
python -I -u "%~dp0..\..\Tools\online_host.py" %*
echo.
echo O programa terminou.
pause
