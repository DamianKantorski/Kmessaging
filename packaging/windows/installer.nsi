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
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE DirLeave
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Polish"

LangString NotWritable ${LANG_ENGLISH} "This folder needs administrator rights (the installer runs as you). Choose a folder of your own, such as the one proposed."
LangString NotWritable ${LANG_POLISH} "Ten folder wymaga uprawnień administratora (instalator działa na Twoim koncie). Wybierz własny folder, np. proponowany."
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

; 0 in $0 when this user may write in $INSTDIR (made for the test, and
; removed again if it is empty)
Function TestWritable
    ClearErrors
    CreateDirectory "$INSTDIR"
    FileOpen $1 "$INSTDIR\.write-test" w
    IfErrors 0 +3
        StrCpy $0 1
        Goto +4
    FileClose $1
    Delete "$INSTDIR\.write-test"
    StrCpy $0 0
    RMDir "$INSTDIR"
FunctionEnd

Function .onInit
    !insertmacro MUI_LANGDLL_DISPLAY
    ; a folder remembered from an install done as administrator (Program
    ; Files) is not this user's: the default one instead
    Call TestWritable
    StrCmp $0 0 +2
        StrCpy $INSTDIR "$LOCALAPPDATA\Programs\${DISPLAY}"
FunctionEnd

Function DirLeave
    Call TestWritable
    StrCmp $0 0 +3
        MessageBox MB_ICONEXCLAMATION|MB_OK "$(NotWritable)"
        Abort
FunctionEnd

Section "Install"
    !insertmacro CloseRunning
    ; what an older version left that this one no longer has: up to 0.6 the
    ; app came as a folder of DLLs, now it is one .exe (only over our own
    ; earlier install, so a folder shared with others is left alone)
    IfFileExists "$INSTDIR\${EXE}.exe" 0 fresh
        RMDir /r "$INSTDIR\qml"
        RMDir /r "$INSTDIR\plugins"
        RMDir /r "$INSTDIR\data"
        RMDir /r "$INSTDIR\lib"
        RMDir /r "$INSTDIR\translations"
        Delete "$INSTDIR\qt.conf"
        Delete "$INSTDIR\ffmpeg.exe"
        Delete "$INSTDIR\ffprobe.exe"
        Delete "$INSTDIR\Qt6*.dll"
        Delete "$INSTDIR\KF6*.dll"
        Delete "$INSTDIR\lib*.dll"
        Delete "$INSTDIR\av*.dll"
        Delete "$INSTDIR\sw*.dll"
        Delete "$INSTDIR\tdjson.dll"
        Delete "$INSTDIR\zlib1.dll"
    fresh:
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
