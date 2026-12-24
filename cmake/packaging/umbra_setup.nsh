; Umbra: setup's own steps, included by the NSIS template (see windows_nsis.cmake).
; The two driver installers are signed by Nefarius Software Solutions e.U. Setup starts them itself, without a script
; in between, and shows what it does in the details list.

; Leaves the exit code on the stack: 0 ready, 3010 ready after a restart, anything else is a failure.
Function UmbraInstallGamepad
  ClearErrors
  GetDLLVersion "$SYSDIR\drivers\ViGEmBus.sys" $R0 $R1
  IfErrors gamepad_install
  ; 1.17 or later is good enough: major in the high word, minor in the low word.
  IntCmpU $R0 0x00010011 gamepad_present gamepad_install gamepad_present
gamepad_install:
  DetailPrint "Installing the ViGEmBus virtual gamepad driver (Nefarius Software Solutions)..."
  ClearErrors
  ExecWait '"$INSTDIR\scripts\vigembus_installer.exe" /quiet /norestart' $R2
  IfErrors 0 gamepad_done
  StrCpy $R2 "not started"
  Goto gamepad_done
gamepad_present:
  DetailPrint "The ViGEmBus virtual gamepad driver is already installed."
  StrCpy $R2 0
gamepad_done:
  Push $R2
FunctionEnd

; HidHide lets Eclipse keep the controllers given to the other co-op PC away from this PC's games. It hides nothing until
; Eclipse asks. A marker under ProgramData records that Umbra installed it; only then does the uninstaller remove it.
Function UmbraInstallHidHide
  ClearErrors
  ReadRegDWORD $R0 HKLM "SYSTEM\CurrentControlSet\Services\HidHide" "Type"
  IfErrors 0 hidhide_present
  DetailPrint "Installing the HidHide controller driver (Nefarius Software Solutions)..."
  ClearErrors
  ExecWait '"$INSTDIR\scripts\hidhide_installer.exe" /quiet /norestart' $R2
  IfErrors 0 hidhide_ran
  StrCpy $R2 "not started"
  Goto hidhide_done
hidhide_ran:
  StrCmp $R2 0 hidhide_ours
  StrCmp $R2 3010 hidhide_ours hidhide_done
hidhide_ours:
  ReadEnvStr $R3 ProgramData
  CreateDirectory "$R3\Umbra"
  ClearErrors
  FileOpen $R4 "$R3\Umbra\hidhide-installed-by-umbra" w
  IfErrors hidhide_shortcut
  FileWrite $R4 "HidHide was installed by Umbra setup; Umbra removes it when Umbra is uninstalled."
  FileClose $R4
hidhide_shortcut:
  ; HidHide puts its configuration tool on every user's desktop; Umbra users never need it. The tool itself stays.
  ReadEnvStr $R3 PUBLIC
  Delete "$R3\Desktop\HidHide Configuration Client.lnk"
  Goto hidhide_done
hidhide_present:
  DetailPrint "The HidHide controller driver is already installed."
  StrCpy $R2 0
hidhide_done:
  ClearErrors
  Push $R2
FunctionEnd
