# Changelog

## 2.1.0

### New
- **Preview pane.** `.svg` and `.svgz` files show in Explorer's preview pane (Alt+P), fitted to the pane on a checkerboard.
- **Dimensions.** Width and height appear in the details pane, tooltips and the Properties dialog, and can be added as sortable columns in the Details view.
- **Copy as PNG.** A context menu entry (on Windows 11 under *Show more options*) copies the file at 256, 512, 1024 or 2048 px, as PNG with transparency and as a bitmap on white.
- **Thumbnail background.** Transparent by default; the installer can set a checkerboard, light gray or dark gray background so white icons stay visible.
- **Windows on ARM.** A native ARM64 installer, `svg_preview_arm64.exe`.
- **Code signing.** The installer, its uninstaller and the DLL are signed with a Certum Open Source Developer certificate.

### Fixed
- White and light shapes no longer get a gray fringe in thumbnails (#1).

### Security
- An SVG can no longer make the extension read files it references in `<image href>`. A downloaded SVG pointing at a network share could otherwise make Windows send the user's network credentials (NTLM hash) when its thumbnail was shown.
- Parsing and rendering each stop after 5 seconds, and no more than eight run at once, so a huge or malicious SVG cannot stall Explorer.

### Other
- The installer is 3.4 MB instead of 27 MB: the C runtime is linked statically, so it no longer downloads and runs the Visual C++ redistributable.
- The x64 installer refuses to install on ARM64 Windows, where it could not work.
- New logo, also shown in the installer.
