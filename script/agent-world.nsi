; Release builds pin these exact script bytes before the signing step.
Unicode true
Name "Agent World"
OutFile "${OUTPUT}"
RequestExecutionLevel user
SetCompressor /SOLID lzma
ManifestDPIAware true
InstallDir "$LOCALAPPDATA\Programs\Agent World\Desktop"
!define UNINSTALL "Software\Microsoft\Windows\CurrentVersion\Uninstall\AgentWorld"
!include "x64.nsh"
!ifdef SIGNER
  !uninstfinalize '"${SIGNER}" sign /sha1 ${THUMBPRINT} /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 "%1"' = 0
!endif
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "Agent World requires 64-bit Windows." /SD IDOK
    Abort
  ${EndIf}
FunctionEnd

Section
  SetShellVarContext current
  StrCpy $INSTDIR "$LOCALAPPDATA\Programs\Agent World\Desktop"
  SetOutPath "$INSTDIR\bin"
  File "${STAGE}\bin\agent-world-window.exe"
  File "${STAGE}\bin\agent-world.exe"
  File "${STAGE}\bin\Jersey10-Regular.ttf"
  SetOutPath "$INSTDIR\bin\integrations\hermes"
  File "${STAGE}\bin\integrations\hermes\observe.py"
  SetOutPath "$INSTDIR\bin\integrations\openclaw"
  File "${STAGE}\bin\integrations\openclaw\index.js"
  File "${STAGE}\bin\integrations\openclaw\identity.js"
  File "${STAGE}\bin\integrations\openclaw\openclaw.plugin.json"
  File "${STAGE}\bin\integrations\openclaw\package.json"
  SetOutPath "$INSTDIR\bin\integrations\openclaw-client"
  File "${STAGE}\bin\integrations\openclaw-client\actions.mjs"
  File "${STAGE}\bin\integrations\openclaw-client\reviews.mjs"
  File "${STAGE}\bin\integrations\openclaw-client\gateway.mjs"
  File "${STAGE}\bin\integrations\openclaw-client\bridge.mjs"
  SetOutPath "$INSTDIR\licenses"
  File /r "${STAGE}\licenses\*"
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateShortcut "$SMPROGRAMS\Agent World.lnk" "$INSTDIR\bin\agent-world-window.exe"
  WriteRegStr HKCU "${UNINSTALL}" "DisplayName" "Agent World"
  WriteRegStr HKCU "${UNINSTALL}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINSTALL}" "DisplayIcon" "$INSTDIR\bin\agent-world-window.exe"
  WriteRegStr HKCU "${UNINSTALL}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKCU "${UNINSTALL}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTALL}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  SetShellVarContext current
  StrCpy $INSTDIR "$LOCALAPPDATA\Programs\Agent World\Desktop"
  Delete "$SMPROGRAMS\Agent World.lnk"
  Delete "$INSTDIR\bin\agent-world-window.exe"
  Delete "$INSTDIR\bin\agent-world.exe"
  Delete "$INSTDIR\bin\Jersey10-Regular.ttf"
  Delete "$INSTDIR\bin\integrations\hermes\observe.py"
  RMDir "$INSTDIR\bin\integrations\hermes"
  Delete "$INSTDIR\bin\integrations\openclaw\index.js"
  Delete "$INSTDIR\bin\integrations\openclaw\identity.js"
  Delete "$INSTDIR\bin\integrations\openclaw\openclaw.plugin.json"
  Delete "$INSTDIR\bin\integrations\openclaw\package.json"
  RMDir "$INSTDIR\bin\integrations\openclaw"
  Delete "$INSTDIR\bin\integrations\openclaw-client\actions.mjs"
  Delete "$INSTDIR\bin\integrations\openclaw-client\reviews.mjs"
  Delete "$INSTDIR\bin\integrations\openclaw-client\gateway.mjs"
  Delete "$INSTDIR\bin\integrations\openclaw-client\bridge.mjs"
  RMDir "$INSTDIR\bin\integrations\openclaw-client"
  RMDir "$INSTDIR\bin\integrations"
  RMDir "$INSTDIR\bin"
  RMDir /r "$INSTDIR\licenses"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNINSTALL}"
SectionEnd
