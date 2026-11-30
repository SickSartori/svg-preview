[CmdletBinding()]
Param(
    [Parameter()]
    [string] $ProjectName = 'SvgPreview',

    [Parameter()]
    [ValidateSet('release', 'debug')]
    [string] $Configuration = 'release',

    [Parameter()]
    [ValidateSet('x86', 'x64', 'arm64')]
    [string] $Architecture = 'x64',

    # Tag of the resvg release used as the rendering engine.
    [Parameter()]
    [string] $ResvgVersion = 'v0.47.0',

    [Parameter()]
    [string] $ResvgRepository = 'https://github.com/linebender/resvg.git',

    # Which part of the build to run.
    #   All       - resvg + DLL + installer (local one-shot build)
    #   Dll       - resvg + DLL only (CI stops here to sign the DLL)
    #   Installer - vc_redist + licenses + installer, assuming the (signed)
    #               DLL is already present in the dist folder
    [Parameter()]
    [ValidateSet('All', 'Dll', 'Installer')]
    [string] $Stage = 'All',

    # Defaults to the first of the machine-wide and per-user Inno Setup 6 installs.
    [Parameter()]
    [string] $InnoSetupPath = (@("${env:ProgramFiles(x86)}\Inno Setup 6", "$env:ProgramFiles\Inno Setup 6",
                                 "$env:LOCALAPPDATA\Programs\Inno Setup 6") |
                               Where-Object { Test-Path (Join-Path $_ 'ISCC.exe') } | Select-Object -First 1),

    # Authenticode-sign the DLL, the installer and its uninstaller with the one
    # code signing certificate in the user's store (see deployment/SIGNING.md).
    [Parameter()]
    [switch] $Sign
)

$ErrorActionPreference = 'stop'

Import-Module (Join-Path $PSScriptRoot 'Modules/Utils.psd1')

$rootFolder = Resolve-Path (Join-Path $PSScriptRoot '..')

$distDir = Join-Path $rootFolder "var/dist/$Architecture/$Configuration"
$buildDir = Join-Path $rootFolder "var/build/$Architecture"
$resvgSrcDir = Join-Path $rootFolder 'var/resvg'
$resvgVendorDir = Join-Path $rootFolder 'SVGThumbnailExtension/thirdparty/resvg'
$licenseDir = Join-Path $rootFolder 'var/licenses'
$installerDir = Join-Path $rootFolder 'var/installer'
$installerPath = Join-Path $installerDir "svg_preview_$Architecture.exe"

$cmakeArchMap = @{
    'x86' = 'Win32';
    'x64' = 'x64';
    'arm64' = 'ARM64';
}
$rustTargetMap = @{
    'x86' = 'i686-pc-windows-msvc';
    'x64' = 'x86_64-pc-windows-msvc';
    'arm64' = 'aarch64-pc-windows-msvc';
}
$cmakeConfigMap = @{
    'release' = 'Release';
    'debug' = 'Debug';
}

function Find-CMake {
    $cmake = Get-Command cmake -ErrorAction SilentlyContinue
    if ($cmake) {
        return $cmake.Source
    }

    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) {
        throw 'cmake was not found on PATH and Visual Studio could not be located (vswhere missing).'
    }

    $vsPath = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vsPath) {
        throw 'No Visual Studio installation with C++ tools was found.'
    }

    $bundled = Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    if (-not (Test-Path $bundled)) {
        throw "Visual Studio found at '$vsPath' but it does not include CMake. Install the 'C++ CMake tools' component."
    }

    return $bundled
}

function Initialize-Environment {

    if ($Stage -ne 'Installer' -and -not (Get-Command cargo -ErrorAction SilentlyContinue)) {
        $cargoBin = Join-Path $env:USERPROFILE '.cargo\bin'
        if (Test-Path (Join-Path $cargoBin 'cargo.exe')) {
            $env:Path = "$cargoBin;$env:Path"
        }
        else {
            throw 'cargo (Rust) is required to build the resvg rendering engine. Install it from https://rustup.rs/.'
        }
    }

    if ($Stage -ne 'Installer') {
        $script:cmake = Find-CMake
        Write-Verbose "Using CMake at: $script:cmake"
    }

    if ($Stage -ne 'Dll') {
        # Setup "Inno Setup" build environment
        Use-InnoSetup -InstallPath $InnoSetupPath
    }

    if ($Sign) {
        $certificate = @(Get-ChildItem Cert:\CurrentUser\My -CodeSigningCert)
        if ($certificate.Count -ne 1) {
            throw "-Sign needs exactly one code signing certificate, found $($certificate.Count): is the SimplySign Desktop session open?"
        }
        $script:signtool = (Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\signtool.exe" |
                            Sort-Object FullName -Descending | Select-Object -First 1).FullName
        if (-not $script:signtool) {
            throw 'signtool.exe not found: it comes with the Windows SDK.'
        }
        # SHA-256 with Certum's RFC 3161 time stamp, so signatures outlive the certificate.
        $script:signArgs = @('sign', '/sha1', $certificate[0].Thumbprint, '/fd', 'SHA256',
                             '/tr', 'http://time.certum.pl', '/td', 'SHA256')
    }
}

function Assert-Signed([string] $File) {
    & $script:signtool verify /pa /q $File
    Assert-LastExitCode "The signature of $File does not verify"
}

function Invoke-Sign([string] $File) {
    & $script:signtool @script:signArgs $File
    Assert-LastExitCode "Failed to sign $File"
    Assert-Signed $File
}

function Build-Resvg {

    Write-Verbose "Building resvg $ResvgVersion for $Architecture."

    if (-not (Test-Path (Join-Path $resvgSrcDir '.git'))) {
        git clone --depth 1 --branch $ResvgVersion $ResvgRepository $resvgSrcDir
        Assert-LastExitCode 'Failed to clone resvg'
    }
    else {
        git -C $resvgSrcDir fetch --depth 1 origin tag $ResvgVersion
        Assert-LastExitCode 'Failed to fetch resvg'
        git -C $resvgSrcDir checkout $ResvgVersion
        Assert-LastExitCode 'Failed to checkout resvg version'
    }

    # Add one function to the C API: an option that stops resvg from reading
    # files an SVG names in <image href>. Without it a downloaded SVG could make
    # Explorer open \\server\share paths, sending the user's NTLM credentials.
    # data: URLs keep working. Re-applied on a clean file every build.
    $cApi = Join-Path $resvgSrcDir 'crates/c-api/lib.rs'
    git -C $resvgSrcDir checkout -- crates/c-api/lib.rs
    Assert-LastExitCode 'Failed to reset the resvg C API'
    Add-Content -Path $cApi -Value @'

/// SVG Preview: never read files named by `<image href>` (local or UNC paths).
#[unsafe(no_mangle)]
pub extern "C" fn resvg_options_disable_external_files(opt: *mut resvg_options) {
    cast_opt(opt).image_href_resolver.resolve_string = Box::new(|_, _| None);
}
'@

    $rustTarget = $rustTargetMap[$Architecture]

    rustup target add $rustTarget
    Assert-LastExitCode 'Failed to add rust target'

    # Static CRT, matching CMAKE_MSVC_RUNTIME_LIBRARY in CMakeLists.txt.
    $previousRustFlags = $env:RUSTFLAGS
    $env:RUSTFLAGS = '-C target-feature=+crt-static'
    Push-Location (Join-Path $resvgSrcDir 'crates/c-api')
    try {
        cargo build --release --target $rustTarget
        Assert-LastExitCode 'Failed to build resvg'
    }
    finally {
        Pop-Location
        $env:RUSTFLAGS = $previousRustFlags
    }

    # Vendor the build products where CMake expects them.
    $libDir = Join-Path $resvgVendorDir "lib/$Architecture"
    New-Item -Path $libDir -ItemType Directory -Force | Out-Null
    New-Item -Path (Join-Path $resvgVendorDir 'include') -ItemType Directory -Force | Out-Null

    Copy-Item (Join-Path $resvgSrcDir "target/$rustTarget/release/resvg.lib") (Join-Path $libDir 'resvg.lib') -Force
    Copy-Item (Join-Path $resvgSrcDir 'crates/c-api/resvg.h') (Join-Path $resvgVendorDir 'include/resvg.h') -Force
}

function Build-Application {

    Write-Verbose 'Building application.'

    New-Item -Path $distDir -ItemType Directory -Force | Out-Null
    New-Item -Path $buildDir -ItemType Directory -Force | Out-Null

    $cmakeConfig = $cmakeConfigMap[$Configuration]

    # Let CMake pick the newest installed Visual Studio generator rather than
    # pinning a version: GitHub's windows-latest image ships whatever VS is
    # current (VS2022 -> VS2026 as of mid-2026), and a hardcoded generator
    # breaks on every image bump. -A still selects the target architecture.
    & $script:cmake -S $rootFolder -B $buildDir -A $cmakeArchMap[$Architecture]
    Assert-LastExitCode 'Failed to configure the project'

    & $script:cmake --build $buildDir --config $cmakeConfig
    Assert-LastExitCode 'Failed to build the project'

    Copy-Item (Join-Path $buildDir "$cmakeConfig/SvgPreview.dll") $distDir -Force

    if ($Sign) {
        Invoke-Sign (Join-Path $distDir 'SvgPreview.dll')
    }
}

function Publish-Application {

    Write-Verbose 'Gathering licenses'

    New-Item -Path $licenseDir -ItemType Directory -Force | Out-Null
    Copy-Item -Path (Join-Path $resvgSrcDir 'LICENSE-MIT') -Destination (Join-Path $licenseDir 'resvg-MIT.txt') -Force
    Copy-Item -Path (Join-Path $resvgSrcDir 'LICENSE-APACHE') -Destination (Join-Path $licenseDir 'resvg-APACHE.txt') -Force
}

function Build-Installer {

    Write-Verbose 'Building installer'

    Push-Location $rootFolder
    try {
        $issFile = Join-Path $rootFolder "deployment/${ProjectName}.iss"
        if ($Sign) {
            Assert-Signed (Join-Path $distDir 'SvgPreview.dll')
        }
        # Signed: Inno Setup signs the uninstaller it embeds, then the installer ($q is a quote, $f the file).
        $signed = if ($Sign) { '/DSign', "/Ssign=`$q$script:signtool`$q $($script:signArgs -join ' ') `$f" } else { @() }
        iscc "/darch=$Architecture" @signed "$issFile" | Write-Verbose
        Assert-LastExitCode 'Failed to build installer'
        if ($Sign) {
            Assert-Signed $installerPath
        }
    }
    finally {
        Pop-Location
    }
}

Initialize-Environment

# With -Sign the DLL is signed before it is packaged and the installer after it
# is built. The stages can also run one at a time, to sign the DLL elsewhere.
if ($Stage -ne 'Installer') {
    Build-Resvg
    Build-Application
}
if ($Stage -ne 'Dll') {
    Publish-Application
    Build-Installer
}
