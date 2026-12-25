; 速成輸入法安裝程式，由 build.sh 呼叫（需以 -DTIPDIR 指定 QuickTip32/64.dll 所在目錄）。
; 要登記到 Windows 鍵盤清單，必須有系統管理員權限並安裝在 Program Files。
Unicode true
!include "MUI2.nsh"
!include "x64.nsh"

Name "速成輸入法"
OutFile "release/QuickIME-Setup.exe"
InstallDir "$PROGRAMFILES\QuickIME"
RequestExecutionLevel admin
SetCompressor /SOLID lzma

!define UNINST "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuickIME"
!define RUNKEY "Software\Microsoft\Windows\CurrentVersion\Run"
!define MUI_ICON "src/app.ico"
!define MUI_UNICON "src/app.ico"
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_FUNCTION launch
!define MUI_FINISHPAGE_RUN_TEXT "立即啟動"
!define MUI_FINISHPAGE_TEXT "按 Win+空白鍵，在鍵盤清單選「速成輸入法」即可使用。$\r$\n$\r$\n如果清單還未出現，請先登出再登入 Windows。"

!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "TradChinese"

; 經由檔案總管啟動，輸入法才會以一般權限執行，而不是沿用安裝程式的管理員權限
Function launch
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\QuickIME.exe"'
FunctionEnd

; 元件會被其他程式載入而無法覆寫或刪除，但可以改名：先改名讓位，重新開機時再刪
!macro removeDll name
  Delete "$INSTDIR\${name}"
  ${If} ${FileExists} "$INSTDIR\${name}"
    GetTempFileName $0 "$INSTDIR"
    Delete "$0"
    Rename "$INSTDIR\${name}" "$0"
    Delete /REBOOTOK "$0"
  ${EndIf}
!macroend

Section "速成輸入法（必要）"
  SectionIn RO
  SetOutPath "$INSTDIR"

  ; 移除 2.x 版（裝在使用者目錄）
  ${If} ${FileExists} "$LOCALAPPDATA\Programs\QuickIME\QuickIME.exe"
    ExecWait '"$LOCALAPPDATA\Programs\QuickIME\QuickIME.exe" /quit'
    Delete "$LOCALAPPDATA\Programs\QuickIME\QuickIME.exe"
    Delete "$LOCALAPPDATA\Programs\QuickIME\Uninstall.exe"
    RMDir "$LOCALAPPDATA\Programs\QuickIME"
    DeleteRegKey HKCU "${UNINST}"
    DeleteRegValue HKCU "${RUNKEY}" "QuickIME"
  ${EndIf}

  ${If} ${FileExists} "$INSTDIR\QuickIME.exe"
    ExecWait '"$INSTDIR\QuickIME.exe" /quit'
  ${EndIf}
  File "release/QuickIME.exe"
  !insertmacro removeDll "QuickTip32.dll"
  File "${TIPDIR}/QuickTip32.dll"
  ExecWait '"$SYSDIR\regsvr32.exe" /s "$INSTDIR\QuickTip32.dll"' $1
  ${If} ${RunningX64}
    !insertmacro removeDll "QuickTip64.dll"
    File "${TIPDIR}/QuickTip64.dll"
    ExecWait '"$WINDIR\Sysnative\regsvr32.exe" /s "$INSTDIR\QuickTip64.dll"' $2
    IntOp $1 $1 | $2
  ${EndIf}
  ${If} $1 = 0
    ExecWait '"$INSTDIR\QuickIME.exe" /adduser' $1
  ${EndIf}
  ${If} $1 <> 0
    MessageBox MB_ICONEXCLAMATION "無法加入 Windows 鍵盤清單（代碼 $1）。$\r$\n仍可啟動程式後按 Ctrl+Space 使用。" /SD IDOK
  ${EndIf}

  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateShortcut "$SMPROGRAMS\速成輸入法.lnk" "$INSTDIR\QuickIME.exe"
  WriteRegStr HKLM "${UNINST}" "DisplayName" "速成輸入法"
  WriteRegStr HKLM "${UNINST}" "DisplayVersion" "3.0.0"
  WriteRegStr HKLM "${UNINST}" "DisplayIcon" "$INSTDIR\QuickIME.exe"
  WriteRegStr HKLM "${UNINST}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKLM "${UNINST}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST}" "NoRepair" 1
SectionEnd

Section "開機時自動啟動（鍵盤清單需要）"
  WriteRegStr HKCU "${RUNKEY}" "QuickIME" '"$INSTDIR\QuickIME.exe"'
SectionEnd

Section "桌面捷徑"
  CreateShortcut "$DESKTOP\速成輸入法.lnk" "$INSTDIR\QuickIME.exe"
SectionEnd

Section "Uninstall"
  ExecWait '"$INSTDIR\QuickIME.exe" /quit'
  ExecWait '"$INSTDIR\QuickIME.exe" /removeuser'
  ExecWait '"$SYSDIR\regsvr32.exe" /u /s "$INSTDIR\QuickTip32.dll"'
  !insertmacro removeDll "QuickTip32.dll"
  ${If} ${RunningX64}
    ExecWait '"$WINDIR\Sysnative\regsvr32.exe" /u /s "$INSTDIR\QuickTip64.dll"'
    !insertmacro removeDll "QuickTip64.dll"
  ${EndIf}
  Delete "$INSTDIR\QuickIME.exe"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir /REBOOTOK "$INSTDIR"
  Delete "$SMPROGRAMS\速成輸入法.lnk"
  Delete "$DESKTOP\速成輸入法.lnk"
  DeleteRegValue HKCU "${RUNKEY}" "QuickIME"
  DeleteRegKey HKLM "${UNINST}"
  ; 個人設定與自訂字庫保留在 %APPDATA%\QuickIME
SectionEnd
