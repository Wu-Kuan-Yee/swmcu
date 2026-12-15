; NSIS installer script for swmcu (Windows x64 / arm64).
;
; Built by scripts/package-windows.ps1 after windeployqt has populated a staging
; directory. Required defines:
;   /DSTAGE_DIR=<absolute path to the windeployqt-deployed directory>
; Optional defines:
;   /DOUT_FILE=<installer path>       default: swmcu-setup.exe
;   /DAPP_VERSION=<version>           default: 1.0.0
;   /DAPP_VERSION_NUM=<a.b.c.d>       default: 1.0.0.0 (four numeric fields)
;   /DAPP_ARCH=<x86_64|arm64>         default: x86_64
;   /DAPP_ICON=<path to swmcu.ico>    default: NSIS stock icon
;
; Per-user install (no elevation) into %LOCALAPPDATA%\Programs\swmcu, with
; Start Menu and desktop shortcuts and a standard uninstaller entry.

Unicode true

!include "MUI2.nsh"
!include "FileFunc.nsh"

!ifndef APP_VERSION
    !define APP_VERSION "1.0.0"
!endif
!ifndef APP_VERSION_NUM
    !define APP_VERSION_NUM "1.0.0.0"
!endif
!ifndef APP_ARCH
    !define APP_ARCH "x86_64"
!endif
!ifndef OUT_FILE
    !define OUT_FILE "swmcu-setup.exe"
!endif
!ifndef STAGE_DIR
    !error "STAGE_DIR must be defined, for example: makensis /DSTAGE_DIR=C:\stage swmcu.nsi"
!endif

!define APP_NAME "swmcu"
!define APP_DISPLAY_NAME "swmcu"
!define APP_PUBLISHER "swmcu"
!define APP_EXE "swmcu.exe"
!define APP_REGKEY "Software\swmcu"
!define UNINSTALL_REGKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\swmcu"

Name "${APP_DISPLAY_NAME} ${APP_VERSION}"
Caption "${APP_DISPLAY_NAME} ${APP_VERSION} Setup"
OutFile "${OUT_FILE}"
InstallDir "$LOCALAPPDATA\Programs\swmcu"
InstallDirRegKey HKCU "${APP_REGKEY}" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma

VIProductVersion "${APP_VERSION_NUM}"
VIAddVersionKey /LANG=1033 "ProductName" "${APP_DISPLAY_NAME}"
VIAddVersionKey /LANG=1033 "FileDescription" "${APP_DISPLAY_NAME} Setup"
VIAddVersionKey /LANG=1033 "FileVersion" "${APP_VERSION}"
VIAddVersionKey /LANG=1033 "ProductVersion" "${APP_VERSION}"
VIAddVersionKey /LANG=1033 "CompanyName" "${APP_PUBLISHER}"
VIAddVersionKey /LANG=1033 "LegalCopyright" "Copyright (c) 2026 The swmcu Authors"

!define MUI_ABORTWARNING
!ifdef APP_ICON
    !define MUI_ICON "${APP_ICON}"
    !define MUI_UNICON "${APP_ICON}"
!endif

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\${APP_EXE}"
!define MUI_FINISHPAGE_RUN_TEXT "Run ${APP_DISPLAY_NAME}"
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Section "swmcu" SEC_MAIN
    SectionIn RO
    SetOutPath "$INSTDIR"
    File /r "${STAGE_DIR}\*.*"

    WriteUninstaller "$INSTDIR\uninstall.exe"

    CreateDirectory "$SMPROGRAMS\swmcu"
    CreateShortcut "$SMPROGRAMS\swmcu\swmcu.lnk" "$INSTDIR\${APP_EXE}" "" "$INSTDIR\${APP_EXE}" 0
    CreateShortcut "$SMPROGRAMS\swmcu\Uninstall swmcu.lnk" "$INSTDIR\uninstall.exe"
    CreateShortcut "$DESKTOP\swmcu.lnk" "$INSTDIR\${APP_EXE}" "" "$INSTDIR\${APP_EXE}" 0

    WriteRegStr HKCU "${APP_REGKEY}" "InstallDir" "$INSTDIR"
    WriteRegStr HKCU "${UNINSTALL_REGKEY}" "DisplayName" "${APP_DISPLAY_NAME}"
    WriteRegStr HKCU "${UNINSTALL_REGKEY}" "DisplayVersion" "${APP_VERSION}"
    WriteRegStr HKCU "${UNINSTALL_REGKEY}" "DisplayIcon" "$INSTDIR\${APP_EXE}"
    WriteRegStr HKCU "${UNINSTALL_REGKEY}" "Publisher" "${APP_PUBLISHER}"
    WriteRegStr HKCU "${UNINSTALL_REGKEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${UNINSTALL_REGKEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
    WriteRegStr HKCU "${UNINSTALL_REGKEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
    WriteRegDWORD HKCU "${UNINSTALL_REGKEY}" "NoModify" 1
    WriteRegDWORD HKCU "${UNINSTALL_REGKEY}" "NoRepair" 1

    ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
    IntFmt $0 "0x%08X" $0
    WriteRegDWORD HKCU "${UNINSTALL_REGKEY}" "EstimatedSize" "$0"
SectionEnd

Section "Uninstall"
    Delete "$DESKTOP\swmcu.lnk"
    RMDir /r "$SMPROGRAMS\swmcu"
    RMDir /r "$INSTDIR"
    DeleteRegKey HKCU "${UNINSTALL_REGKEY}"
    DeleteRegKey HKCU "${APP_REGKEY}"
SectionEnd
