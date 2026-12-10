@echo off
setlocal
set "ROOT=%~dp0"
set "NODE=%ROOT%runtime\node.exe"
if not exist "%NODE%" set "NODE=node.exe"
if not exist "%ROOT%node_modules\express\package.json" (
  echo Dependensi belum tersedia. Gunakan paket Windows offline atau jalankan npm install.
  pause
  exit /b 1
)
"%NODE%" "%ROOT%scripts\setup.js"
if errorlevel 1 (
  pause
  exit /b 1
)
start "" "http://localhost:3000"
"%NODE%" "%ROOT%server\index.js"
if errorlevel 1 pause
