@echo off

setlocal
pushd "%~dp0" || exit /b 1

"%~dp0nefconc.exe" --remove-device-node --hardware-id root\sudomaker\sudovda --class-guid "4D36E968-E325-11CE-BFC1-08002BE10318"

set "UNINSTALL_RESULT=%ERRORLEVEL%"

rem Umbra: the driver's certificate goes with it. It is only good for this driver; a later installation adds it again.
if "%UNINSTALL_RESULT%"=="0" goto certificate
if not "%UNINSTALL_RESULT%"=="3010" goto done
:certificate
set "SUDOVDA_CERT=3c918fc73525ad8b1521b6db26b71f694277cc49"
"%SystemRoot%\System32\certutil.exe" -delstore root %SUDOVDA_CERT%
"%SystemRoot%\System32\certutil.exe" -delstore TrustedPublisher %SUDOVDA_CERT%

:done
popd
exit /b %UNINSTALL_RESULT%
