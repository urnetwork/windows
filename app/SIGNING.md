# Code signing pipelines (R10)

Two separate signing tracks, and one package that the first of them signs too
(section 3). Both are release infrastructure that needs certs +
Partner Center accounts (can't run from the build host); the scripts below are
the shape of the pipeline to stand up on the signing box.

## 1. App installer + binaries — Authenticode (OV)

The MSI, and every PE inside it (URnetwork.exe, urnetworkd.exe, URnetworkSdk.dll),
are Authenticode-signed with a standard/OV code-signing cert. EV is NOT required
for the app; Microsoft does not re-sign EXE/MSI, so our signature is what ships.
Register the cert to the Partner Center account for Store submission.

```powershell
# sign-app.ps1 — run on the signing box (cert in the cert store or a token)
param([string]$BinDir, [string]$Thumbprint, [string]$TimestampUrl = "http://timestamp.digicert.com")
$sign = { param($f) signtool sign /sha1 $Thumbprint /fd SHA256 /tr $TimestampUrl /td SHA256 $f }
# sign the PE files first, then the MSI that contains them
Get-ChildItem $BinDir -Include *.exe,*.dll -Recurse | ForEach-Object { & $sign $_.FullName }
& $sign "$BinDir\URnetwork.msi"
signtool verify /pa /all "$BinDir\URnetwork.msi"
```

Keep the signer identity stable across releases: the tray icon GUID registration
is bound to the exe path + signer (plan R5), and Store update continuity expects
a consistent publisher.

## 2. Split-tunnel kernel driver — attestation signing (EV + Partner Center)

`SplitTunnel.sys` is a kernel driver: Windows 10 1607+ only loads kernel drivers
signed by Microsoft. We use **attestation signing** (no HLK tests, Windows 10/11
client, our target) via the Partner Center **Hardware Dev Center** dashboard.

> **⚠ Policy risk — verify before committing to this track (flagged 2026-08-08).**
> Microsoft's [Driver Signing Options](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/driver-signing-offerings)
> page (revised 2026-03-23) retitled this section **"Attestation signed drivers for
> testing scenarios"** and states *"For testing purposes only."* Separately, from
> April 2026 only WHCP-signed drivers (or an allowlist entry) load by default on
> Windows 11 24H2/25H2/26H1.
>
> **Verified:** that April change targets *cross-signed* drivers, not attestation, and
> attestation-signed drivers still load today. Nothing in the enumerated restrictions
> blocks us (Win10+ client, we ship the `.sys` in our MSI).
>
> **Unverified, and the reason to be nervous:** no primary source says attestation
> survives as a *retail* path. Two independent research passes reached this same
> conclusion. **The next action on the driver is not code — it is one person spending
> ~1 week getting a written answer from Microsoft.** That de-risks a 10–16 eng-week
> milestone. Do not start driver work before that answer. Tracked as task #23.
>
> **Task #23, the question:** drafted in [MICROSOFT-QUESTION.md](MICROSOFT-QUESTION.md)
> (2026-12-12), for the owner to send through Partner Center as a Hardware Dev
> Center support request. It asks whether attestation is a supported retail path
> for this driver, which WHCP/HLK category and playlist applies if not, whether the
> April 2026 Windows 11 24H2+ default-load rules affect attestation-signed drivers,
> and which requirements and lead times apply beyond the EV certificate. Record the
> answer here.
>
> Note this affects **only** the split-tunnel driver. The WFP leak-prevention and
> kill-switch work is user-mode `fwpuclnt` and needs no driver, no WDK and no
> attestation — Mullvad adds even its boot-time/persistent filters from user mode.

Requirements (start in M0 — lead times):
- A **Partner Center account with an EV code-signing certificate** attached to
  the Hardware Dev Center (the EV cert is required to access attestation
  signing, not to sign the driver yourself).
- Note: attestation-signed retail drivers are **not** distributed via Windows
  Update — that's fine, we ship the `.sys` inside our MSI.

Pipeline:

```powershell
# attest-driver.ps1 — build the CAB, submit for attestation, retrieve the signed sys
param([string]$SysPath, [string]$Arch = "amd64")
# 1. EV-sign the driver + build a CAB with the .sys + .inf (+ .cat placeholder)
$ddf = @"
.OPTION EXPLICIT
.Set CabinetNameTemplate=SplitTunnel.cab
.Set DiskDirectory1=out
$SysPath
$(Split-Path $SysPath)\SplitTunnel.inf
"@
$ddf | Set-Content driver.ddf
makecab /f driver.ddf
signtool sign /fd SHA256 /a /tr http://timestamp.digicert.com /td SHA256 out\SplitTunnel.cab
# 2. Upload out\SplitTunnel.cab to Partner Center > Hardware > "Drivers" as a new
#    shipping label, target "Windows 10/11 Client (attestation)", per-arch.
#    (Manual/API step; see the hardware dashboard.)
# 3. Download the Microsoft-signed driver package; extract the signed .sys/.cat
#    into the staging directory build.ps1 takes, one folder per platform:
#    <dir>\x64\SplitTunnel.sys and <dir>\ARM64\SplitTunnel.sys.
```

Do this per architecture (amd64, arm64). The signed `.sys` then goes into the
MSI's driver feature (installer/Package.wxs `SplitTunnelDriver` component): pass
the staging directory to `build.ps1 -IncludeDriver -SignedDriverDir <dir>`.

### The installer's default (windows#28)

Windows refuses a `SplitTunnel.sys` we built ourselves on every PC without test
signing: StartService fails with 577 and Code Integrity logs event 3004. The
2026-12-06 MSIs installed that unsigned driver by default anyway, so per-app rules
looked set up and did nothing. So the default now follows the build:

- **Until a Microsoft-signed `.sys` is staged, the MSI does not install the
  driver.** `build.ps1 -IncludeDriver` (what the release build passes) still
  packages the dev-built `.sys`, but `INSTALLDRIVER` has no default, and the
  `SplitTunnelDriver` component's condition, `INSTALLDRIVER=1`, is false.
- **The signing pipeline flips it with a build-time flag.** `build.ps1
  -SignedDriverDir <dir>` copies `<dir>\<platform>\SplitTunnel.sys` over the
  built one *after* the Authenticode step (our signtool would otherwise replace
  Microsoft's signature), stops the build unless `Get-AuthenticodeSignature` says
  it is validly signed by *Microsoft Windows Hardware Compatibility Publisher*,
  and only then passes `-p:DriverMicrosoftSigned=true`. `Installer.wixproj` turns
  that into the `DriverMicrosoftSigned` define (only beside `IncludeDriver`), and
  with it `Package.wxs` sets `INSTALLDRIVER=1` by default. Nothing else sets the
  flag; no setting or registry value turns it on.
- **The dev path stays:** on a test-signing machine (`bcdedit /set testsigning
  on`, reboot), install any driver-carrying MSI with
  `msiexec /i URnetwork-<version>-x64.msi INSTALLDRIVER=1`. `INSTALLDRIVER` is
  Secure, so the value reaches the elevated server side of the install.
- **What the user sees without the driver:** the service reports per-app split
  tunneling as unavailable in every status (`app_split`, with the reason
  `driver_not_installed`, `driver_not_signed`, `driver_blocked` or
  `driver_load_failed` and the Windows error; Common/AppSplit.h). The App split
  rules sheet and its Settings row say it is not available on this PC and, for an
  unsigned or missing driver, that it is coming once the driver is signed. No
  per-app rule can be added; rules already set stay stored and apply once the
  driver loads, and can be cleared. Route and site split rules don't need the
  driver and keep working.

`tests/split_tunnel_driver_install_test.go` pins the default for each build, and
`tests/app_split_test.go` the state and the sheet.

## 3. The identity package — the app's certificate again

Windows 11 asks an app for passkeys only if it has a package identity. The app is
installed by an MSI and has none, so a small package without any of its files gives it
one: `installer/identity`, Microsoft's
[packaging with external location](https://learn.microsoft.com/en-us/windows/apps/desktop/modernize/grant-identity-to-nonpackaged-apps).
Without it the app is what it was, and Burner settings has no "Passkeys in Windows".

```powershell
# the certificate's Subject, to the letter
(Get-ChildItem Cert:\CurrentUser\My\<thumbprint>).Subject
# names the package in URnetwork.exe, packs URnetwork.Identity.msix beside it and signs it
.\build.ps1 ... -SignThumbprint <thumbprint> -IdentityPublisher "<that subject>"
```

**The MSI installs `URnetwork.Identity.msix` as a file and doesn't register it.** That is
left out until it was tried on a Windows 11 PC (24H2 or later with the updates since late
2025), for Microsoft's pages don't say whether the passkey functions take a package with
external location. On that PC, with the MSI installed and the app closed, as the person who
uses it:

```powershell
Add-AppxPackage -Path "C:\Program Files\URnetwork\URnetwork.Identity.msix" -ExternalLocation "C:\Program Files\URnetwork"
# and back
Get-AppxPackage URnetwork.Desktop | Remove-AppxPackage
```

Then start the app and look at: Burner settings > Passkeys in Windows; a passkey made and
used in a browser and in another app, also with the app closed; the app's words, pictures,
notifications and tray icon, which all find the app in another way once it has an identity;
an update by the MSI; the uninstall. And that an app with the package beside it but not
registered starts as before.

Once that works, the MSI registers it for the whole computer as it installs, and takes it
out again as it is uninstalled (both from the page above):

```powershell
Add-AppxPackage -Stage <package> -ExternalLocation <folder>; Add-AppxProvisionedPackage -Online -PackagePath <package>
```

Keep the package's name and the certificate's Subject: the two are its identity, and by it
Windows knows what the person turned on.

## Verification

- `signtool verify /pa /all <file>` for the app track.
- For the driver, confirm the returned package is Microsoft-signed and loads
  without test-signing mode on a clean Windows 10 + Windows 11 VM before ship:
  the App split rules sheet stops saying it is not available on this PC, and the
  service log reads `split-tunnel: driver loaded`.
