@echo off
rem Umbra: look after one Windows service, touching it only when it runs THIS installation's program.
rem   service-common.bat stop|remove <service name> <expected program>
rem Exit codes: 0 done (or nothing to do), 12 the service runs another installation's program, which exists,
rem 13 it would not stop, 14 it could not be deleted.
rem Only sc, reg, findstr, taskkill and ping, by full path: no PowerShell, WMI or PATH, which are broken or restricted
rem on some PCs. This used to be a PowerShell and WMI check whose every failure ended setup with "code 1".
setlocal DisableDelayedExpansion
set "SYS=%SystemRoot%\System32"
set "ACTION=%~1"
set "NAME=%~2"
set "EXPECTED=%~3"
set "KEY=HKLM\SYSTEM\CurrentControlSet\Services\%NAME%"

"%SYS%\reg.exe" query "%KEY%" /v ImagePath >nul 2>&1
if errorlevel 1 (
    echo %NAME%: not installed.
    exit /b 0
)
set "IMAGE="
for /f "tokens=2,*" %%A in ('%SYS%\reg.exe query "%KEY%" /v ImagePath ^| %SYS%\findstr.exe /i ImagePath') do set "IMAGE=%%B"
if defined IMAGE set IMAGE=%IMAGE:"=%
echo %NAME%: runs "%IMAGE%"
if /i "%IMAGE%"=="%EXPECTED%" goto ours
if exist "%IMAGE%" (
    echo %NAME%: belongs to another installation; not touched.
    exit /b 12
)
echo %NAME%: that program no longer exists, so this is a leftover; taking it over.

:ours
"%SYS%\sc.exe" stop %NAME% >nul 2>&1
call :wait_stopped 40
if not errorlevel 1 goto stopped
echo %NAME%: did not stop in time; ending its process.
"%SYS%\taskkill.exe" /F /FI "SERVICES eq %NAME%"
call :wait_stopped 10
if not errorlevel 1 goto stopped
"%SYS%\sc.exe" queryex %NAME%
exit /b 13

:stopped
echo %NAME%: stopped.
if /i not "%ACTION%"=="remove" exit /b 0
"%SYS%\sc.exe" delete %NAME%
set /a TRIES=0
:wait_deleted
"%SYS%\sc.exe" query %NAME% >nul 2>&1
if errorlevel 1 (
    echo %NAME%: removed.
    exit /b 0
)
set /a TRIES+=1
if %TRIES% geq 30 (
    echo %NAME%: still marked for deletion. Close Services and Task Manager, or restart Windows.
    exit /b 14
)
"%SYS%\ping.exe" -n 2 127.0.0.1 >nul
goto wait_deleted

rem wait_stopped <seconds>: 0 once the service is stopped (or gone), 1 when it still is not.
:wait_stopped
set /a LEFT=%~1
:wait_stopped_again
"%SYS%\sc.exe" query %NAME% >nul 2>&1
if errorlevel 1 exit /b 0
"%SYS%\sc.exe" query %NAME% | "%SYS%\findstr.exe" STOPPED >nul
if not errorlevel 1 exit /b 0
set /a LEFT-=1
if %LEFT% leq 0 exit /b 1
"%SYS%\ping.exe" -n 2 127.0.0.1 >nul
goto wait_stopped_again
