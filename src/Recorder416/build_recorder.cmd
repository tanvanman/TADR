@echo off
rem Builds the recorder for every mod into dist\. See README.md.
rem Optional: a version, e.g.  build_recorder.cmd 2026.12.26.1   (default: today)
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build_recorder.ps1" %*
set RC=%ERRORLEVEL%
if not "%RC%"=="0" echo *** BUILD FAILED (exit %RC%) ***
pause
endlocal & exit /b %RC%
