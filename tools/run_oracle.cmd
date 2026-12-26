@echo off
rem Run the PC game (chapter 1) once in the background with the oracle DLL and keep its log.
rem   tools\run_oracle.cmd [script] [timeout seconds, default 1500]
rem script: a background-mode file (default tests\oracle\opening.txt: new game, quit at frame 20000).
rem Puts tmp\oracle\d3d9.dll next to the exe, starts the game with TOMI_ORACLE_AUTO=<script>
rem (window off the screen, no focus, no mouse or keyboard grabs), waits until it quits by itself
rem (or kills it at the timeout), removes the DLL again and moves the log to tmp\oracle\.
rem Build the DLL first: sh tests/oracle/d3d9_proxy/build.sh
rem TOMI_GAME: the PC game's folder (default: pc\Tales of Monkey Island\Tales of Monkey Island 1 in the project)
rem TOMI_ORACLE_OUT: where the DLL, logs and shots are (default: tmp\oracle in the project)
setlocal
set "ROOT=%~dp0.."
set "GAME=%TOMI_GAME%"
if "%GAME%"=="" set "GAME=%ROOT%\pc\Tales of Monkey Island\Tales of Monkey Island 1"
set "OUT=%TOMI_ORACLE_OUT%"
if "%OUT%"=="" set "OUT=%ROOT%\tmp\oracle"
set "SCRIPT=%~f1"
if "%~1"=="" set "SCRIPT=%ROOT%\tests\oracle\opening.txt"
set "TIMEOUT=%~2"
if "%TIMEOUT%"=="" set "TIMEOUT=1500"
if not exist "%OUT%\d3d9.dll" (echo oracle: %OUT%\d3d9.dll missing - build it first & exit /b 2)
copy /y "%OUT%\d3d9.dll" "%GAME%\d3d9.dll" > nul || exit /b 2
set "TOMI_ORACLE_AUTO=%SCRIPT%"
rem screenshots ("shot <frame>" lines) go to tmp\oracle\shots
if not exist "%OUT%\shots" mkdir "%OUT%\shots"
set "TOMI_ORACLE_SHOTDIR=%OUT%\shots"
powershell -NoProfile -Command "$p = Start-Process -FilePath '%GAME%\MonkeyIsland101.exe' -WorkingDirectory '%GAME%' -PassThru; if (-not $p.WaitForExit(%TIMEOUT%000)) { Stop-Process -Id $p.Id -Force; Write-Output 'oracle: TIMED OUT'; exit 3 }; exit 0"
set RC=%ERRORLEVEL%
del "%GAME%\d3d9.dll"
for %%f in ("%GAME%\tomi_oracle_*.log") do (move /y "%%f" "%OUT%\" > nul & echo oracle: log %OUT%\%%~nxf)
exit /b %RC%
