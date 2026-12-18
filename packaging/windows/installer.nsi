; Kmessaging for Windows: the installer (NSIS, built by build-windows.sh).
; For the user who runs it, no administrator rights: into
; %LOCALAPPDATA%\Programs\<name>, a Start menu entry, an uninstaller in
; Settings > Apps. makensis gets:
;   -DVERSION=0.6.0 -DDISPLAY="Kmessaging" -DEXE=kmessaging -DBRIDGED=kmessaging-bridged
;   -DSRC=<deployed folder> -DOUTFILE=<installer.exe> -DICON=<.ico>
Unicode true
ManifestDPIAware true
SetCompressor /SOLID lzma
RequestExecutionLevel user

!include "MUI2.nsh"
!include "FileFunc.nsh"

!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${EXE}"

Name "${DISPLAY}"
OutFile "${OUTFILE}"
InstallDir "$LOCALAPPDATA\Programs\${DISPLAY}"
InstallDirRegKey HKCU "Software\${EXE}" "InstallDir"
BrandingText "${DISPLAY} ${VERSION}"

!define MUI_ICON "${ICON}"
!define MUI_UNICON "${ICON}"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\${EXE}.exe"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${SRC}\LICENSE.txt"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Polish"

LangString CloseApp ${LANG_ENGLISH} "${DISPLAY} is running. It will be closed to go on."
LangString CloseApp ${LANG_POLISH} "${DISPLAY} jest uruchomiony. Zostanie zamknięty, aby kontynuować."

VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=${LANG_ENGLISH} "ProductName" "${DISPLAY}"
VIAddVersionKey /LANG=${LANG_ENGLISH} "FileDescription" "${DISPLAY} installer"
VIAddVersionKey /LANG=${LANG_ENGLISH} "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=${LANG_ENGLISH} "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=${LANG_ENGLISH} "LegalCopyright" "GPL-3.0-or-later"

; the app and its bridge daemon, before their files are replaced or removed
!macro CloseRunning
    nsExec::Exec 'taskkill /F /IM "${EXE}.exe"'
    nsExec::Exec 'taskkill /F /IM "${BRIDGED}.exe"'
    Sleep 500
!macroend

Function .onInit
    !insertmacro MUI_LANGDLL_DISPLAY
FunctionEnd

Section "Install"
    !insertmacro CloseRunning
    ; what an older version left that this one no longer has
    RMDir /r "$INSTDIR\qml"
    RMDir /r "$INSTDIR\plugins"
    SetOutPath "$INSTDIR"
    File /r "${SRC}\*.*"

    CreateShortCut "$SMPROGRAMS\${DISPLAY}.lnk" "$INSTDIR\${EXE}.exe" "" "$INSTDIR\${EXE}.exe" 0

    WriteUninstaller "$INSTDIR\uninstall.exe"
    WriteRegStr HKCU "Software\${EXE}" "InstallDir" "$INSTDIR"
    WriteRegStr HKCU "${UNINST_KEY}" "DisplayName" "${DISPLAY}"
    WriteRegStr HKCU "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\${EXE}.exe"
    WriteRegStr HKCU "${UNINST_KEY}" "Publisher" "Damian Kantorski"
    WriteRegStr HKCU "${UNINST_KEY}" "URLInfoAbout" "https://github.com/DamianKantorski/Kmessaging"
    WriteRegStr HKCU "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
    WriteRegStr HKCU "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
    WriteRegDWORD HKCU "${UNINST_KEY}" "NoModify" 1
    WriteRegDWORD HKCU "${UNINST_KEY}" "NoRepair" 1
    ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
    WriteRegDWORD HKCU "${UNINST_KEY}" "EstimatedSize" $0
SectionEnd

; the program only: the accounts and messages (%LOCALAPPDATA%\${EXE},
; %LOCALAPPDATA%\${BRIDGED}) stay, as an uninstall elsewhere leaves them
Section "Uninstall"
    !insertmacro CloseRunning
    Delete "$SMPROGRAMS\${DISPLAY}.lnk"
    ; its autostart (Settings > Autostart writes it)
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "${DISPLAY}"
    DeleteRegKey HKCU "${UNINST_KEY}"
    DeleteRegKey HKCU "Software\${EXE}"
    RMDir /r "$INSTDIR"
SectionEnd
