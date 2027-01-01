# Windows-host build: fetch deps, build the app + service + driver for x64 and
# ARM64, sign, and produce the per-arch MSIs. Invoked by build/all/run.sh over
# ssh on the ARM64 Windows build VM (native ARM64 VS 2022 cross-builds both
# arches - see build/DESKTOP_BUILD.md). Run from windows/app.
#
# SPDX-License-Identifier: MPL-2.0
[CmdletBinding()]
param(
  [Parameter(Mandatory = $true)][string]$Version,
  # sdk/cgo/build/URnetworkSdkWindows.zip, built in this VM by ..\build-sdk.ps1
  [Parameter(Mandatory = $true)][string]$SdkZip,
  [ValidateSet("x64", "ARM64")][string[]]$Platforms = @("x64", "ARM64"),
  [string]$Configuration = "Release",
  # Build + package the WFP split-tunnel driver (needs the WDK). Off by default:
  # the MSI ships without split tunneling until the kernel-driver build is wired
  # into the solution (driver\SplitTunnel.vcxproj is not in URnetwork.sln's build).
  # A packaged driver of our own build is installed only with INSTALLDRIVER=1
  # (test-signing machines): Windows refuses it everywhere else (Package.wxs).
  [switch]$IncludeDriver,
  # The Microsoft-signed SplitTunnel.sys the signing pipeline staged (SIGNING.md
  # section 2), one per platform: <dir>\x64\SplitTunnel.sys and
  # <dir>\ARM64\SplitTunnel.sys. Needs -IncludeDriver. It replaces the built .sys
  # after the Authenticode step, and only then does the MSI install the driver by
  # default (-p:DriverMicrosoftSigned=true, Package.wxs INSTALLDRIVER).
  [string]$SignedDriverDir = "",
  # The ur-engine.exe that sidecar/cli's Makefile builds, for x64 and for ARM64. It
  # runs a local model apart from the app, with no network and no key (sidecar
  # DESIGN-COMPUTE.md 6.5), only while a model that the person downloaded is in use.
  # Without the platform's own the MSI has none and runs no local model. The .dll files
  # that lie beside it, the library it runs a model with, come with it. They were signed
  # before ur-engine.exe was built, which holds their SHA-256 (CO-274).
  [string]$UrEngine = "",
  [string]$UrEngineArm64 = "",
  # The folder with the compiler and the standard library of Go apps: manifest.json,
  # go-tool.wasm, LICENSE and lib. The app itself runs the compiler, on both
  # architectures (sidecar DESIGN-COMPUTE.md 58). Without it the MSI has none, and
  # the app builds no Go app.
  [string]$GoApps = "",
  # signing (optional): Authenticode cert thumbprint for the app installer + PEs
  [string]$SignThumbprint = $env:URN_SIGN_THUMBPRINT,
  # The Subject of that certificate, to the letter: builds the identity package
  # beside the app and names it in URnetwork.exe (SIGNING.md section 3). Without
  # it the app has no package identity, as before, and nothing of Passkeys in
  # Windows.
  [string]$IdentityPublisher = $env:URN_IDENTITY_PUBLISHER,
  # Default resolved in the body: $PSScriptRoot is EMPTY during -File parameter
  # default binding (it is only populated once the script body runs), so a default
  # of "$PSScriptRoot\build\out" here silently becomes "\build\out" (= C:\build\out)
  # and the MSIs land off build.sh's retrieval path. Leave empty; Join-Path below.
  [string]$OutDir = ""
)

$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
if (-not $OutDir) { $OutDir = Join-Path $PSScriptRoot "build\out" }
if ($SignedDriverDir -and -not $IncludeDriver) {
  throw "-SignedDriverDir replaces the packaged SplitTunnel.sys, so it needs -IncludeDriver"
}

# Resolve tools. This runs headless over ssh (build/all/windows/build.sh), not
# from an interactive Developer PowerShell, so load the VS 2022 build environment
# here (msbuild, cl, INCLUDE/LIB, ...). dotnet (WiX) is already on PATH from
# provisioning.
function Require($name) {
  if (-not (Get-Command $name -ErrorAction SilentlyContinue)) {
    throw "$name not found on PATH (open a Developer PowerShell for VS 2022)"
  }
}

# TEMPORARY diagnostic (remove once XAML codegen is green). The App is a C++/WinRT
# WinUI 3 project: MarkupCompilePass1 (the IN-PROCESS CompileXaml MSBuild task, run
# inside msbuild.exe) must generate App.xaml.g.h / MainWindow.xaml.g.h before ClCompile.
# When they are missing (C1083 for App.xaml.g.h; x:Name identifiers "not found" in
# MainWindow.xaml.cpp) the markup compiler produced nothing. /v:minimal hides WHY
# (WASDK 1.6 swallows the real markup error - microsoft-ui-xaml#9813), so re-run JUST
# the App project at diagnostic verbosity and surface the MarkupCompilePass1 target
# status, the CompileXaml task + parameters (Language/GenXbf), and any task exception.
function Diagnose-XamlCodegen([string]$MsBuild, [string]$Platform, [string]$Configuration) {
  Write-Host "== diagnosing App XAML markup compile (why no .xaml.g.h) =="
  try {
    Get-ChildItem -Path src, build -Recurse -Directory -ErrorAction SilentlyContinue |
      Where-Object { $_.Name -eq 'Generated Files' } | ForEach-Object {
        Write-Host "[xaml] dir $($_.FullName):"
        Get-ChildItem -LiteralPath $_.FullName -ErrorAction SilentlyContinue | Select-Object -First 40 |
          ForEach-Object { Write-Host "[xaml]   $($_.Name)" }
      }
    # Whether the markup output landed anywhere (whole App tree, not just 'Generated
    # Files'): if *.xaml.g.h exist, the passes ran but wrote off the C++ include path;
    # if nowhere, they errored - the [urn-xaml] winmd-ref count and the "XamlCompiler
    # error WMCxxxx" line above now carry the real cause (no slow re-run needed).
    # List every generated XAML unit (markup .xaml.g.h/.hpp + all *.g.cpp impls). At link
    # time the impl .cpp (XamlTypeInfo/XamlMetaDataProvider) must be compiled; this reveals
    # their exact names/locations so UrnCompileGeneratedXamlImpl can target them.
    $gh = Get-ChildItem -Path src\App -Recurse -File -ErrorAction SilentlyContinue |
      Where-Object { $_.Name -like '*.xaml.g.h' -or $_.Name -like '*.xaml.g.hpp' -or $_.Name -like '*.g.cpp' -or $_.Name -eq 'XamlMetaDataProvider.cpp' }
    if ($gh) { $gh | ForEach-Object { Write-Host "[xaml] gen: $($_.FullName)" } }
    else { Write-Host "[xaml] NO generated XAML files under src\App -> the markup passes produced nothing" }
  } catch { Write-Warning "[xaml] diagnostic error: $($_.Exception.Message)" }
}

# Resolve VS + load its build environment (this runs headless over ssh, not from an
# interactive Developer PowerShell, so msbuild/cl/INCLUDE/LIB aren't on PATH).
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "vswhere not found at $vswhere (install VS 2022 Build Tools; see all/windows/packer/scripts/provision.ps1)" }
$vsPath = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild -property installationPath
if (-not $vsPath) { throw "no VS 2022 install with MSBuild found via vswhere" }
# CRITICAL (ARM64 build host): the WinUI XAML markup compiler is managed AnyCPU
# (Microsoft.UI.Xaml.Markup.Compiler.dll) and runs IN-PROCESS inside msbuild.exe via
# the CompileXaml task, so the CLR it executes on == msbuild.exe's OWN architecture. On
# .NET Framework's native-arm64 CLR it dies at startup and never emits App.xaml.g.h /
# MainWindow.xaml.g.h (-> C1083, then a cascade of x:Name "identifier not found"). The
# same code runs fine under x64 (or x86) EMULATION on the mature CLR - exactly like a
# native x64 build host. VsDevCmd's -host_arch selects only the C++ TOOLCHAIN arch, NOT
# msbuild's, so we must invoke the x64 msbuild.exe (Bin\amd64) EXPLICITLY rather than
# trust what the dev shell puts on PATH (the native arm64 msbuild here - the one that
# crashes the markup compiler). x86 (Bin\) is an acceptable fallback (also emulated and
# mature); the only architecture to avoid is native arm64.
$msbuild = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\amd64\MSBuild.exe' | Select-Object -First 1
if (-not $msbuild) {
  $msbuild = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
}
if (-not $msbuild) { throw "no x64/x86 msbuild.exe in the VS install (need MSBuild\Current\Bin\amd64 or Bin)" }

# Enter the VS dev shell for the C++ toolchain ENVIRONMENT (INCLUDE/LIB, and PATH to
# cl.exe/rc.exe/mt.exe + the Windows SDK). -host_arch=amd64 puts the x64-hosted VC
# tools on PATH for dependency preparation. MSBuild resolves its own C++ tools:
# Directory.Build.props sets PreferredToolArchitecture=x64 so the ARM64 app link
# also uses the 64-bit host. The explicit $msbuild still controls the independent
# architecture of the in-process markup compiler.
$devShell = Join-Path $vsPath 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll'
try {
  Import-Module $devShell
  Enter-VsDevShell -VsInstallPath $vsPath -SkipAutomaticLocation -DevCmdArguments '-arch=amd64 -host_arch=amd64' | Out-Null
} catch {
  Write-Warning "Enter-VsDevShell failed ($_); relying on the project-resolved VC toolset"
}
Write-Host "== msbuild (x64/emulated - hosts the in-process WinUI markup compiler): $msbuild =="
Require dotnet

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Remove-Item (Join-Path $OutDir "*.msi") -Force -ErrorAction SilentlyContinue

# 1. Fetch wintun (pinned) + unzip the SDK + build the per-arch import libs.
& "$PSScriptRoot\tools\fetch-deps.ps1" -SdkZip $SdkZip -Platforms $Platforms

# 2. Set the version into the app + installer. tools\UrVersion.ps1 is the one
#    derivation (CI calls it too): from $Version, <YYYY.M.D>-<code> as run.sh
#    passes it, it returns every Ur* property the projects read and the
#    arguments that carry them. A malformed version, or a code more than 24 h
#    ahead of this clock, stops the build here.
#    0.0.0-0 is the version local builds pass: build.sh, test-main.sh and
#    urnetwork/build's local Windows build. It is not a release version, so it
#    builds unstamped, as every build did before: the projects' defaults make
#    it 0.0.0-dev, code 0, which the update checker treats as "never update",
#    in an MSI of version 0.0.1.
#    (The SDK Version is baked into the DLL at cross-build time via -ldflags.)
if ($Version -eq "0.0.0-0") {
  $urMsbuildArgs = @()
  $urWixArgs = @()
  Write-Host "== version 0.0.0-0: an unstamped dev build (0.0.0-dev, code 0, MSI 0.0.1) =="
} else {
  $urVersion = & (Join-Path $PSScriptRoot "tools\UrVersion.ps1") -Version $Version
  $urMsbuildArgs = @($urVersion.MsbuildArgs)
  $urWixArgs = @($urVersion.WixArgs)
  Write-Host ("== version {0}: code {1}, file version {2}.{3}.{4}.{5}, MSI {6} ==" -f
    $urVersion.UrVersion, $urVersion.UrVersionCode, $urVersion.UrVersionMajor,
    $urVersion.UrVersionMinor, $urVersion.UrVersionPatch, $urVersion.UrVersionBuild,
    $urVersion.UrMsiVersion)
}
$env:URN_VERSION = $Version

# What names the identity package in URnetwork.exe, and the package's own manifest.
$identityDir = Join-Path $PSScriptRoot "build\identity"
if ($IdentityPublisher) {
  $identityVersion = if ($Version -eq "0.0.0-0") { "0.0.1.0" } else {
    "$($urVersion.UrVersionMajor).$($urVersion.UrVersionMinor).$($urVersion.UrVersionPatch).$($urVersion.UrVersionBuild)"
  }
  & (Join-Path $PSScriptRoot "tools\identity-package.ps1") -Publisher $IdentityPublisher -Version $identityVersion -OutDir $identityDir
  $urMsbuildArgs += "/p:UrnIdentityManifest=$(Join-Path $identityDir "identity.manifest")"
}

# Protocol v3 is only safe to roll out if an MSI upgrade replaces the service
# process, not merely the files underneath the old process. Keep the WiX
# stop/start contract on the release build path so a packaging edit cannot
# silently strand a v3 app talking to a still-running older daemon.
$installerSource = Join-Path $PSScriptRoot "installer\Package.wxs"
[xml]$installerXml = Get-Content -Raw $installerSource
$serviceControl = $installerXml.SelectSingleNode(
  "//*[local-name()='ServiceControl' and @Name='urnetworkd']"
)
if (-not $serviceControl -or
    $serviceControl.Start -ne "install" -or
    $serviceControl.Stop -ne "both" -or
    $serviceControl.Wait -ne "yes") {
  throw "MSI must synchronously stop the old urnetworkd and start the matching service on upgrade"
}

foreach ($platform in $Platforms) {
  Write-Host "== building $platform $Configuration =="

  # Restore the selected solution platform. The App project uses PackageReference
  # (C++/WinRT, Windows App SDK, WebView2, SDK BuildTools); unlike packages.config
  # its restore is an MSBuild target. Supplying Platform avoids even restoring the
  # default x64 graph during a focused ARM64 acceptance build.
  & $msbuild URnetwork.sln /t:restore `
    /p:Configuration=$Configuration /p:Platform=$platform /nologo /v:minimal
  if ($LASTEXITCODE -ne 0) {
    throw "NuGet (PackageReference) restore failed for $platform"
  }

  # 3. Build the solution (Common, Service, App, SplitTunnel driver), stamped
  #    with the derived version (nothing for 0.0.0-0).
  & $msbuild URnetwork.sln `
    /p:Configuration=$Configuration /p:Platform=$platform `
    @urMsbuildArgs `
    /p:Version=$Version /m /nologo /v:minimal
  if ($LASTEXITCODE -ne 0) {
    Diagnose-XamlCodegen -MsBuild $msbuild -Platform $platform -Configuration $Configuration
    throw "solution build failed for $platform (see errors above)"
  }

  $bin = "$PSScriptRoot\build\$platform\$Configuration"

  # The update helper installs releases with administrator rights, from the
  # official feed alone. One built with a runner test's feed (the four
  # properties src\Updater\Updater.vcxproj takes for it, which nothing here
  # passes) says so in its FileDescription (Updater.rc), and is never
  # packaged, whatever passed those properties to this build.
  $helper = Join-Path $bin "URnetworkUpdate.exe"
  if (-not (Test-Path $helper)) { throw "the update helper was not built: no $helper" }
  $helperDescription = [Diagnostics.FileVersionInfo]::GetVersionInfo($helper).FileDescription
  if ($helperDescription -ne "URnetwork update") {
    throw ("URnetworkUpdate.exe describes itself as '$helperDescription', not 'URnetwork update': " +
      "it was built with a test feed and must not be packaged")
  }

  # The app runs its sidecar in its own process and ships no ur (sidecar
  # DESIGN.md 18.4). The installer harvests all of $bin, so what an earlier build
  # left there goes, or the build stops.
  foreach ($name in @("ur.exe", "ur-engine.exe", "litert-lm.dll", "webgpu_dawn.dll", "dxcompiler.dll")) {
    $left = Join-Path $bin $name
    if (Test-Path $left) { Remove-Item $left -Force }
  }
  # beside URnetwork.exe, where the sdk looks for it, and before the signing step
  $engine = if ($platform -eq "ARM64") { $UrEngineArm64 } else { $UrEngine }
  $hasEngine = [bool]$engine
  $engineLibraries = @()
  if ($hasEngine) {
    Copy-Item $engine (Join-Path $bin "ur-engine.exe") -Force
    $engineLibraries = @(Get-ChildItem (Split-Path $engine) -Filter *.dll -File)
    if ($engineLibraries.Count -eq 0) { throw "no library lies beside $engine, so it would run no local model" }
  } else {
    Write-Warning "no ur-engine.exe was given for ${platform}: this MSI has none and runs no local model"
  }
  # as data: a native compiler or ur.io's own build program in $GoApps stays out
  $goAppsInBin = Join-Path $bin "go-apps"
  if (Test-Path $goAppsInBin) { Remove-Item $goAppsInBin -Recurse -Force }
  if ($GoApps) {
    New-Item -ItemType Directory $goAppsInBin | Out-Null
    foreach ($name in @("manifest.json", "go-tool.wasm", "LICENSE", "lib")) {
      Copy-Item (Join-Path $GoApps $name) $goAppsInBin -Recurse
    }
  } else {
    Write-Warning "-GoApps is not set: this MSI has no compiler and builds no Go app"
  }

  # The split-tunnel driver is intentionally excluded from URnetwork.sln's build
  # (kernel driver; needs the WDK). Build it on demand when -IncludeDriver is set,
  # so its .sys lands in $bin for the installer to pick up.
  if ($IncludeDriver) {
    Write-Host "== building split-tunnel driver ($platform) =="
    # The WDK's MSBuild toolset (WindowsKernelModeDriver10.0) is NOT registered by the
    # standalone wdksetup.exe /quiet in the image - its VS integration ships as a VSIX
    # that VSIXInstaller rejects on Build Tools (exit 2001, "not installable on any
    # products"). Install it by copying the VSIX's $MSBuild payload into the VS MSBuild
    # tree (the layout maps 1:1). Idempotent: skip if the toolset is already present.
    $kmToolset = Get-ChildItem "$vsPath\MSBuild\Microsoft\VC" -Recurse -Directory `
      -Filter WindowsKernelModeDriver10.0 -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $kmToolset) {
      $wdkVsix = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\Vsix" -Recurse `
        -Filter WDK.vsix -ErrorAction SilentlyContinue | Select-Object -First 1
      if (-not $wdkVsix) { throw "WDK.vsix not found - cannot build the driver (is the WDK installed?)" }
      Write-Host "== installing WDK MSBuild toolset from $($wdkVsix.FullName) =="
      $ext = "$env:TEMP\wdk-vsix"; if (Test-Path $ext) { Remove-Item -Recurse -Force $ext }
      Copy-Item $wdkVsix.FullName "$env:TEMP\WDK.zip" -Force
      Expand-Archive "$env:TEMP\WDK.zip" $ext -Force
      Copy-Item "$(Join-Path $ext '$MSBuild')\*" "$vsPath\MSBuild" -Recurse -Force
    }
    # SpectreMitigation is forced on by the driver toolset, but the Spectre-mitigated VC
    # runtime libs aren't in the image (MSB8040) -> pass =false on the command line (wins
    # over the toolset). SignMode=Off + the INF as <None> (skips the x86-emulated inf2cat,
    # which exits -2 under ARM64) are set in the vcxproj.
    & $msbuild driver\SplitTunnel.vcxproj `
      /p:Configuration=$Configuration /p:Platform=$platform `
      /p:SpectreMitigation=false /m /nologo /v:minimal
    if ($LASTEXITCODE -ne 0) { throw "driver build failed for $platform" }
    # The driver toolset overrides OutDir, so SplitTunnel.sys lands in driver\<plat>\<cfg>,
    # not $bin. Copy it where the WiX installer harvests it ($(BinDir)\SplitTunnel.sys).
    $drvSys = "driver\$platform\$Configuration\SplitTunnel.sys"
    if (-not (Test-Path $drvSys)) { throw "driver .sys not produced at $drvSys" }
    Copy-Item $drvSys $bin -Force
    Write-Host "== driver -> $bin\SplitTunnel.sys =="
  }

  # 4. Sign the PE files (app + service + SDK dll + driver), if a cert is set.
  if ($SignThumbprint) {
    Get-ChildItem $bin -Include *.exe, *.dll, *.sys -Recurse | ForEach-Object {
      signtool sign /sha1 $SignThumbprint /fd SHA256 `
        /tr http://timestamp.digicert.com /td SHA256 $_.FullName
    }
    # The engine's libraries are signed already, and a second signature would change
    # what ur-engine.exe holds them to: they join $bin below.
    # The driver additionally needs Microsoft's signature - see SIGNING.md and
    # step 4b; that submission is a separate offline step, and the signed .sys
    # replaces the one signed here before packaging.
  }

  foreach ($library in $engineLibraries) {
    if ($SignThumbprint) {
      signtool verify /pa /all $library.FullName
      if ($LASTEXITCODE -ne 0) { throw "$($library.Name) came unsigned: sign it, pin it, and build ur-engine.exe again" }
    }
    Copy-Item $library.FullName $bin -Force
  }

  # 4a. The identity package, beside the app: the MSI installs it as a file and
  #     registers nothing (SIGNING.md section 3).
  $identityPackage = Join-Path $bin "URnetwork.Identity.msix"
  if (Test-Path $identityPackage) { Remove-Item $identityPackage -Force }
  if ($IdentityPublisher) {
    & (Join-Path $PSScriptRoot "tools\identity-package.ps1") -Publisher $IdentityPublisher -Version $identityVersion `
      -OutDir $identityDir -Pack $identityPackage
    if ($SignThumbprint) {
      signtool sign /sha1 $SignThumbprint /fd SHA256 `
        /tr http://timestamp.digicert.com /td SHA256 $identityPackage
      if ($LASTEXITCODE -ne 0) { throw "the identity package isn't signed: is '$IdentityPublisher' the certificate's Subject?" }
    }
  }

  # 4b. The Microsoft-signed driver, when the signing pipeline staged one
  #     (-SignedDriverDir, SIGNING.md section 2). After step 4 on purpose:
  #     signtool signing it with our certificate would replace Microsoft's
  #     signature, and Windows would refuse it again. Checked before it is
  #     packaged: only this build installs the driver by default, so a .sys that
  #     is not Microsoft's stops the build here instead of shipping as a default
  #     that leaves every PC's per-app rules unapplied (windows#28).
  $driverMicrosoftSigned = $false
  if ($SignedDriverDir) {
    $signedSys = Join-Path $SignedDriverDir "$platform\SplitTunnel.sys"
    if (-not (Test-Path $signedSys)) { throw "no Microsoft-signed driver for $platform at $signedSys" }
    $driverSignature = Get-AuthenticodeSignature $signedSys
    if ($driverSignature.Status -ne "Valid" -or
        $driverSignature.SignerCertificate.Subject -notmatch "CN=Microsoft Windows Hardware Compatibility Publisher") {
      throw ("$signedSys is not signed by Microsoft (status $($driverSignature.Status), signer " +
        "'$($driverSignature.SignerCertificate.Subject)'): the MSI would install by default a driver " +
        "Windows refuses")
    }
    Copy-Item $signedSys (Join-Path $bin "SplitTunnel.sys") -Force
    $driverMicrosoftSigned = $true
    Write-Host "== Microsoft-signed driver -> $bin\SplitTunnel.sys (installed by default) =="
  }

  # 5. Build the MSI for this arch (WiX v5), staging from $bin, with the
  #    ProductVersion and FILEVERSION UrVersion.ps1 derived (the wixproj's
  #    defaults, 0.0.1 and 0.0.0.0, for 0.0.0-0). The driver payload is
  #    compiled out of the package unless -IncludeDriver produced its .sys
  #    above, and installed by default only when step 4b staged Microsoft's.
  $wixPlatform = if ($platform -eq "ARM64") { "arm64" } else { "x64" }
  $wixArgs = @("build", "installer\Installer.wixproj", "-c", $Configuration,
    "-p:Platform=$platform", "-p:BinDir=$bin", "-p:Version=$Version") + $urWixArgs
  if ($IncludeDriver) { $wixArgs += "-p:IncludeDriver=true" }
  if ($driverMicrosoftSigned) { $wixArgs += "-p:DriverMicrosoftSigned=true" }
  dotnet @wixArgs
  if ($LASTEXITCODE -ne 0) { throw "MSI build failed for $platform" }

  # The shared Directory.Build.props redirects OutDir to build\<plat>\<cfg> for
  # the .vcxproj projects only, so the MSI lands in the wixproj's default
  # installer\bin\<plat>\<cfg>. $bin is still looked in first, so a layout that
  # redirects the wixproj too keeps working.
  $msi = Get-ChildItem "$bin\*.msi", "installer\bin\$platform\$Configuration\*.msi" `
    -ErrorAction SilentlyContinue | Select-Object -First 1
  if (-not $msi) { throw "MSI not produced for $platform (looked in $bin and installer\bin\$platform\$Configuration)" }
  # throws for a package that lacks a file the app needs, or holds a program it shouldn't
  & (Join-Path $PSScriptRoot "tools\verify-msi-payload.ps1") -MsiPath $msi.FullName -Engine:$hasEngine -EngineLibraries @($engineLibraries | ForEach-Object { $_.Name }) -GoApps:([bool]$GoApps)

  # 6. Sign the MSI.
  if ($SignThumbprint) {
    signtool sign /sha1 $SignThumbprint /fd SHA256 `
      /tr http://timestamp.digicert.com /td SHA256 $msi.FullName
  }

  $dest = Join-Path $OutDir "URnetwork-$Version-$wixPlatform.msi"
  Copy-Item $msi.FullName $dest -Force
  Write-Host "== produced $dest =="
}

Write-Host "Desktop MSIs in $OutDir"
