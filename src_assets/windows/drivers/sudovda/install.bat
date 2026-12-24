@echo off
setlocal
pushd "%~dp0" || exit /b 1

set "SYS=%SystemRoot%\System32"
set "CERTUTIL=certutil"
where certutil >nul 2>&1 || set "CERTUTIL=%SYS%\certutil.exe"

rem Umbra: the same driver, already installed, is left alone: an update unplugs no display and adds no certificate.
rem A different driver file, a missing device or a missing certificate means the full installation below.
set "SUDOVDA_CERT=3c918fc73525ad8b1521b6db26b71f694277cc49"
if not exist "%SYS%\drivers\UMDF\SudoVDA.dll" goto install
"%SYS%\fc.exe" /b "SudoVDA.dll" "%SYS%\drivers\UMDF\SudoVDA.dll" >nul 2>&1
if errorlevel 1 goto install
"%SYS%\reg.exe" query "HKLM\SYSTEM\CurrentControlSet\Enum\ROOT\DISPLAY" /s /d /f "root\sudomaker\sudovda" >nul 2>&1
if errorlevel 1 goto install
%CERTUTIL% -store root %SUDOVDA_CERT% >nul 2>&1
if errorlevel 1 goto install
echo The SudoVDA virtual display driver is already installed.
popd
exit /b 0

:install
echo ================
echo Adding the certificate of the SudoVDA driver (sudovda@su.mk), which Windows needs to accept the driver...
echo Umbra's uninstaller removes it together with the driver.

%CERTUTIL% -addstore -f root "sudovda.cer"
if errorlevel 1 goto failed
%CERTUTIL% -addstore -f TrustedPublisher "sudovda.cer"
if errorlevel 1 goto failed

echo ================
echo Removing the old driver... It's OK to show an error if you're installing the driver for the first time.

"%~dp0nefconc.exe" --remove-device-node --hardware-id root\sudomaker\sudovda --class-guid "4D36E968-E325-11CE-BFC1-08002BE10318"

echo ================
echo Installing the new driver...

"%~dp0nefconc.exe" --create-device-node --class-name Display --class-guid "4D36E968-E325-11CE-BFC1-08002BE10318" --hardware-id root\sudomaker\sudovda
if errorlevel 1 goto failed
"%~dp0nefconc.exe" --install-driver --inf-path "SudoVDA.inf"
set "INSTALL_RESULT=%ERRORLEVEL%"

echo ================
echo SudoVDA installer completed with code %INSTALL_RESULT%.

popd
exit /b %INSTALL_RESULT%

:failed
set "INSTALL_RESULT=%ERRORLEVEL%"
echo SudoVDA prerequisite failed with code %INSTALL_RESULT%.
popd
exit /b %INSTALL_RESULT%
