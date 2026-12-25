; 速成輸入法安裝程式，由 build.sh 呼叫（以 -DTIPDIR 指定 QuickTip32/64.dll 所在目錄）。
; 固定裝在 Program Files：市集應用程式的沙箱只讀得到那裡的元件，所以不提供選擇目錄。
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
!define MUI_FINISHPAGE_TEXT "請先登出再登入 Windows，然後按 Win+空白鍵，在鍵盤清單選「速成輸入法」。$\r$\n$\r$\n已經開啟的程式要重新開啟，才會使用新安裝的版本。"

!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "TradChinese"

VIProductVersion "4.2.0.0"
VIAddVersionKey /LANG=1028 "ProductName" "速成輸入法"
VIAddVersionKey /LANG=1028 "FileDescription" "速成輸入法安裝程式"
VIAddVersionKey /LANG=1028 "FileVersion" "4.2.0"
VIAddVersionKey /LANG=1028 "LegalCopyright" "Copyright (c) 2026 home9hk, MIT License"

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

; 3.x 以前是常駐程式加鍵盤鉤子，已不再使用
!macro removeOldProgram dir
  ${If} ${FileExists} "${dir}\QuickIME.exe"
    ExecWait '"${dir}\QuickIME.exe" /quit'
    Delete "${dir}\QuickIME.exe"
  ${EndIf}
!macroend

Section
  !insertmacro removeOldProgram "$LOCALAPPDATA\Programs\QuickIME"
  Delete "$LOCALAPPDATA\Programs\QuickIME\Uninstall.exe"
  RMDir "$LOCALAPPDATA\Programs\QuickIME"
  !insertmacro removeOldProgram "$INSTDIR"
  DeleteRegKey HKCU "${UNINST}"
  DeleteRegValue HKCU "${RUNKEY}" "QuickIME"
  Delete "$SMPROGRAMS\速成輸入法.lnk"
  Delete "$DESKTOP\速成輸入法.lnk"

  SetOutPath "$INSTDIR"
  !insertmacro removeDll "QuickTip32.dll"
  File "${TIPDIR}/QuickTip32.dll"
  ExecWait '"$SYSDIR\regsvr32.exe" /s "$INSTDIR\QuickTip32.dll"' $1
  ${If} ${RunningX64}
    !insertmacro removeDll "QuickTip64.dll"
    File "${TIPDIR}/QuickTip64.dll"
    ExecWait '"$WINDIR\Sysnative\regsvr32.exe" /s "$INSTDIR\QuickTip64.dll"' $2
    IntOp $1 $1 | $2
  ${EndIf}
  ${If} $1 <> 0
    MessageBox MB_ICONEXCLAMATION "檔案已安裝，但未能自動加入鍵盤清單（代碼 $1）。$\r$\n$\r$\n請到「設定 → 時間與語言 → 語言與地區 → 繁體中文 → 語言選項 → 新增鍵盤」手動加入「速成輸入法」。" /SD IDOK
  ${EndIf}

  !insertmacro removeDll "handwriting.dat"
  File "data/handwriting.dat"
  File "/oname=LICENSE.txt" "LICENSE"
  SetOutPath "$INSTDIR\licenses"
  File "licenses/*.*"
  SetOutPath "$INSTDIR"

  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateShortcut "$SMPROGRAMS\速成輸入法 自訂字庫.lnk" "$WINDIR\notepad.exe" '"$APPDATA\QuickIME\user.txt"'
  WriteRegStr HKLM "${UNINST}" "DisplayName" "速成輸入法"
  WriteRegStr HKLM "${UNINST}" "DisplayVersion" "4.2.0"
  WriteRegStr HKLM "${UNINST}" "DisplayIcon" "$INSTDIR\QuickTip32.dll"
  WriteRegStr HKLM "${UNINST}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKLM "${UNINST}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  ${If} ${RunningX64}
    ExecWait '"$WINDIR\Sysnative\regsvr32.exe" /u /s "$INSTDIR\QuickTip64.dll"'
    !insertmacro removeDll "QuickTip64.dll"
  ${EndIf}
  ExecWait '"$SYSDIR\regsvr32.exe" /u /s "$INSTDIR\QuickTip32.dll"'
  !insertmacro removeDll "QuickTip32.dll"
  !insertmacro removeDll "handwriting.dat"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\licenses\LGPL-2.1.txt"
  Delete "$INSTDIR\licenses\ARPHICPL.txt"
  Delete "$INSTDIR\licenses\LGPL-3.0.txt"
  Delete "$INSTDIR\licenses\GPL-3.0.txt"
  Delete "$INSTDIR\licenses\Apache-2.0.txt"
  Delete "$INSTDIR\licenses\THIRD-PARTY.md"
  RMDir "$INSTDIR\licenses"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir /REBOOTOK "$INSTDIR"
  Delete "$SMPROGRAMS\速成輸入法 自訂字庫.lnk"
  DeleteRegKey HKLM "${UNINST}"
  DeleteRegKey HKCU "Software\QuickIME"
  ; 自訂字庫保留在 %APPDATA%\QuickIME
SectionEnd
