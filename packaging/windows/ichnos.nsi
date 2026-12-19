; NSIS installer definition for Ichnos (Windows x64).
; Built by packaging/build_windows.ps1 with:
;   makensis /DAPP_VERSION=<ver> /DSOURCE=<staged dir> /DOUTFILE=<out.exe> ichnos.nsi

Unicode true

!include "MUI2.nsh"

!ifndef APP_VERSION
    !define APP_VERSION "1.2.0"
!endif
!ifndef SOURCE
    !error "SOURCE must point to the staged Ichnos directory"
!endif
!ifndef OUTFILE
    !define OUTFILE "Ichnos-Setup.exe"
!endif

Name "Ichnos ${APP_VERSION}"
OutFile "${OUTFILE}"
InstallDir "$LOCALAPPDATA\Programs\Ichnos"
InstallDirRegKey HKCU "Software\Ichnos" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma

!define MUI_ICON "${__FILEDIR__}\..\..\resources\packaging\ichnos.ico"
!define MUI_UNICON "${__FILEDIR__}\..\..\resources\packaging\ichnos.ico"
!define MUI_ABORTWARNING

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${__FILEDIR__}\..\..\LICENSE"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "PortugueseBR"

Section "Ichnos" SecMain
    SetOutPath "$INSTDIR"
    File /r "${SOURCE}\*"

    WriteRegStr HKCU "Software\Ichnos" "InstallDir" "$INSTDIR"
    WriteUninstaller "$INSTDIR\Uninstall.exe"

    CreateDirectory "$SMPROGRAMS\Ichnos"
    CreateShortcut "$SMPROGRAMS\Ichnos\Ichnos.lnk" "$INSTDIR\ichnos-gui.exe"
    CreateShortcut "$SMPROGRAMS\Ichnos\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
    CreateShortcut "$DESKTOP\Ichnos.lnk" "$INSTDIR\ichnos-gui.exe"

    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ichnos" "DisplayName" "Ichnos ${APP_VERSION}"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ichnos" "DisplayVersion" "${APP_VERSION}"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ichnos" "Publisher" "Ichnos Contributors"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ichnos" "DisplayIcon" "$INSTDIR\ichnos-gui.exe"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ichnos" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ichnos" "NoModify" 1
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ichnos" "NoRepair" 1
SectionEnd

Section "Uninstall"
    Delete "$DESKTOP\Ichnos.lnk"
    RMDir /r "$SMPROGRAMS\Ichnos"
    RMDir /r "$INSTDIR"
    DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Ichnos"
    DeleteRegKey HKCU "Software\Ichnos"
SectionEnd

Function .onInstSuccess
    MessageBox MB_YESNO|MB_ICONINFORMATION "Ichnos ${APP_VERSION} has been installed.$\n$\nLaunch Ichnos now?" IDNO +2
    ExecShell "open" "$INSTDIR\ichnos-gui.exe"
FunctionEnd
