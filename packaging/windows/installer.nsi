; Kmessaging for Windows: the installer (NSIS, built by build-windows.sh).
; For all users, as administrator (UAC): into Program Files\<name>, a Start
; menu entry, an uninstaller in Settings > Apps and the update service
; (<exe>-update.exe, src/update/updateservice.cpp), which later runs this
; installer silently (/S /UPDATE) to put in a signed update without asking
; for administrator rights. An install of 0.6's per-user installer
; (%LOCALAPPDATA%\Programs) is moved here. makensis gets:
;   -DVERSION=0.6.0 -DDISPLAY="Kmessaging" -DEXE=kmessaging -DBRIDGED=kmessaging-bridged
;   -DBRIDGE=kmessaging-bridge.dll
;   -DSRC=<deployed folder> -DOUTFILE=<installer.exe> -DICON=<.ico>
Unicode true
ManifestDPIAware true
SetCompressor /SOLID lzma
RequestExecutionLevel admin

!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "x64.nsh"

; the other flavour (stable for dev, dev for stable)
!if "${EXE}" == "kmessaging"
    !define OTHER_EXE "kmessaging-dev"
!else
    !define OTHER_EXE "kmessaging"
!endif
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${EXE}"

Name "${DISPLAY}"
OutFile "${OUTFILE}"
InstallDir "$PROGRAMFILES64\${DISPLAY}"
InstallDirRegKey HKLM "Software\${EXE}" "InstallDir"
BrandingText "${DISPLAY} ${VERSION}"

!define MUI_ICON "${ICON}"
!define MUI_UNICON "${ICON}"
!define MUI_ABORTWARNING
; started through Explorer: as the user, not as the administrator this runs as
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_FUNCTION RunApp

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${SRC}\LICENSE.txt"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Polish"

LangString Needs64 ${LANG_ENGLISH} "${DISPLAY} needs 64-bit Windows 10 or newer."
LangString Needs64 ${LANG_POLISH} "${DISPLAY} wymaga 64-bitowego Windows 10 lub nowszego."
LangString CloseApp ${LANG_ENGLISH} "${DISPLAY} is running. It will be closed to go on."
LangString CloseApp ${LANG_POLISH} "${DISPLAY} jest uruchomiony. Zostanie zamknięty, aby kontynuować."

Var Updating
Var Aside

LangString InUse ${LANG_ENGLISH} "${DISPLAY}'s files could not be replaced; the version you had stays. Restart the computer and try again."
LangString InUse ${LANG_POLISH} "Nie udało się podmienić plików ${DISPLAY}; zostaje dotychczasowa wersja. Uruchom komputer ponownie i spróbuj jeszcze raz."

; a program or library that may still be in use (the app takes a while to end,
; the update service runs this installer): Windows lets it be renamed, not
; overwritten. Under a name of this run, so an older one still there is no
; hindrance; tried for ten seconds
!macro PutAside FILE
    ${If} ${FileExists} "$INSTDIR\${FILE}"
        StrCpy $R9 0
        ${Do}
            ClearErrors
            Rename "$INSTDIR\${FILE}" "$INSTDIR\${FILE}.$Aside.old"
            ${IfNot} ${Errors}
                ${ExitDo}
            ${EndIf}
            IntOp $R9 $R9 + 1
            Sleep 500
        ${LoopUntil} $R9 >= 20
    ${EndIf}
!macroend
!macro PutBack FILE
    ${If} ${FileExists} "$INSTDIR\${FILE}.$Aside.old"
        Delete "$INSTDIR\${FILE}"
        Rename "$INSTDIR\${FILE}.$Aside.old" "$INSTDIR\${FILE}"
    ${EndIf}
!macroend

VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=${LANG_ENGLISH} "ProductName" "${DISPLAY}"
VIAddVersionKey /LANG=${LANG_ENGLISH} "FileDescription" "${DISPLAY} installer"
VIAddVersionKey /LANG=${LANG_ENGLISH} "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=${LANG_ENGLISH} "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=${LANG_ENGLISH} "LegalCopyright" "GPL-3.0-or-later"

; the app (and the bridge daemon it had until 0.9), before their files are replaced or removed
!macro CloseRunning
    nsExec::Exec 'taskkill /F /IM "${EXE}.exe"'
    nsExec::Exec 'taskkill /F /IM "${EXE}-weblogin.exe"'
    nsExec::Exec 'taskkill /F /IM "${BRIDGED}.exe"'
    Sleep 500
!macroend

; the old per-user install of this user (0.6's installer): its files,
; shortcut and entries go, its autostart entry is pointed here
Function MoveOldInstall
    SetShellVarContext current
    StrCpy $1 "$LOCALAPPDATA\Programs\${DISPLAY}"
    StrCmp $1 $INSTDIR done
    IfFileExists "$1\${EXE}.exe" 0 done
        RMDir /r "$1"
        Delete "$SMPROGRAMS\${DISPLAY}.lnk"
        DeleteRegKey HKCU "${UNINST_KEY}"
        DeleteRegKey HKCU "Software\${EXE}"
        ReadRegStr $2 HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "${DISPLAY}"
        StrCmp $2 "" done
        WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "${DISPLAY}" '"$INSTDIR\${EXE}.exe" --hidden'
    done:
    SetShellVarContext all
FunctionEnd

Function .onInit
    ${IfNot} ${RunningX64}
        MessageBox MB_ICONSTOP|MB_OK "$(Needs64)"
        Abort
    ${EndIf}
    SetRegView 64
    SetShellVarContext all
    ; (InstallDirRegKey reads the 32-bit view: the folder of an earlier
    ; install read again from the 64-bit one, where it is written)
    ReadRegStr $R0 HKLM "Software\${EXE}" "InstallDir"
    StrCmp $R0 "" +2
        StrCpy $INSTDIR $R0
    ; run by the update service: silent, nothing to ask
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/UPDATE" $1
    ${IfNot} ${Errors}
        StrCpy $Updating 1
    ${Else}
        !insertmacro MUI_LANGDLL_DISPLAY
    ${EndIf}
FunctionEnd

Function RunApp
    Exec '"$WINDIR\explorer.exe" "$INSTDIR\${EXE}.exe"'
FunctionEnd

Function un.onInit
    SetRegView 64
    SetShellVarContext all
FunctionEnd

Section "Install"
    !insertmacro CloseRunning
    StrCmp $Updating 1 +2
        Call MoveOldInstall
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
        ; (the bridge was a program until 0.9)
        Delete "$INSTDIR\${BRIDGED}.exe"
    fresh:
    SetOutPath "$INSTDIR"
    Delete "$INSTDIR\*.old"
    System::Call 'kernel32::GetTickCount() i .s'
    Pop $Aside
    !insertmacro PutAside "${EXE}.exe"
    !insertmacro PutAside "${BRIDGE}"
    !insertmacro PutAside "${EXE}-weblogin.exe"
    !insertmacro PutAside "${EXE}-update.exe"
    ; silent, a file that can't be written is passed over and only the error
    ; flag tells: then all of it goes back, and the update service hears of it
    ClearErrors
    File /r "${SRC}\*.*"
    StrCpy $R8 0
    ${If} ${Errors}
        StrCpy $R8 1
    ${EndIf}
    ${GetFileVersion} "$INSTDIR\${EXE}.exe" $R9
    ${If} $R9 != "${VERSION}.0"
        StrCpy $R8 1
    ${EndIf}
    ${If} $R8 = 1
        !insertmacro PutBack "${EXE}.exe"
        !insertmacro PutBack "${BRIDGE}"
        !insertmacro PutBack "${EXE}-weblogin.exe"
        !insertmacro PutBack "${EXE}-update.exe"
        MessageBox MB_ICONSTOP|MB_OK "$(InUse)" /SD IDOK
        SetErrorLevel 3
        Quit
    ${EndIf}
    ; (one still running stays until the update service's next start)
    Delete "$INSTDIR\*.old"
    ; the big programs kept compressed on the disk by Windows itself (10 and
    ; later, NTFS): it reads and unpacks only the parts in use, and to
    ; everyone else they look as they are. Where it can't, they stay as they
    ; are. (Sysnative: the 64-bit one, from this 32-bit installer)
    StrCpy $0 "$WINDIR\Sysnative\compact.exe"
    IfFileExists $0 +2
        StrCpy $0 "$SYSDIR\compact.exe"
    nsExec::Exec /TIMEOUT=120000 '"$0" /c /i /q /exe:xpress16k "$INSTDIR\${EXE}.exe" "$INSTDIR\${BRIDGE}"'
    Pop $0
    ; (re)registered: any user may start it, nothing more
    nsExec::ExecToLog '"$INSTDIR\${EXE}-update.exe" --install'

    CreateShortCut "$SMPROGRAMS\${DISPLAY}.lnk" "$INSTDIR\${EXE}.exe" "" "$INSTDIR\${EXE}.exe" 0

    WriteUninstaller "$INSTDIR\uninstall.exe"
    WriteRegStr HKLM "Software\${EXE}" "InstallDir" "$INSTDIR"
    WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${DISPLAY}"
    WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\${EXE}.exe"
    WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "Damian Kantorski"
    WriteRegStr HKLM "${UNINST_KEY}" "URLInfoAbout" "https://github.com/DamianKantorski/Kmessaging"
    WriteRegStr HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
    WriteRegStr HKLM "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
    WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
    WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1
    ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
    WriteRegDWORD HKLM "${UNINST_KEY}" "EstimatedSize" $0

    ; run by the other flavour's update service as the app goes over to this
    ; one (/FROMOTHER: Kmessaging dev -> Kmessaging, or back): the other
    ; install removed; its accounts move over when this app first starts
    ; (Updater::takeOverFromOther). Its service is running this installer,
    ; so its program goes at the next restart.
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/FROMOTHER" $1
    ${IfNot} ${Errors}
        ReadRegStr $R1 HKLM "Software\${OTHER_EXE}" "InstallDir"
        ${If} $R1 != ""
        ${AndIf} ${FileExists} "$R1\uninstall.exe"
            ExecWait '"$R1\uninstall.exe" /S _?=$R1'
            Delete "$R1\uninstall.exe"
            RMDir /r /REBOOTOK "$R1"
        ${EndIf}
    ${EndIf}
SectionEnd

; the program only: the accounts and messages (%LOCALAPPDATA%\${EXE},
; %LOCALAPPDATA%\${BRIDGED}) stay, as an uninstall elsewhere leaves them
Section "Uninstall"
    nsExec::ExecToLog '"$INSTDIR\${EXE}-update.exe" --uninstall'
    !insertmacro CloseRunning
    Delete "$SMPROGRAMS\${DISPLAY}.lnk"
    ; its autostart (Settings > Autostart writes it; this user's)
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "${DISPLAY}"
    DeleteRegKey HKLM "${UNINST_KEY}"
    DeleteRegKey HKLM "Software\${EXE}"
    RMDir /r "$INSTDIR"
SectionEnd
