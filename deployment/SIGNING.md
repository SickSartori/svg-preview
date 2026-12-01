# Code signing

Releases are Authenticode-signed with a Certum *Open Source Developer* code
signing certificate issued to Gabriel Sartori (issuer: Certum Code Signing
2021 CA). The private key lives in Certum's cloud and is reached through
SimplySign Desktop, so signing happens on the maintainer's PC, not in CI.

Three files are signed, all SHA-256 with Certum's RFC 3161 time stamp
(`http://time.certum.pl`), so the signatures stay valid after the certificate
expires:

- `SvgPreview.dll`, before it is packaged;
- the uninstaller that Inno Setup embeds in the installer;
- the installer itself.

Releases up to 2.0.1 are unsigned. An earlier attempt through the SignPath
Foundation OSS program was declined for lack of public reputation.

## Requirements

- SimplySign Desktop, logged in (the session exposes the certificate in the
  current user's certificate store; `Build.ps1` requires exactly one code
  signing certificate there).
- `signtool.exe` from the Windows SDK (the newest installed one is used).
- The usual build environment from the README.

## Cutting a signed release

1. Bump the version in `CMakeLists.txt` (`project(... VERSION ...)`) and in
   `deployment/SvgPreview.iss` (`AppVersion`, `AppVerName`).
2. Open the SimplySign Desktop session, then build and sign:

       pwsh .\deployment\Build.ps1 -Verbose -Architecture x64 -Sign

   The script signs and verifies the DLL, builds the installer with a signed
   uninstaller, signs it and verifies it again. It stops at the first
   signature that does not verify.
3. Check the result:

       Get-AuthenticodeSignature var\installer\svg_preview_x64.exe

4. Create the GitHub release for the tag and attach
   `var\installer\svg_preview_x64.exe`.
5. Update the winget manifest (`SickSartori.SvgPreview`) with the new
   installer URL and its SHA256. A signed file has a different hash, so never
   replace the installer of an already published version.
