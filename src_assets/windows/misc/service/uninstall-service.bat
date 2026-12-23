@echo off
rem Umbra: stop and remove the host service of THIS installation. A service that runs another installation's program is
rem left alone, and that is not an error: it must not keep this copy from being removed.
setlocal DisableDelayedExpansion
for %%I in ("%~dp0\..") do set "ROOT_DIR=%%~fI"
set "SYS=%SystemRoot%\System32"
set "SERVICE_BIN=%ROOT_DIR%\tools\sunshinesvc.exe"
set "SERVICE_CONFIG_DIR=%LOCALAPPDATA%\SudoMaker\Apollo"

rem Remember the start type for the next installation (read by install-service.bat).
set "START_TYPE="
for /f "tokens=3" %%i in ('%SYS%\sc.exe qc ApolloService 2^>nul ^| %SYS%\findstr.exe START_TYPE') do set "START_TYPE=%%i"
if not defined START_TYPE goto remove
"%SYS%\sc.exe" qc ApolloService | "%SYS%\findstr.exe" /c:"(DELAYED)" >nul
if not errorlevel 1 set "START_TYPE=%START_TYPE%-delayed"
if not exist "%SERVICE_CONFIG_DIR%\" mkdir "%SERVICE_CONFIG_DIR%"
(echo %START_TYPE%)> "%SERVICE_CONFIG_DIR%\service_start_type.txt"

:remove
call "%~dp0service-common.bat" remove SunshineSvc "%SERVICE_BIN%"
call "%~dp0service-common.bat" remove ApolloService "%SERVICE_BIN%"
set "RESULT=%ERRORLEVEL%"
if "%RESULT%"=="12" exit /b 0
exit /b %RESULT%
