; AgentLens 1.0.0 Windows installer (NSIS 3, Unicode)
; Built by scripts/build_installer.sh. The application files are staged in
; release/installer/app by scripts/package.sh before this script is compiled.

Unicode true
SetCompressor /SOLID LZMA

; Icon used by installer, uninstaller, and Start Menu shortcut. Define before
; including MUI2 so the interface macros pick it up.
!define APP_ICON "resources\agentlens.ico"
!define MUI_ICON "${APP_ICON}"
!define MUI_UNICON "${APP_ICON}"

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "WinVer.nsh"

; ---------------------------------------------------------------------------
; Product metadata — keep in sync with CMakeLists.txt PROJECT_VERSION
; ---------------------------------------------------------------------------
Name "AgentLens 1.0.0"
OutFile "AgentLens-Setup-1.0.0.exe"
InstallDir "$LOCALAPPDATA\Programs\AgentLens"
InstallDirRegKey HKCU "Software\AgentLens" "InstallDir"
RequestExecutionLevel user
BrandingText "AgentLens 1.0.0"

!define APP_NAME "AgentLens"
!define APP_VERSION "1.0.0"
!define REG_KEY "Software\AgentLens"
!define RUN_KEY "Software\Microsoft\Windows\CurrentVersion\Run"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\AgentLens"
; Explicit section indices (0-based, in declaration order).
!define SEC_IDX_MAIN 0
!define SEC_IDX_DESKTOP 1
!define SEC_IDX_STARTMENU 2
!define SEC_IDX_AUTOSTART 3
!define SEC_IDX_LAUNCH 4

; ---------------------------------------------------------------------------
; Installer state — all choices saved to registry so the uninstaller can
; remove exactly what was created.
; ---------------------------------------------------------------------------
Var DesktopShortcutChoice
Var StartMenuShortcutChoice
Var AutoStartChoice
Var LaunchChoice
Var ExistingUninstaller

; ---------------------------------------------------------------------------
; MUI pages: welcome -> components -> directory -> install -> finish
; Components page collects optional choices; Directory page lets the user
; change the install location.
; ---------------------------------------------------------------------------
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_WELCOME
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_UNPAGE_FINISH

!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "English"

; Component texts shown on the components page.
LangString SEC_MAIN ${LANG_SIMPCHINESE} "AgentLens 主程序（必需）"
LangString SEC_MAIN ${LANG_ENGLISH} "AgentLens core files (required)"
LangString SEC_DESKTOP ${LANG_SIMPCHINESE} "创建桌面快捷方式"
LangString SEC_DESKTOP ${LANG_ENGLISH} "Create desktop shortcut"
LangString SEC_STARTMENU ${LANG_SIMPCHINESE} "创建开始菜单快捷方式"
LangString SEC_STARTMENU ${LANG_ENGLISH} "Create Start Menu shortcut"
LangString SEC_AUTOSTART ${LANG_SIMPCHINESE} "开机自动启动 AgentLens"
LangString SEC_AUTOSTART ${LANG_ENGLISH} "Start AgentLens at Windows login"
LangString SEC_LAUNCH ${LANG_SIMPCHINESE} "安装完成后立即启动 AgentLens"
LangString SEC_LAUNCH ${LANG_ENGLISH} "Launch AgentLens after installation"

LangString UNINST_CONFIRM ${LANG_SIMPCHINESE} "确定要卸载 AgentLens 吗？你的数据目录（%APPDATA%\AgentLens）会被保留。"
LangString UNINST_CONFIRM ${LANG_ENGLISH} "Uninstall AgentLens? Your data directory (%APPDATA%\AgentLens) will be kept."
LangString DATA_KEPT ${LANG_SIMPCHINESE} "用户数据已保留在："
LangString DATA_KEPT ${LANG_ENGLISH} "Your data was kept at:"

; ---------------------------------------------------------------------------
; Main application (required)
; ---------------------------------------------------------------------------
Section "$(SEC_MAIN)"
  SectionIn RO

  ; Stop a running instance so files can be replaced cleanly.
  ExecWait 'taskkill /IM agentlens.exe /F' $0

  SetOutPath "$INSTDIR"
  File /r "release\installer\app\*"

  ; Remember install location and choices for repair/uninstall.
  WriteRegStr HKCU "${REG_KEY}" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "${REG_KEY}" "Version" "${APP_VERSION}"
  StrCpy $DesktopShortcutChoice 0
  StrCpy $StartMenuShortcutChoice 0
  StrCpy $AutoStartChoice 0
  StrCpy $LaunchChoice 0
  ${If} ${SectionIsSelected} `${SEC_IDX_DESKTOP}`
    StrCpy $DesktopShortcutChoice 1
  ${EndIf}
  ${If} ${SectionIsSelected} `${SEC_IDX_STARTMENU}`
    StrCpy $StartMenuShortcutChoice 1
  ${EndIf}
  ${If} ${SectionIsSelected} `${SEC_IDX_AUTOSTART}`
    StrCpy $AutoStartChoice 1
  ${EndIf}
  ${If} ${SectionIsSelected} `${SEC_IDX_LAUNCH}`
    StrCpy $LaunchChoice 1
  ${EndIf}
  WriteRegDWORD HKCU "${REG_KEY}" "DesktopShortcut" $DesktopShortcutChoice
  WriteRegDWORD HKCU "${REG_KEY}" "StartMenuShortcut" $StartMenuShortcutChoice
  WriteRegDWORD HKCU "${REG_KEY}" "AutoStart" $AutoStartChoice
  WriteRegDWORD HKCU "${REG_KEY}" "LaunchAfterInstall" $LaunchChoice

  ; Register uninstall entry (Add/Remove Programs).
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayName" "AgentLens ${APP_VERSION}"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayVersion" "${APP_VERSION}"
  WriteRegStr HKCU "${UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\agentlens.exe,0"
  WriteRegStr HKCU "${UNINST_KEY}" "Publisher" "AgentLens"
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoRepair" 1

  WriteUninstaller "$INSTDIR\uninstall.exe"
SectionEnd

; ---------------------------------------------------------------------------
; Optional components
; ---------------------------------------------------------------------------
Section "$(SEC_DESKTOP)"
  ; Shortcuts are created in the desktop section after the main files exist.
  CreateShortCut "$DESKTOP\AgentLens.lnk" "$INSTDIR\agentlens.exe" "" "$INSTDIR\agentlens.exe" 0
SectionEnd

Section "$(SEC_STARTMENU)"
  CreateDirectory "$SMPROGRAMS\AgentLens"
  CreateShortCut "$SMPROGRAMS\AgentLens\AgentLens.lnk" "$INSTDIR\agentlens.exe" "" "$INSTDIR\agentlens.exe" 0
  CreateShortCut "$SMPROGRAMS\AgentLens\Uninstall AgentLens.lnk" "$INSTDIR\uninstall.exe" "" "$INSTDIR\uninstall.exe" 0
SectionEnd

Section "$(SEC_AUTOSTART)"
  WriteRegStr HKCU "${RUN_KEY}" "AgentLens" '"$INSTDIR\agentlens.exe" --no-open'
SectionEnd

Section "$(SEC_LAUNCH)"
  ; Launch immediately after installation completes.
  Exec '"$INSTDIR\agentlens.exe"'
SectionEnd

; ---------------------------------------------------------------------------
; Installer init: offer to uninstall a previous copy before reinstalling.
; ---------------------------------------------------------------------------
Function .onInit
  ReadRegStr $0 HKCU "${REG_KEY}" "InstallDir"
  ${If} $0 != ""
    StrCpy $INSTDIR $0
  ${EndIf}
  ReadRegStr $ExistingUninstaller HKCU "${UNINST_KEY}" "UninstallString"
  ${If} $ExistingUninstaller != ""
    ; In silent mode, skip the prompt and let the new files overwrite in place.
    IfSilent skip_uninstall 0
      MessageBox MB_YESNO "检测到已安装的 AgentLens。是否先卸载旧版本？$\n检测到已安装的 AgentLens，建议先卸载再安装。" IDYES do_uninstall IDNO skip_uninstall
    do_uninstall:
      ExecWait $ExistingUninstaller
    skip_uninstall:
  ${EndIf}
FunctionEnd

; ---------------------------------------------------------------------------
; Uninstaller
; ---------------------------------------------------------------------------
Section "Uninstall"
  ExecWait 'taskkill /IM agentlens.exe /F' $0

  ReadRegDWORD $0 HKCU "${REG_KEY}" "DesktopShortcut"
  ${If} $0 == 1
    Delete "$DESKTOP\AgentLens.lnk"
  ${EndIf}
  ReadRegDWORD $0 HKCU "${REG_KEY}" "StartMenuShortcut"
  ${If} $0 == 1
    Delete "$SMPROGRAMS\AgentLens\AgentLens.lnk"
    Delete "$SMPROGRAMS\AgentLens\Uninstall AgentLens.lnk"
    RMDir /r "$SMPROGRAMS\AgentLens"
  ${EndIf}
  ReadRegDWORD $0 HKCU "${REG_KEY}" "AutoStart"
  ${If} $0 == 1
    DeleteRegValue HKCU "${RUN_KEY}" "AgentLens"
  ${EndIf}

  ; Remove installed program files only. User data lives in %APPDATA%\AgentLens
  ; and is intentionally NOT deleted.
  Delete "$INSTDIR\uninstall.exe"
  RMDir /r "$INSTDIR"

  DeleteRegKey HKCU "${UNINST_KEY}"
  DeleteRegKey HKCU "${REG_KEY}"

  IfSilent 0 +2
    Abort
  MessageBox MB_OK "$(DATA_KEPT)$APPDATA\AgentLens"
SectionEnd