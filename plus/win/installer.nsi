; Installer for the "KiCad Plus" fork. Lives next to a normal KiCad:
; own folder, own uninstall entry, no file associations, no admin rights.
; Defines from ../kp: STAGE, OUTFILE, VERSION, VERSION4
Unicode true
SetCompressor /SOLID lzma
SetCompressorDictSize 64
RequestExecutionLevel user
!include MUI2.nsh
!include FileFunc.nsh
!include LogicLib.nsh

!define PRODUCT "KiCad Plus"
!define ARP "Software\Microsoft\Windows\CurrentVersion\Uninstall\KiCadPlus"

Name "${PRODUCT} ${VERSION}"
OutFile "${OUTFILE}"
InstallDir "$LOCALAPPDATA\Programs\${PRODUCT}"
InstallDirRegKey HKCU "${ARP}" "InstallLocation"
BrandingText "${PRODUCT} ${VERSION}"
VIProductVersion "${VERSION4}"
VIAddVersionKey ProductName "${PRODUCT}"
VIAddVersionKey ProductVersion "${VERSION}"
VIAddVersionKey FileVersion "${VERSION}"
VIAddVersionKey FileDescription "${PRODUCT} installer"
VIAddVersionKey LegalCopyright "KiCad Developers, GPL-3.0-or-later"

!define MUI_ICON "${ICON}"
!define MUI_UNICON "${ICON}"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TEXT "$(WelcomeText)"
; With /UPDATE (KiCad Plus updates itself) only the progress is shown.
!define MUI_PAGE_CUSTOMFUNCTION_PRE SkipIfUpdate
!insertmacro MUI_PAGE_WELCOME
!define MUI_PAGE_CUSTOMFUNCTION_PRE SkipIfUpdate
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\kicad.exe"
!define MUI_PAGE_CUSTOMFUNCTION_PRE SkipIfUpdate
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
; The first one is used on a Windows in any other language
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Dutch"

LangString WelcomeText ${LANG_DUTCH} "Dit is een eigen versie van KiCad met extra gereedschap (Ripup, Change, Show). Hij komt naast een gewone KiCad te staan: eigen map, eigen instellingen, en dubbelklikken op een KiCad-bestand blijft de gewone KiCad openen."
LangString WelcomeText ${LANG_ENGLISH} "This is a modified KiCad with extra tools (Ripup, Change, Show). It lives next to a normal KiCad: own folder, own settings, and double-clicking a KiCad file still opens the normal KiCad."
LangString InUse ${LANG_DUTCH} "KiCad Plus is nog open. Sluit alle vensters en probeer het opnieuw."
LangString InUse ${LANG_ENGLISH} "KiCad Plus is still running. Close all its windows and try again."
LangString NotEmpty ${LANG_DUTCH} "Deze map bestaat al en is niet leeg. Kies een andere of een lege map."
LangString NotEmpty ${LANG_ENGLISH} "This folder already exists and is not empty. Choose another or an empty folder."

Var IsUpdate
Function .onInit
    StrCpy $IsUpdate 0
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/UPDATE" $1
    ${IfNot} ${Errors}
        StrCpy $IsUpdate 1
        SetAutoClose true
    ${EndIf}
FunctionEnd
Function SkipIfUpdate
    ${If} $IsUpdate == 1
        Abort
    ${EndIf}
FunctionEnd
Function .onInstSuccess
    ${If} $IsUpdate == 1
        Exec '"$INSTDIR\bin\kicad.exe"'
    ${EndIf}
FunctionEnd

; KiCad Plus is closing while it starts its update: wait for that, at most a minute.
; After that the user can close what is still open and try again.
Function WaitUntilClosed
    StrCpy $4 0
    ${Do}
        StrCpy $3 0
        FindFirst $0 $1 "$INSTDIR\bin\*.exe"
        ${DoWhile} $1 != ""
            ClearErrors
            FileOpen $2 "$INSTDIR\bin\$1" a
            ${If} ${Errors}
                StrCpy $3 1
            ${Else}
                FileClose $2
            ${EndIf}
            FindNext $0 $1
        ${Loop}
        FindClose $0
        ${If} $3 == 0
            Return
        ${EndIf}
        Sleep 500
        IntOp $4 $4 + 1
        ${If} $4 >= 120
            MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(InUse)" /SD IDCANCEL IDRETRY again
            Return
            again:
            StrCpy $4 0
        ${EndIf}
    ${Loop}
FunctionEnd

; A running program keeps its .exe locked, so opening it for writing fails.
!macro CHECK_IN_USE un
Function ${un}CheckInUse
    FindFirst $0 $1 "$INSTDIR\bin\*.exe"
    ${DoWhile} $1 != ""
        ClearErrors
        FileOpen $2 "$INSTDIR\bin\$1" a
        ${If} ${Errors}
            FindClose $0
            MessageBox MB_OK|MB_ICONSTOP "$(InUse)" /SD IDOK
            SetErrorLevel 3
            Abort
        ${EndIf}
        FileClose $2
        FindNext $0 $1
    ${Loop}
    FindClose $0
FunctionEnd
!macroend
!insertmacro CHECK_IN_USE ""
!insertmacro CHECK_IN_USE "un."

; Remove exactly what the manifest of that installation lists. A directory only
; goes when it is empty, apart from bytecode that Python wrote itself.
!macro REMOVE_FILES un
Function ${un}RemoveFiles
    ClearErrors
    FileOpen $0 "$INSTDIR\install-manifest.txt" r
    ${If} ${Errors}
        Return
    ${EndIf}
    ; Copy first: the manifest lists itself too.
    FileClose $0
    ; A silent uninstaller has no $PLUGINSDIR until it is asked for.
    InitPluginsDir
    ClearErrors
    CopyFiles /SILENT "$INSTDIR\install-manifest.txt" "$PLUGINSDIR\manifest.txt"
    FileOpen $0 "$PLUGINSDIR\manifest.txt" r
    ${If} ${Errors}
        ; Stop here: going on would drop the uninstall entry and leave all files.
        SetErrorLevel 5
        Abort
    ${EndIf}
    FileReadUTF16LE $0 $1
    ${DoWhile} $1 != ""
        StrCpy $1 $1 -2 ; without CR LF
        StrCpy $2 $1 1
        StrCpy $3 $1 "" 1
        ${If} $2 == "F"
            Delete "$INSTDIR\$3"
        ${ElseIf} $2 == "D"
            Delete "$INSTDIR\$3\__pycache__\*.pyc"
            RMDir "$INSTDIR\$3\__pycache__"
            RMDir "$INSTDIR\$3"
        ${EndIf}
        ClearErrors
        FileReadUTF16LE $0 $1
    ${Loop}
    FileClose $0
FunctionEnd
!macroend
!insertmacro REMOVE_FILES ""
!insertmacro REMOVE_FILES "un."

Section "-main"
    InitPluginsDir
    ${If} ${FileExists} "$INSTDIR\install-manifest.txt"
        ; Update: clear the previous version first, so no stale files stay behind.
        ${If} $IsUpdate == 1
            Call WaitUntilClosed
        ${EndIf}
        Call CheckInUse
        Call RemoveFiles
    ${Else}
        ${DirState} "$INSTDIR" $0
        ${If} $0 == 1
            MessageBox MB_OK|MB_ICONSTOP "$(NotEmpty)" /SD IDOK
            SetErrorLevel 4
            Abort
        ${EndIf}
    ${EndIf}

    SetOutPath "$INSTDIR"
    File /r "${STAGE}/*"
    WriteUninstaller "$INSTDIR\uninstall.exe"

    SetOutPath "$INSTDIR\bin"
    CreateDirectory "$SMPROGRAMS\${PRODUCT}"
    CreateShortcut "$SMPROGRAMS\${PRODUCT}\${PRODUCT}.lnk" "$INSTDIR\bin\kicad.exe"
    CreateShortcut "$SMPROGRAMS\${PRODUCT}\${PRODUCT} PCB Editor.lnk" "$INSTDIR\bin\pcbnew.exe"
    CreateShortcut "$SMPROGRAMS\${PRODUCT}\${PRODUCT} Schematic Editor.lnk" "$INSTDIR\bin\eeschema.exe"
    CreateShortcut "$SMPROGRAMS\${PRODUCT}\${PRODUCT} Gerber Viewer.lnk" "$INSTDIR\bin\gerbview.exe"
    CreateShortcut "$DESKTOP\${PRODUCT}.lnk" "$INSTDIR\bin\kicad.exe"

    WriteRegStr HKCU "${ARP}" "DisplayName" "${PRODUCT}"
    WriteRegStr HKCU "${ARP}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "${ARP}" "Publisher" "KiCad Plus"
    WriteRegStr HKCU "${ARP}" "DisplayIcon" "$INSTDIR\bin\kicad.exe"
    WriteRegStr HKCU "${ARP}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${ARP}" "UninstallString" '"$INSTDIR\uninstall.exe"'
    WriteRegStr HKCU "${ARP}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
    WriteRegDWORD HKCU "${ARP}" "NoModify" 1
    WriteRegDWORD HKCU "${ARP}" "NoRepair" 1
    WriteRegDWORD HKCU "${ARP}" "EstimatedSize" ${SIZE_KB}
SectionEnd

Section "Uninstall"
    Call un.CheckInUse
    Call un.RemoveFiles
    Delete "$INSTDIR\uninstall.exe"
    SetOutPath "$TEMP"
    RMDir "$INSTDIR"
    Delete "$SMPROGRAMS\${PRODUCT}\${PRODUCT}.lnk"
    Delete "$SMPROGRAMS\${PRODUCT}\${PRODUCT} PCB Editor.lnk"
    Delete "$SMPROGRAMS\${PRODUCT}\${PRODUCT} Schematic Editor.lnk"
    Delete "$SMPROGRAMS\${PRODUCT}\${PRODUCT} Gerber Viewer.lnk"
    RMDir "$SMPROGRAMS\${PRODUCT}"
    Delete "$DESKTOP\${PRODUCT}.lnk"
    DeleteRegKey HKCU "${ARP}"
SectionEnd
