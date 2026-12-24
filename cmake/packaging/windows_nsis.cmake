# NSIS Packaging
# see options at: https://cmake.org/cmake/help/latest/cpack_gen/nsis.html

set(CPACK_NSIS_INSTALLED_ICON_NAME "${PROJECT__DIR}\\\\${PROJECT_EXE}")

# Extra install commands
# Restores permissions on the install directory
# Migrates config files from the root into the new config folder
# Install service
# Umbra: setup does not add Umbra to the system PATH. Nothing in Umbra needs it, and the step has made setup hang (PATH
# ending in a backslash). The uninstaller still removes the entry of older versions.
SET(CPACK_NSIS_EXTRA_INSTALL_COMMANDS
        "${CPACK_NSIS_EXTRA_INSTALL_COMMANDS}
        IfSilent +2 0
        # ExecShell 'open' 'https://docs.lizardbyte.dev/projects/sunshine'
        nsExec::ExecToLog 'icacls \\\"$INSTDIR\\\" /reset'
        nsExec::ExecToLog '\\\"$INSTDIR\\\\drivers\\\\sudovda\\\\install.bat\\\"'
        Pop $0
        StrCmp $0 0 DisplayReady
        StrCmp $0 3010 DisplayReboot
        MessageBox MB_OK|MB_ICONSTOP 'Virtual display installation failed (code $0). Umbra setup cannot continue.' /SD IDOK
        Abort
        DisplayReboot:
        SetRebootFlag true
        DisplayReady:
        nsExec::ExecToLog '\\\"$INSTDIR\\\\scripts\\\\migrate-config.bat\\\"'
        nsExec::ExecToLog '\\\"$INSTDIR\\\\scripts\\\\add-firewall-rule.bat\\\"'
        IfFileExists \\\"$INSTDIR\\\\scripts\\\\vigembus_installer.exe\\\" 0 GamepadReady
        Call UmbraInstallGamepad
        Pop $0
        StrCmp $0 0 GamepadReady
        StrCmp $0 3010 GamepadReboot
        MessageBox MB_OK|MB_ICONSTOP 'Virtual gamepad installation failed (code $0). Umbra setup cannot continue.' /SD IDOK
        Abort
        GamepadReboot:
        SetRebootFlag true
        GamepadReady:
        IfFileExists \\\"$INSTDIR\\\\scripts\\\\hidhide_installer.exe\\\" 0 HidHideReady
        Call UmbraInstallHidHide
        Pop $0
        StrCmp $0 3010 0 HidHideReady
        SetRebootFlag true
        HidHideReady:
        nsExec::ExecToLog '\\\"$INSTDIR\\\\scripts\\\\install-service.bat\\\"'
        Pop $0
        StrCmp $0 0 HostServiceReady
        StrCmp $0 20 0 HostServiceFailed
        MessageBox MB_OK|MB_ICONEXCLAMATION 'Umbra is installed, but its service has not started yet. Restart this PC and Umbra starts by itself. If it still does not run, the reason is in ProgramData\\\\Umbra\\\\install-service.log.' /SD IDOK
        SetRebootFlag true
        Goto HostServiceReady
        HostServiceFailed:
        ReadEnvStr $1 ProgramData
        StrCpy $2 ''
        ClearErrors
        FileOpen $3 '$1\\\\Umbra\\\\install-service-reason.txt' r
        IfErrors +3 0
        FileRead $3 $2
        FileClose $3
        MessageBox MB_OK|MB_ICONSTOP 'The Umbra service could not be set up (code $0). $2 Details: $1\\\\Umbra\\\\install-service.log' /SD IDOK
        Abort
        HostServiceReady:
        IfFileExists \\\"$INSTDIR\\\\scripts\\\\autostart-service.bat\\\" 0 HostAutostartReady
        nsExec::ExecToLog '\\\"$INSTDIR\\\\scripts\\\\autostart-service.bat\\\"'
        Pop $0
        StrCmp $0 0 HostAutostartReady
        MessageBox MB_OK|MB_ICONSTOP 'Host automatic startup could not be configured (code $0).' /SD IDOK
        Abort
        HostAutostartReady:
        NoController:
        ")

# Extra uninstall commands
# Uninstall service
set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS
        "${CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS}
        nsExec::ExecToLog '\\\"$INSTDIR\\\\scripts\\\\uninstall-service.bat\\\"'
        Pop $0
        StrCmp $0 0 HostServiceRemoved
        MessageBox MB_OK|MB_ICONSTOP 'Host service could not be stopped and removed (code $0). Files have been retained; resolve the error and retry.' /SD IDOK
        Abort
        HostServiceRemoved:
        nsExec::ExecToLog 'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \\\"$INSTDIR\\\\scripts\\\\stop-owned-processes.ps1\\\"'
        Pop $0
        StrCmp $0 0 HostProcessesStopped
        MessageBox MB_OK|MB_ICONSTOP 'Umbra processes could not be stopped safely (code $0). Files have been retained; resolve the error and retry.' /SD IDOK
        Abort
        HostProcessesStopped:
        nsExec::ExecToLog '\\\"$INSTDIR\\\\scripts\\\\delete-firewall-rule.bat\\\"'
        nsExec::ExecToLog '\\\"$INSTDIR\\\\sunshine.exe\\\" --restore-nvprefs-undo'
        IfFileExists \\\"$INSTDIR\\\\scripts\\\\uninstall-gamepad.ps1\\\" 0 NoGamepad
        MessageBox MB_YESNO|MB_ICONQUESTION \
            'Do you want to remove Virtual Gamepad?' \
            /SD IDNO IDNO NoGamepad
            nsExec::ExecToLog \
              'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \\\"$INSTDIR\\\\scripts\\\\uninstall-gamepad.ps1\\\"'
            Pop $0
            StrCmp $0 0 NoGamepad
            StrCmp $0 3010 GamepadRemovedReboot
            MessageBox MB_OK|MB_ICONSTOP 'Virtual gamepad removal failed (code $0). Files have been retained; resolve the error and retry.' /SD IDOK
            Abort
            GamepadRemovedReboot:
            SetRebootFlag true
        NoGamepad:
        IfSilent NoHidHide
        IfFileExists \\\"$INSTDIR\\\\scripts\\\\uninstall-hidhide.ps1\\\" 0 NoHidHide
            nsExec::ExecToLog \
              'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \\\"$INSTDIR\\\\scripts\\\\uninstall-hidhide.ps1\\\"'
            Pop $0
            StrCmp $0 3010 0 NoHidHide
            SetRebootFlag true
        NoHidHide:
        MessageBox MB_YESNO|MB_ICONQUESTION \
            'Do you want to remove SudoVDA Virtual Display Driver?' \
            /SD IDNO IDNO NoSudoVDA
            nsExec::ExecToLog '\\\"$INSTDIR\\\\drivers\\\\sudovda\\\\uninstall.bat\\\"'; skipped if no
            Pop $0
            StrCmp $0 0 NoSudoVDA
            StrCmp $0 3010 DisplayRemovedReboot
            MessageBox MB_OK|MB_ICONSTOP 'Virtual display removal failed (code $0). Files have been retained; resolve the error and retry.' /SD IDOK
            Abort
            DisplayRemovedReboot:
            SetRebootFlag true
        NoSudoVDA:
        nsExec::ExecToLog '\\\"$INSTDIR\\\\scripts\\\\update-path.bat\\\" remove'
        MessageBox MB_YESNO|MB_ICONQUESTION \
            'Do you want to remove $INSTDIR (this includes the configuration, cover images, and settings)?' \
            /SD IDNO IDNO NoDelete
            RMDir /r \\\"$INSTDIR\\\"; skipped if no
            Delete \\\"$LOCALAPPDATA\\\\SudoMaker\\\\Apollo\\\\service_start_type.txt\\\"
            RMDir \\\"$LOCALAPPDATA\\\\SudoMaker\\\\Apollo\\\"
            RMDir \\\"$LOCALAPPDATA\\\\SudoMaker\\\"
        NoDelete:
        ")

# Adding an option for the start menu
set(CPACK_NSIS_MODIFY_PATH OFF)
set(CPACK_NSIS_EXECUTABLES_DIRECTORY ".")
# This will be shown on the installed apps Windows settings
set(CPACK_NSIS_INSTALLED_ICON_NAME "sunshine.exe")
set(CPACK_NSIS_CREATE_ICONS_EXTRA
        "${CPACK_NSIS_CREATE_ICONS_EXTRA}
        SetOutPath '\$INSTDIR'
        CreateShortCut '\$SMPROGRAMS\\\\$STARTMENU_FOLDER\\\\${CMAKE_PROJECT_NAME}.lnk' \
            '\$INSTDIR\\\\sunshine.exe' '--shortcut'
        ")
set(CPACK_NSIS_DELETE_ICONS_EXTRA
        "${CPACK_NSIS_DELETE_ICONS_EXTRA}
        Delete '\$SMPROGRAMS\\\\$MUI_TEMP\\\\${CMAKE_PROJECT_NAME}.lnk'
        ")

# Checking for previous installed versions
set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL "ON")

# A FAILED UNINSTALL OF THE OLD VERSION MUST NOT BLOCK THE NEW ONE. CPack's template answers it with "Uninstall failed."
# and quits, so a half-finished installation could be neither repaired nor removed (report 2026-12-23). Offer to install
# over it instead, after stopping its service so its files can be replaced. CPack looks for NSIS.template.in along
# CMAKE_MODULE_PATH first (set in common.cmake just before include(CPack)); the edit is checked, not assumed.
file(READ "${CMAKE_ROOT}/Modules/Internal/CPack/NSIS.template.in" UMBRA_NSIS_TEMPLATE)
set(UMBRA_NSIS_FAILED [=[uninst_failed:
  MessageBox MB_OK|MB_ICONSTOP "Uninstall failed."
  Abort]=])
string(FIND "${UMBRA_NSIS_TEMPLATE}" "${UMBRA_NSIS_FAILED}" UMBRA_NSIS_FAILED_AT)
if(UMBRA_NSIS_FAILED_AT EQUAL -1)
    message(FATAL_ERROR "This CMake's NSIS template has changed: review the failed-uninstall edit in windows_nsis.cmake.")
endif()
set(UMBRA_NSIS_REPAIR [=[uninst_failed:
  MessageBox MB_OKCANCEL|MB_ICONEXCLAMATION "The installed version could not be removed completely.$\n$\nSetup can repair it by installing over it. Your settings and paired devices are kept." /SD IDOK IDOK uninst_repair
  Abort
uninst_keep:
  # $0 is the old version's "<folder>\Uninstall.exe", in quotes: $3 = its folder.
  StrCpy $3 $0 1
  StrCmp $3 '"' 0 +2
  StrCpy $0 $0 -1 1
  StrCpy $3 $0 -14
uninst_repair:
  InitPluginsDir
  File "/oname=$PLUGINSDIR\service-common.bat" "UMBRA_SERVICE_COMMON"
  nsExec::Exec '"$PLUGINSDIR\service-common.bat" stop ApolloService "$3\tools\sunshinesvc.exe"'
  Pop $2
  ClearErrors
  Goto inst]=])
# makensis finds a File only by a path with backslashes.
string(REPLACE "/" "\\" UMBRA_SERVICE_COMMON "${CMAKE_SOURCE_DIR}/src_assets/windows/misc/service/service-common.bat")
string(REPLACE "UMBRA_SERVICE_COMMON" "${UMBRA_SERVICE_COMMON}" UMBRA_NSIS_REPAIR "${UMBRA_NSIS_REPAIR}")
string(REPLACE "${UMBRA_NSIS_FAILED}" "${UMBRA_NSIS_REPAIR}" UMBRA_NSIS_TEMPLATE "${UMBRA_NSIS_TEMPLATE}")
# "No" to uninstalling the old version is the same installation over it: with the service still running, setup stopped at
# "Error opening file for writing: sunshine.exe" (measured 2026-12-23).
set(UMBRA_NSIS_KEEP "/SD IDYES IDYES uninst IDNO inst")
string(FIND "${UMBRA_NSIS_TEMPLATE}" "${UMBRA_NSIS_KEEP}" UMBRA_NSIS_KEEP_AT)
if(UMBRA_NSIS_KEEP_AT EQUAL -1)
    message(FATAL_ERROR "This CMake's NSIS template has changed: review the keep-old-version edit in windows_nsis.cmake.")
endif()
string(REPLACE "${UMBRA_NSIS_KEEP}" "/SD IDYES IDYES uninst IDNO uninst_keep"
        UMBRA_NSIS_TEMPLATE "${UMBRA_NSIS_TEMPLATE}")
# WHO MADE THIS AND WHAT IT INSTALLS. The template gives setup no name, publisher or version in its file properties, and its
# welcome page does not say that drivers and a certificate are added.
set(UMBRA_NSIS_ADMIN "  RequestExecutionLevel admin")
set(UMBRA_NSIS_WELCOME "  !insertmacro MUI_PAGE_WELCOME")
foreach(UMBRA_NSIS_PLACE UMBRA_NSIS_ADMIN UMBRA_NSIS_WELCOME)
    string(FIND "${UMBRA_NSIS_TEMPLATE}" "${${UMBRA_NSIS_PLACE}}" UMBRA_NSIS_PLACE_AT)
    if(UMBRA_NSIS_PLACE_AT EQUAL -1)
        message(FATAL_ERROR "This CMake's NSIS template has changed: review ${UMBRA_NSIS_PLACE} in windows_nsis.cmake.")
    endif()
endforeach()
string(REPLACE "/" "\\" UMBRA_SETUP_STEPS "${CMAKE_SOURCE_DIR}/cmake/packaging/umbra_setup.nsh")
string(REPLACE "${UMBRA_NSIS_ADMIN}" "${UMBRA_NSIS_ADMIN}

  VIProductVersion \"${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}.${PROJECT_VERSION_PATCH}.0\"
  VIAddVersionKey \"ProductName\" \"${CMAKE_PROJECT_NAME}\"
  VIAddVersionKey \"CompanyName\" \"${SUNSHINE_PUBLISHER_NAME}\"
  VIAddVersionKey \"FileDescription\" \"${CMAKE_PROJECT_NAME} Setup\"
  VIAddVersionKey \"FileVersion\" \"${PROJECT_VERSION}\"
  VIAddVersionKey \"ProductVersion\" \"${PROJECT_VERSION}\"
  VIAddVersionKey \"LegalCopyright\" \"Umbra contributors; GPL-3.0; see LICENSE and NOTICE\"

  !include \"${UMBRA_SETUP_STEPS}\"" UMBRA_NSIS_TEMPLATE "${UMBRA_NSIS_TEMPLATE}")
string(REPLACE "${UMBRA_NSIS_WELCOME}" "  !define MUI_WELCOMEPAGE_TEXT \"Umbra streams this PC's games and desktop to your other devices. It is open source: github.com/PreceptorOfMagic/Umbra$\\r$\\n$\\r$\\nBesides the program, setup adds a Windows service, firewall rules and three drivers: a virtual display (SudoVDA), a virtual gamepad (ViGEmBus) and HidHide. Windows accepts the SudoVDA driver only with its own certificate, so setup adds that too. Uninstalling Umbra can remove all of it.$\\r$\\n$\\r$\\nClick Next to continue.\"
${UMBRA_NSIS_WELCOME}" UMBRA_NSIS_TEMPLATE "${UMBRA_NSIS_TEMPLATE}")
set(UMBRA_NSIS_TEMPLATE_DIR "${CMAKE_BINARY_DIR}/nsis-template")
file(WRITE "${UMBRA_NSIS_TEMPLATE_DIR}/NSIS.template.in" "${UMBRA_NSIS_TEMPLATE}")

# set(CPACK_NSIS_HELP_LINK "https://docs.lizardbyte.dev/projects/sunshine/latest/md_docs_2getting__started.html")
# set(CPACK_NSIS_URL_INFO_ABOUT "${CMAKE_PROJECT_HOMEPAGE_URL}")
# set(CPACK_NSIS_CONTACT "${CMAKE_PROJECT_HOMEPAGE_URL}/support")

# set(CPACK_NSIS_MENU_LINKS
#         "https://docs.lizardbyte.dev/projects/sunshine" "Sunshine documentation"
#         "https://app.lizardbyte.dev" "LizardByte Web Site"
#         "https://app.lizardbyte.dev/support" "LizardByte Support")
set(CPACK_NSIS_MANIFEST_DPI_AWARE true)
