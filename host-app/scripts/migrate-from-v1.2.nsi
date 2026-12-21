Unicode true
!include "MUI2.nsh"
!include "LogicLib.nsh"

!ifndef APP_VERSION
  !define APP_VERSION "1.3.0"
!endif
!ifndef EXE_PATH
  !define EXE_PATH "..\target\release\ff-powermeter.exe"
!endif
!ifndef OUT_FILE
  !define OUT_FILE "..\release\FF-PowerMeter-${APP_VERSION}-win-x64.exe"
!endif
!ifndef ICON_PATH
  !define ICON_PATH "..\icons\icon.ico"
!endif

Name "FF-PowerMeter ${APP_VERSION}"
OutFile "${OUT_FILE}"
InstallDir "$LOCALAPPDATA\Programs\FF-PowerMeter"
InstallDirRegKey HKCU "Software\FF-PowerMeter" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma
SetCompressorDictSize 16

!define MUI_ICON "${ICON_PATH}"
!define MUI_UNICON "${ICON_PATH}"
!define MUI_FINISHPAGE_RUN "$INSTDIR\FF-PowerMeter.exe"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "English"

Function RemoveLegacyElectron
  ; Remove old v1.2.0 electron-builder NSIS installation silently (both per-user and per-machine keys if present)
  ReadRegStr $0 HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\edu.hhu.futureflow.ff-powermeter" "UninstallString"
  ${If} $0 != ""
    ExecWait '$0 /S _?=$INSTDIR'
  ${EndIf}
  ; Also handle GUID-hashed electron-builder key by scanning DisplayName=FF-PowerMeter
  StrCpy $1 0
  loop_hkcu:
    EnumRegKey $2 HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall" $1
    ${If} $2 == ""
      Goto done_hkcu
    ${EndIf}
    ReadRegStr $3 HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\$2" "DisplayName"
    ReadRegStr $4 HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\$2" "UninstallString"
    ${If} $3 == "FF-PowerMeter"
    ${AndIf} $2 != "FF-PowerMeter"
    ${AndIf} $4 != ""
      ExecWait '$4 /S'
    ${EndIf}
    IntOp $1 $1 + 1
    Goto loop_hkcu
  done_hkcu:
FunctionEnd

Section "Install"
  ; Ensure old process exits before replacing
  nsExec::ExecToStack 'taskkill /IM "FF-PowerMeter.exe" /F'
  Pop $0
  Pop $0
  Sleep 250

  Call RemoveLegacyElectron

  SetOutPath "$INSTDIR"
  File "/oname=FF-PowerMeter.exe" "${EXE_PATH}"
  WriteUninstaller "$INSTDIR\Uninstall.exe"

  WriteRegStr HKCU "Software\FF-PowerMeter" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\FF-PowerMeter" "DisplayName" "FF-PowerMeter"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\FF-PowerMeter" "DisplayVersion" "${APP_VERSION}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\FF-PowerMeter" "Publisher" "HHU FutureFlow"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\FF-PowerMeter" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\FF-PowerMeter" "DisplayIcon" "$INSTDIR\FF-PowerMeter.exe"
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\FF-PowerMeter" "NoModify" 1
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\FF-PowerMeter" "NoRepair" 1

  CreateShortCut "$DESKTOP\FF-PowerMeter.lnk" "$INSTDIR\FF-PowerMeter.exe" "" "$INSTDIR\FF-PowerMeter.exe" 0
  CreateDirectory "$SMPROGRAMS\FF-PowerMeter"
  CreateShortCut "$SMPROGRAMS\FF-PowerMeter\FF-PowerMeter.lnk" "$INSTDIR\FF-PowerMeter.exe" "" "$INSTDIR\FF-PowerMeter.exe" 0
  CreateShortCut "$SMPROGRAMS\FF-PowerMeter\卸载 FF-PowerMeter.lnk" "$INSTDIR\Uninstall.exe" "" "$INSTDIR\Uninstall.exe" 0

  ; Auto-launch after silent upgrade from v1.2.0 electron-updater
  IfSilent 0 +2
    Exec '"$INSTDIR\FF-PowerMeter.exe"'
SectionEnd

Section "Uninstall"
  nsExec::ExecToStack 'taskkill /IM "FF-PowerMeter.exe" /F'
  Pop $0
  Pop $0
  Delete "$INSTDIR\FF-PowerMeter.exe"
  Delete "$INSTDIR\FF-PowerMeter.exe.old"
  Delete "$INSTDIR\FF-PowerMeter.exe.new"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  Delete "$DESKTOP\FF-PowerMeter.lnk"
  Delete "$SMPROGRAMS\FF-PowerMeter\FF-PowerMeter.lnk"
  Delete "$SMPROGRAMS\FF-PowerMeter\卸载 FF-PowerMeter.lnk"
  RMDir "$SMPROGRAMS\FF-PowerMeter"
  DeleteRegKey HKCU "Software\FF-PowerMeter"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\FF-PowerMeter"
SectionEnd
