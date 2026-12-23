@echo off
rem Umbra: create (or reconfigure) and start the host service. Everything printed is kept in
rem %ProgramData%\Umbra\install-service.log, and a failure leaves one line for setup's message box in
rem install-service-reason.txt beside it.
rem Exit codes: 0 running; 20 installed but not started yet (setup finishes and asks for a restart);
rem 12 another installation owns the service; 13 the old service would not stop; 15 Windows refused the service.
setlocal DisableDelayedExpansion
if /i "%~1"=="run" goto run

set "LOG_DIR=%ProgramData%\Umbra"
if not exist "%LOG_DIR%\" mkdir "%LOG_DIR%" >nul 2>&1
set "LOG=%LOG_DIR%\install-service.log"
set "REASON=%LOG_DIR%\install-service-reason.txt"
del "%REASON%" >nul 2>&1
(echo Umbra service setup, %DATE% %TIME%)> "%LOG%" 2>nul || set "LOG=%TEMP%\umbra-install-service.log"
call "%~f0" run >> "%LOG%" 2>&1
set "RESULT=%ERRORLEVEL%"
echo Result: %RESULT% >> "%LOG%"
type "%LOG%"
exit /b %RESULT%

:run
for %%I in ("%~dp0\..") do set "ROOT_DIR=%%~fI"
set "SYS=%SystemRoot%\System32"
set "SERVICE_NAME=ApolloService"
set "SERVICE_BIN=%ROOT_DIR%\tools\sunshinesvc.exe"
set "SERVICE_CONFIG_FILE=%LOCALAPPDATA%\SudoMaker\Apollo\service_start_type.txt"
ver
echo Program: "%SERVICE_BIN%"
if exist "%SERVICE_BIN%" goto have_program
call :reason The service program is missing from the installation folder. An antivirus may have removed it.
exit /b 15

:have_program
rem The legacy SunshineSvc service: removed when it is ours, otherwise left alone. Never a reason to stop.
call "%~dp0service-common.bat" remove SunshineSvc "%SERVICE_BIN%"

call "%~dp0service-common.bat" stop %SERVICE_NAME% "%SERVICE_BIN%"
set "RESULT=%ERRORLEVEL%"
if "%RESULT%"=="0" goto choose_start
if "%RESULT%"=="12" (
    call :reason Apollo or another copy of Umbra is installed in a different folder. Uninstall it, then run this setup again.
    exit /b 12
)
call :reason The Umbra service that is already on this PC would not stop. Restart Windows, then run this setup again.
exit /b 13

:choose_start
rem Demand start unless the previous installation saved something else. The autostart script sets auto later.
set "START_TYPE=demand"
set "SAVED="
if exist "%SERVICE_CONFIG_FILE%" (
    for /f "usebackq delims= " %%a in ("%SERVICE_CONFIG_FILE%") do set "SAVED=%%a"
    del "%SERVICE_CONFIG_FILE%"
)
if "%SAVED%"=="2-delayed" set "START_TYPE=delayed-auto"
if "%SAVED%"=="2" set "START_TYPE=auto"
if "%SAVED%"=="4" set "START_TYPE=disabled"
echo Start type: %START_TYPE% (saved: "%SAVED%")

set /a TRIES=0
:register
set "VERB=create"
"%SYS%\sc.exe" query %SERVICE_NAME% >nul 2>&1
if not errorlevel 1 set "VERB=config"
"%SYS%\sc.exe" %VERB% %SERVICE_NAME% binPath= "\"%SERVICE_BIN%\"" start= %START_TYPE%
if not errorlevel 1 goto registered
rem 1072 = the old service is still being deleted, which ends when its last handle closes. Give it time.
set /a TRIES+=1
if %TRIES% geq 15 (
    call :reason Windows would not register the Umbra service. Restart Windows, then run this setup again.
    exit /b 15
)
"%SYS%\ping.exe" -n 3 127.0.0.1 >nul
goto register

:registered
rem Only names: a service that already uses this name must not stop the installation. The key stays ApolloService.
"%SYS%\sc.exe" config %SERVICE_NAME% DisplayName= "Umbra Host Service"
"%SYS%\sc.exe" description %SERVICE_NAME% "Umbra is a self-hosted game stream host for Moonlight and Eclipse, based on Apollo."
if "%START_TYPE%"=="disabled" exit /b 0

set /a TRIES=0
:start
"%SYS%\net.exe" start %SERVICE_NAME%
"%SYS%\sc.exe" query %SERVICE_NAME% | "%SYS%\findstr.exe" RUNNING >nul
if not errorlevel 1 (
    echo The service is running.
    exit /b 0
)
set /a TRIES+=1
if %TRIES% lss 4 (
    echo Not running yet, trying again.
    "%SYS%\ping.exe" -n 6 127.0.0.1 >nul
    goto start
)
"%SYS%\sc.exe" queryex %SERVICE_NAME%
echo Latest service messages from the Windows event log:
"%SYS%\wevtutil.exe" qe System /c:6 /rd:true /f:text "/q:*[System[Provider[@Name='Service Control Manager'] and (Level=1 or Level=2 or Level=3)]]"
call :reason The Umbra service is installed but has not started yet.
exit /b 20

:reason
echo REASON: %*
if defined REASON (echo %*)> "%REASON%"
exit /b 0
