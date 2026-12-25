; 速成輸入法安裝程式（makensis installer.nsi）。只裝給目前使用者，不需系統管理員權限。
Unicode true
!include "MUI2.nsh"

Name "速成輸入法"
OutFile "release/QuickIME-Setup.exe"
InstallDir "$LOCALAPPDATA\Programs\QuickIME"
RequestExecutionLevel user
SetCompressor /SOLID lzma

!define UNINST "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuickIME"
!define RUNKEY "Software\Microsoft\Windows\CurrentVersion\Run"
!define MUI_ICON "src/app.ico"
!define MUI_UNICON "src/app.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\QuickIME.exe"
!define MUI_FINISHPAGE_RUN_TEXT "立即啟動（按 Ctrl+Space 切換中／英文）"

!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "TradChinese"

Section "速成輸入法（必要）"
  SectionIn RO
  SetOutPath "$INSTDIR"
  ; 升級時先關閉執行中的舊版
  IfFileExists "$INSTDIR\QuickIME.exe" 0 +2
    ExecWait '"$INSTDIR\QuickIME.exe" /quit'
  File "release/QuickIME.exe"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateShortcut "$SMPROGRAMS\速成輸入法.lnk" "$INSTDIR\QuickIME.exe"
  WriteRegStr HKCU "${UNINST}" "DisplayName" "速成輸入法"
  WriteRegStr HKCU "${UNINST}" "DisplayVersion" "2.3.0"
  WriteRegStr HKCU "${UNINST}" "DisplayIcon" "$INSTDIR\QuickIME.exe"
  WriteRegStr HKCU "${UNINST}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKCU "${UNINST}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST}" "NoRepair" 1
SectionEnd

Section "桌面捷徑"
  CreateShortcut "$DESKTOP\速成輸入法.lnk" "$INSTDIR\QuickIME.exe"
SectionEnd

Section "開機時自動啟動"
  WriteRegStr HKCU "${RUNKEY}" "QuickIME" '"$INSTDIR\QuickIME.exe"'
SectionEnd

Section "Uninstall"
  ExecWait '"$INSTDIR\QuickIME.exe" /quit'
  Delete "$INSTDIR\QuickIME.exe"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\速成輸入法.lnk"
  Delete "$DESKTOP\速成輸入法.lnk"
  DeleteRegValue HKCU "${RUNKEY}" "QuickIME"
  DeleteRegKey HKCU "${UNINST}"
  ; 個人設定與自訂字庫保留在 %APPDATA%\QuickIME
SectionEnd
