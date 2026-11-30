; SVG Preview - SVG thumbnails for Windows Explorer, rendered with resvg.
; Based on SVG Explorer Extension (SVG See) by Tibold Kandrai,
; https://github.com/tibold/svg-explorer-extension
#ifndef arch
; Default to x64 if nothing was defined.
#define arch 'x64'
#endif
[Setup]
; NOTE: The value of AppId uniquely identifies this application.
; Do not use the same AppId value in installers for other applications.
; (To generate a new GUID, click Tools | Generate GUID inside the IDE.)
AppId={{0C3C0E1A-DDC9-4E6F-9F0B-66FCC9C0437C}
AppMutex=github_sicksartori_svg_preview
AppName="SVG Preview"
AppVersion="2.0.2"
AppVerName="SVG Preview 2.0.2"
AppPublisher="Gabriel Sartori"
AppPublisherURL=https://github.com/SickSartori/svg-preview
AppSupportURL=https://github.com/SickSartori/svg-preview/issues
AppUpdatesURL=https://github.com/SickSartori/svg-preview/releases
DefaultGroupName="SvgPreview"
OutputDir=..\var\installer
OutputBaseFilename="svg_preview_{#arch}"
SetupIconFile=assets\SvgPreview.ico
; The logo at the top right of the wizard, one size per display scaling (rendered from docs/logo.svg).
WizardSmallImageFile=assets\wizard-small-100.png,assets\wizard-small-125.png,assets\wizard-small-150.png,assets\wizard-small-175.png,assets\wizard-small-200.png,assets\wizard-small-250.png
UninstallDisplayIcon={app}\SvgPreview.ico
Compression=lzma2/max
SolidCompression=yes
ChangesAssociations=yes
; With /DSign (Build.ps1 -Sign): the installer and the uninstaller inside it are code signed.
#ifdef Sign
SignTool=sign
SignedUninstaller=yes
#endif
; This is to support both IS 5 and 6
#if arch == 'x64' || arch == 'arm64'
#ifdef commonpf64
DefaultDirName="{commonpf64}\SvgPreview"
#else
DefaultDirName="{pf64}\SvgPreview"
#endif
#else
#ifdef commonpf32
DefaultDirName="{commonpf32}\SvgPreview"
#else
DefaultDirName="{pf32}\SvgPreview"
#endif
#endif

#if arch == "x64"
; x64os, not x64compatible: Explorer on ARM64 Windows is native and cannot load an x64 DLL.
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
#elif arch == "arm64"
; Native ARM64 build for the native ARM64 Explorer.
ArchitecturesAllowed=arm64
ArchitecturesInstallIn64BitMode=arm64
#else
ArchitecturesInstallIn64BitMode=
#endif

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"; LicenseFile: "..\LICENSE.md"

[Files]
; NOTE: Don't use "Flags: ignoreversion" on any shared system files
Source: "..\var\dist\{#arch}\release\SvgPreview.dll"; DestDir: "{app}"; Flags: regserver
Source: "assets\SvgPreview.ico"; DestDir: "{app}";
; Licenses
Source: "..\var\licenses\resvg-MIT.txt"; DestDir: "{app}\license\";
Source: "..\var\licenses\resvg-APACHE.txt"; DestDir: "{app}\license\";
Source: "..\LICENSE.md"; DestDir: "{app}\license\";

[Tasks]
; Read by the DLL as ThumbnailBackground; HKCU\Software\SvgPreview overrides it per user.
Name: "bgnone"; Description: "Transparent (default)"; GroupDescription: "Thumbnail background, so white or light icons stay visible:"; Flags: exclusive
Name: "bgchecker"; Description: "Checkerboard"; GroupDescription: "Thumbnail background, so white or light icons stay visible:"; Flags: exclusive unchecked
Name: "bglight"; Description: "Light gray"; GroupDescription: "Thumbnail background, so white or light icons stay visible:"; Flags: exclusive unchecked
Name: "bgdark"; Description: "Dark gray"; GroupDescription: "Thumbnail background, so white or light icons stay visible:"; Flags: exclusive unchecked

[Registry]
Root: HKLM; Subkey: "Software\SvgPreview"; Flags: uninsdeletekey
Root: HKLM; Subkey: "Software\SvgPreview"; ValueType: dword; ValueName: "ThumbnailBackground"; ValueData: 0; Tasks: bgnone
Root: HKLM; Subkey: "Software\SvgPreview"; ValueType: dword; ValueName: "ThumbnailBackground"; ValueData: 1; Tasks: bgchecker
Root: HKLM; Subkey: "Software\SvgPreview"; ValueType: dword; ValueName: "ThumbnailBackground"; ValueData: 2; Tasks: bglight
Root: HKLM; Subkey: "Software\SvgPreview"; ValueType: dword; ValueName: "ThumbnailBackground"; ValueData: 3; Tasks: bgdark

[Code]

// Runs the given uninstaller silently if its registry entry exists.
Procedure UninstallIfPresent(UninstallKey: String);
Var
  ResultCode: Integer;
  Uninstaller: String;
Begin
  If RegQueryStringValue(HKLM, UninstallKey, 'UninstallString', Uninstaller) Then Begin
    Exec(RemoveQuotes(Uninstaller), ' /SILENT', '', SW_SHOWNORMAL, ewWaitUntilTerminated, ResultCode);
  End;
End;

// Automatically uninstalls previously installed versions. The DLL links the
// C runtime statically, so no VC redistributable is needed (issue tibold#75).
// IMPORTANT NOTE: AppIds are hardcoded below, since ExpandConstant did not want to substitute them!
Procedure CurStepChanged(CurStep: TSetupStep);
Begin
  If (CurStep = ssInstall) Then Begin
    // Previous SVG Preview versions
    UninstallIfPresent('Software\Microsoft\Windows\CurrentVersion\Uninstall\{0C3C0E1A-DDC9-4E6F-9F0B-66FCC9C0437C}_is1');
    // Legacy SVG See (upstream), which would otherwise keep a competing
    // thumbnail handler registered for .svg
    UninstallIfPresent('Software\Microsoft\Windows\CurrentVersion\Uninstall\{4CA20D9A-98AC-4DD6-9C16-7449F29AC08A}_is1');
  End;
End;
