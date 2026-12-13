# Driver Verifier run for the split-tunnel driver (SplitTunnel.sys), on a
# Windows 10 or 11 test VM with test signing and memory integrity (HVCI) on.
# driver\HVCI.md is the plan: why these checks, the PASS/FAIL criteria, and what
# to do with a failure. Run each phase from an elevated Windows PowerShell:
#
#   1. -Phase Enable -DriverPath <SplitTunnel.sys>
#        Preflight, the image check (check-image.ps1), a test signature if the
#        driver has none, and Driver Verifier for SplitTunnel.sys:
#        verifier /flags 0x020209BB /driver SplitTunnel.sys (the standard
#        checks plus code integrity checks; -LowResources adds 0x4).
#        Then restart the VM: Verifier settings take effect at boot.
#   2. -Phase Run [-Cycles 10]
#        The split-tunnel scenarios, each cycle doing what the service does on
#        connect and disconnect: load the driver, exclude an app, rebind its
#        sockets, switch to allowlist mode, a network change, malformed input,
#        the controlling process killed while armed, then clear, close and
#        unload, and check that no WFP object of the driver is left.
#   3. -Phase Collect
#        Bug checks, dumps, Code Integrity events and Verifier's counters since
#        Enable, and the verdict: PASS, FAIL or INCOMPLETE (exit 0, 1, 2).
#   4. -Phase Disable
#        verifier /reset, the test service and certificate removed. Restart.
#
# For a pass with the real app instead of the scripted cycles, run Enable, then
# -Phase SignInstalled after installing an MSI built with -IncludeDriver; use
# the app (HVCI.md lists the steps), then Collect.
#
# A Verifier violation stops the VM with a bug check (0xC4 and others): after
# the restart, run Collect; it reports the bug check and the dump to analyze.
#
# Windows PowerShell 5.1; ASCII only.
#
# SPDX-License-Identifier: MPL-2.0
[CmdletBinding()]
param(
  [Parameter(Mandatory = $true)]
  [ValidateSet("Enable", "Run", "Collect", "Disable", "SignInstalled", "ArmAndWait")]
  [string]$Phase,
  # Enable: the driver to test, e.g. a build's driver\x64\Release\SplitTunnel.sys.
  [string]$DriverPath = "",
  # The test copy of the driver, the state and the evidence.
  [string]$WorkDir = "$env:SystemDrive\urst-verify",
  # Run: connect/disconnect cycles.
  [int]$Cycles = 10,
  # Enable: also fail random allocations of the driver (Low Resources Simulation).
  [switch]$LowResources,
  # Run: a URL the excluded app fetches each cycle; its result is only logged.
  [string]$ProbeUrl = "http://www.msftconnecttest.com/connecttest.txt",
  # Run: no adapter restart for the network change (an RDP session would drop).
  [switch]$SkipAdapterRestart,
  # Run: Microsoft's memory integrity readiness scan (hvciscan_amd64.exe or
  # hvciscan_arm64.exe, a separate download), run while the driver is loaded.
  [string]$HvciScan = "",
  # Run: allow memory integrity off, for a Verifier-only pass (HVCI.md).
  [switch]$AllowHvciOff
)

$ErrorActionPreference = "Stop"

# ---- what the driver is (Ids.h, Ioctl.h, Driver.c) --------------------------

$ServiceName = 'URnetworkSplitTunnel'
$DriverFileName = 'SplitTunnel.sys'
$DevicePath = '\\.\URnetworkSplitTunnel'
# CTL_CODE(0x8000, function, METHOD_BUFFERED, FILE_WRITE_ACCESS), Ioctl.h.
$Ioctl = @{
  SetEnabled       = 0x8000A000L
  SetPhysicalAddrs = 0x8000A004L
  SetExcludedPaths = 0x8000A008L
  Clear            = 0x8000A00CL
  SetMode          = 0x8000A010L
}
# The sublayer and the two callouts Driver.c adds.
$WfpKeys = @('2b3c4d5e-6f70-4811-9a2b-3c4d5e6f7081', '3c4d5e6f-7081-4922-ab3c-4d5e6f708192', '4d5e6f70-8192-4a33-bc4d-5e6f70819203')
# verifier /flags (Driver Verifier Command Syntax): the standard checks -
# special pool 0x1, force IRQL checking 0x2, pool tracking 0x8, I/O
# verification 0x10, deadlock detection 0x20, DMA verification 0x80, security
# checks 0x100, miscellaneous checks 0x800, DDI compliance checking 0x20000 -
# and code integrity checks 0x2000000, the memory integrity checks.
$VerifierFlags = 0x020209BB
# Low Resources Simulation; it starts failing allocations 7 minutes after boot.
$LowResourcesFlag = 0x4
$TestCertSubject = 'CN=URnetwork split tunnel test signing'

$StatePath = Join-Path $WorkDir 'state.json'
$ResultsPath = Join-Path $WorkDir 'run-results.json'

# ---- helpers -----------------------------------------------------------------

function Write-Step([string]$text) { Write-Host "== $text ==" }

function Assert-Administrator {
  $principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
  if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw "run this from an elevated (administrator) PowerShell"
  }
}

function Read-State {
  if (-not (Test-Path $StatePath)) { throw "no ${StatePath}: run -Phase Enable first" }
  return Get-Content -Raw $StatePath | ConvertFrom-Json
}

function Save-Json($value, [string]$path) {
  $value | ConvertTo-Json -Depth 6 | Set-Content -Path $path -Encoding ASCII
}

# The boot options of this boot, which is what the loader honored.
function Test-TestSigning {
  $options = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control' -Name SystemStartOptions).SystemStartOptions
  return ($options -match 'TESTSIGNING')
}

# Win32_DeviceGuard: SecurityServicesRunning 2 is memory integrity ("Enable
# memory integrity", Validate enabled VBS and memory integrity features).
function Get-MemoryIntegrity {
  $guard = Get-CimInstance -ClassName Win32_DeviceGuard -Namespace root\Microsoft\Windows\DeviceGuard -ErrorAction SilentlyContinue
  if (-not $guard) { return [pscustomobject]@{ Running = $false; Vbs = 'unknown' } }
  return [pscustomobject]@{
    Running = (@($guard.SecurityServicesRunning) -contains 2)
    Vbs = $guard.VirtualizationBasedSecurityStatus
  }
}

function Get-SecureBoot {
  try { return [bool](Confirm-SecureBootUEFI) } catch { return $null }
}

function Get-DriverState {
  $driver = Get-CimInstance -ClassName Win32_SystemDriver -Filter "Name='$ServiceName'" -ErrorAction SilentlyContinue
  if ($driver) { return $driver.State }
  return $null
}

# Runs a native tool, capturing its output and exit code. Windows PowerShell
# turns a native tool's stderr into error records, which "Stop" would throw on.
function Invoke-Native([string]$file, [string[]]$arguments) {
  $ErrorActionPreference = 'Continue'
  $output = & $file @arguments 2>&1 | Out-String
  return [pscustomobject]@{ ExitCode = $LASTEXITCODE; Output = $output.Trim() }
}

function Get-TestCertificate([switch]$Create) {
  $certificate = Get-ChildItem Cert:\LocalMachine\My | Where-Object { $_.Subject -eq $TestCertSubject } | Select-Object -First 1
  $created = $false
  if (-not $certificate -and $Create) {
    $certificate = New-SelfSignedCertificate -Type CodeSigningCert -Subject $TestCertSubject `
      -CertStoreLocation Cert:\LocalMachine\My -KeyUsage DigitalSignature -NotAfter (Get-Date).AddYears(1)
    $created = $true
    foreach ($storeName in @('Root', 'TrustedPublisher')) {
      $store = New-Object System.Security.Cryptography.X509Certificates.X509Store($storeName, 'LocalMachine')
      $store.Open('ReadWrite')
      $store.Add($certificate)
      $store.Close()
    }
  }
  return [pscustomobject]@{ Certificate = $certificate; Created = $created }
}

# Test-signs a driver file that has no valid signature (test signing mode loads
# it; HVCI.md).
function Set-TestSignature([string]$path) {
  $signature = Get-AuthenticodeSignature -FilePath $path
  if ($signature.Status -eq 'Valid') {
    Write-Step "$path is signed by $($signature.SignerCertificate.Subject)"
    return $null
  }
  $test = Get-TestCertificate -Create
  Set-AuthenticodeSignature -FilePath $path -Certificate $test.Certificate -HashAlgorithm SHA256 | Out-Null
  $after = Get-AuthenticodeSignature -FilePath $path
  Write-Step "$path test-signed by $TestCertSubject ($($after.Status))"
  return $test
}

function Initialize-DeviceClient {
  if ('UrstDevice' -as [type]) { return }
  Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;

public static class UrstDevice {
  [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
  private static extern SafeFileHandle CreateFileW(string name, uint access, uint share,
    IntPtr security, uint disposition, uint flags, IntPtr template);

  [DllImport("kernel32.dll", SetLastError = true)]
  private static extern bool DeviceIoControl(SafeFileHandle device, uint code, byte[] input,
    uint inputLength, IntPtr output, uint outputLength, out uint returned, IntPtr overlapped);

  [DllImport("fwpuclnt.dll", CharSet = CharSet.Unicode)]
  private static extern uint FwpmGetAppIdFromFileName0(string fileName, out IntPtr appId);

  [DllImport("fwpuclnt.dll")]
  private static extern void FwpmFreeMemory0(ref IntPtr memory);

  // GENERIC_READ | GENERIC_WRITE, OPEN_EXISTING: how the service opens it.
  public static SafeFileHandle Open(string path) {
    SafeFileHandle handle = CreateFileW(path, 0xC0000000, 0, IntPtr.Zero, 3, 0, IntPtr.Zero);
    if (handle.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error());
    return handle;
  }

  // 0, or the Win32 error the IOCTL failed with.
  public static int Control(SafeFileHandle handle, uint code, byte[] input) {
    uint returned;
    bool ok = DeviceIoControl(handle, code, input, input == null ? 0u : (uint)input.Length,
      IntPtr.Zero, 0, out returned, IntPtr.Zero);
    return ok ? 0 : Marshal.GetLastWin32Error();
  }

  // The app id the service sends for a path (FwpmGetAppIdFromFileName0).
  public static string AppId(string path) {
    IntPtr blob;
    uint result = FwpmGetAppIdFromFileName0(path, out blob);
    if (result != 0) throw new Win32Exception((int)result);
    try {
      int size = Marshal.ReadInt32(blob);
      IntPtr data = Marshal.ReadIntPtr(blob, IntPtr.Size);
      return Marshal.PtrToStringUni(data, size / 2).TrimEnd('\0');
    } finally {
      FwpmFreeMemory0(ref blob);
    }
  }
}
'@
}

function New-UInt32Payload([uint32]$value) {
  return ,([BitConverter]::GetBytes($value))
}

# UINT32 count, then per path {UINT16 chars; WCHAR[chars]} (Ioctl.h). $count
# overrides the count written, for malformed input.
function New-PathsPayload([string[]]$paths, [long]$count = -1) {
  if ($count -lt 0) { $count = $paths.Count }
  $stream = New-Object System.IO.MemoryStream
  $writer = New-Object System.IO.BinaryWriter($stream)
  $writer.Write([uint32]$count)
  foreach ($path in $paths) {
    $writer.Write([uint16]$path.Length)
    $writer.Write([System.Text.Encoding]::Unicode.GetBytes($path))
  }
  $writer.Flush()
  return ,($stream.ToArray())
}

# URST_PHYSICAL_ADDRS: two UINT32 interface indexes, then the IPv4 and IPv6
# addresses in network order.
function New-PhysicalPayload($physical) {
  $bytes = New-Object byte[] 28
  [BitConverter]::GetBytes([uint32]$physical.Index4).CopyTo($bytes, 0)
  [BitConverter]::GetBytes([uint32]$physical.Index6).CopyTo($bytes, 4)
  if ($physical.Address4) { [Array]::Copy($physical.Address4, 0, $bytes, 8, 4) }
  if ($physical.Address6) { [Array]::Copy($physical.Address6, 0, $bytes, 12, 16) }
  return ,$bytes
}

# The interface of the default route and its addresses, as the service supplies
# them.
function Get-PhysicalAddresses {
  $physical = @{ Index4 = 0; Index6 = 0; Address4 = $null; Address6 = $null; Adapter = $null }
  $route4 = Get-NetRoute -DestinationPrefix '0.0.0.0/0' -ErrorAction SilentlyContinue |
    Sort-Object -Property RouteMetric | Select-Object -First 1
  if ($route4) {
    $address = Get-NetIPAddress -InterfaceIndex $route4.InterfaceIndex -AddressFamily IPv4 -ErrorAction SilentlyContinue |
      Select-Object -First 1
    if ($address) {
      $physical.Index4 = [int]$route4.InterfaceIndex
      $physical.Address4 = [System.Net.IPAddress]::Parse($address.IPAddress).GetAddressBytes()
      $adapter = Get-NetAdapter -InterfaceIndex $route4.InterfaceIndex -ErrorAction SilentlyContinue
      if ($adapter) { $physical.Adapter = $adapter.Name }
    }
  }
  $route6 = Get-NetRoute -DestinationPrefix '::/0' -ErrorAction SilentlyContinue |
    Sort-Object -Property RouteMetric | Select-Object -First 1
  if ($route6) {
    $address6 = Get-NetIPAddress -InterfaceIndex $route6.InterfaceIndex -AddressFamily IPv6 -ErrorAction SilentlyContinue |
      Where-Object { -not $_.IPAddress.StartsWith('fe80') } | Select-Object -First 1
    if ($address6) {
      $physical.Index6 = [int]$route6.InterfaceIndex
      $physical.Address6 = [System.Net.IPAddress]::Parse(($address6.IPAddress -split '%')[0]).GetAddressBytes()
    }
  }
  return $physical
}

# The WFP state with the driver's sublayer and callout keys that are in it.
function Get-WfpKeysPresent([string]$label) {
  $path = Join-Path $WorkDir "wfpstate-$label.xml"
  $result = Invoke-Native 'netsh.exe' @('wfp', 'show', 'state', "file=$path")
  if (-not (Test-Path $path)) { throw "netsh wfp show state wrote nothing ($($result.Output))" }
  $text = Get-Content -Raw $path
  return @($WfpKeys | Where-Object { $text.IndexOf($_, [StringComparison]::OrdinalIgnoreCase) -ge 0 })
}

function Remove-TestService {
  if (Get-DriverState) {
    Invoke-Native 'sc.exe' @('stop', $ServiceName) | Out-Null
    $deadline = (Get-Date).AddSeconds(30)
    while ((Get-DriverState) -ne 'Stopped' -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 500 }
    Invoke-Native 'sc.exe' @('delete', $ServiceName) | Out-Null
  }
}

# ---- phases --------------------------------------------------------------------

function Invoke-Enable {
  Assert-Administrator
  if (-not $DriverPath -or -not (Test-Path $DriverPath)) { throw "-DriverPath must name the SplitTunnel.sys to test" }
  $os = Get-CimInstance Win32_OperatingSystem
  $integrity = Get-MemoryIntegrity
  Write-Step ("{0} build {1}, {2}" -f $os.Caption, $os.BuildNumber, $env:PROCESSOR_ARCHITECTURE)
  Write-Step ("test signing: {0}; Secure Boot: {1}; memory integrity running: {2} (VBS status {3})" -f
    (Test-TestSigning), (Get-SecureBoot), $integrity.Running, $integrity.Vbs)
  if (-not $integrity.Running) {
    Write-Warning ("memory integrity is not running. Turn it on (Windows Security > Device security > Core " +
      "isolation > Memory integrity, or the registry keys in HVCI.md) and restart; Run refuses to start " +
      "without it unless -AllowHvciOff is given.")
  }
  $crash = Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\CrashControl'
  if ($crash.CrashDumpEnabled -eq 0) { Write-Warning "crash dumps are off: a Verifier bug check will leave no dump to analyze" }

  New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
  $copy = Join-Path $WorkDir $DriverFileName
  Remove-TestService
  Copy-Item -LiteralPath $DriverPath -Destination $copy -Force
  & (Join-Path $PSScriptRoot 'check-image.ps1') -Path $copy
  # A driver without a signature loads only with a test signature in test
  # signing mode; a Microsoft-signed one (attestation, SIGNING.md) loads as is.
  if (-not (Test-TestSigning) -and (Get-AuthenticodeSignature -FilePath $copy).Status -ne 'Valid') {
    throw "the driver is unsigned and test signing is off: bcdedit /set testsigning on (Secure Boot off), restart, then run Enable again"
  }
  $test = Set-TestSignature $copy

  $flags = $VerifierFlags
  if ($LowResources) { $flags = $flags -bor $LowResourcesFlag }
  $flagsText = '0x{0:X8}' -f $flags
  $verifier = Invoke-Native 'verifier.exe' @('/flags', $flagsText, '/driver', $DriverFileName)
  # 0 success, 2 reboot needed (Driver Verifier Command Syntax, Return Codes).
  if ($verifier.ExitCode -ne 0 -and $verifier.ExitCode -ne 2) {
    throw "verifier /flags $flagsText /driver $DriverFileName failed ($($verifier.ExitCode)): $($verifier.Output)"
  }
  (Invoke-Native 'verifier.exe' @('/querysettings')).Output | Set-Content (Join-Path $WorkDir 'verifier-settings.txt') -Encoding ASCII

  $state = [ordered]@{
    EnabledAt = (Get-Date).ToUniversalTime().ToString('o')
    Flags = $flagsText
    LowResources = [bool]$LowResources
    Driver = $copy
    TestCertThumbprint = $(if ($test) { $test.Certificate.Thumbprint } else { $null })
    TestCertCreated = $(if ($test) { $test.Created } else { $false })
    ProductPass = $false
  }
  Save-Json $state $StatePath
  Remove-Item -Force -ErrorAction SilentlyContinue $ResultsPath
  Write-Step "Driver Verifier is set for $DriverFileName with flags $flagsText"
  Write-Host "Next: restart the VM (Restart-Computer), then run: $PSCommandPath -Phase Run"
}

function Invoke-SignInstalled {
  Assert-Administrator
  $state = Read-State
  $service = Get-CimInstance -ClassName Win32_Service -Filter "Name='urnetworkd'" -ErrorAction SilentlyContinue
  if (-not $service) { throw "URnetwork is not installed (no urnetworkd service)" }
  # The service's command line: a quoted path, or a path up to the first space.
  $commandLine = $service.PathName.Trim()
  if ($commandLine.StartsWith('"')) {
    $executable = $commandLine.Substring(1, $commandLine.IndexOf('"', 1) - 1)
  } else {
    $executable = ($commandLine -split ' ')[0]
  }
  $installed = Join-Path (Split-Path -Parent $executable) $DriverFileName
  if (-not (Test-Path $installed)) {
    throw "$installed is missing: install an MSI built with -IncludeDriver (with INSTALLDRIVER=1 if the installer asks for it)"
  }
  & (Join-Path $PSScriptRoot 'check-image.ps1') -Path $installed
  $test = Set-TestSignature $installed
  if ($test) {
    $state.TestCertThumbprint = $test.Certificate.Thumbprint
    $state.TestCertCreated = [bool]($state.TestCertCreated -or $test.Created)
  }
  $state.ProductPass = $true
  Save-Json $state $StatePath
  Write-Host ("Next: in the URnetwork app, exclude an app, connect, use the excluded app, switch networks, " +
    "disconnect, connect again, quit, and uninstall URnetwork (HVCI.md). Then run: $PSCommandPath -Phase Collect")
}

# The child process of the kill step: arms the driver as a controller and
# waits to be killed, so the driver sees its handle close without a CLEAR.
function Invoke-ArmAndWait {
  Initialize-DeviceClient
  $handle = [UrstDevice]::Open($DevicePath)
  $excluded = [UrstDevice]::AppId("$env:SystemRoot\System32\curl.exe")
  $physical = Get-PhysicalAddresses
  [UrstDevice]::Control($handle, [uint32]$Ioctl.SetExcludedPaths, (New-PathsPayload @($excluded))) | Out-Null
  [UrstDevice]::Control($handle, [uint32]$Ioctl.SetMode, (New-UInt32Payload 1)) | Out-Null
  [UrstDevice]::Control($handle, [uint32]$Ioctl.SetPhysicalAddrs, (New-PhysicalPayload $physical)) | Out-Null
  [UrstDevice]::Control($handle, [uint32]$Ioctl.SetEnabled, (New-UInt32Payload 1)) | Out-Null
  Set-Content -Path (Join-Path $WorkDir 'armed.flag') -Value 'armed' -Encoding ASCII
  Start-Sleep -Seconds 600
}

function Invoke-Run {
  Assert-Administrator
  $state = Read-State
  $enabledAt = [DateTime]::Parse($state.EnabledAt).ToUniversalTime()
  $bootedAt = (Get-CimInstance Win32_OperatingSystem).LastBootUpTime.ToUniversalTime()
  if ($bootedAt -lt $enabledAt) { throw "restart the VM first: Driver Verifier settings take effect at boot" }
  $settings = (Invoke-Native 'verifier.exe' @('/querysettings')).Output
  if ($settings -notmatch [regex]::Escape($DriverFileName)) { throw "Driver Verifier is not set for $DriverFileName; run -Phase Enable again" }
  $integrity = Get-MemoryIntegrity
  if (-not $integrity.Running -and -not $AllowHvciOff) {
    throw "memory integrity is not running (VBS status $($integrity.Vbs)); turn it on and restart, or pass -AllowHvciOff for a Verifier-only pass"
  }
  $product = Get-Service -Name urnetworkd -ErrorAction SilentlyContinue
  if ($product -and $product.Status -eq 'Running') {
    throw "urnetworkd is running and owns $ServiceName while connected: Stop-Service urnetworkd for the scripted run"
  }
  if ($state.LowResources) {
    $uptime = (Get-Date).ToUniversalTime() - $bootedAt
    if ($uptime.TotalMinutes -lt 8) {
      $wait = [int](8 * 60 - $uptime.TotalSeconds)
      Write-Step "Low Resources Simulation starts 7 minutes after boot: waiting $wait s"
      Start-Sleep -Seconds $wait
    }
  }

  $transcript = Join-Path $WorkDir ("run-{0}.log" -f (Get-Date -Format 'yyyyMMdd-HHmmss'))
  Start-Transcript -Path $transcript | Out-Null
  $checks = New-Object System.Collections.Generic.List[object]
  $failed = $false
  $run = [ordered]@{
    StartedAt = (Get-Date).ToUniversalTime().ToString('o')
    Cycles = $Cycles
    CompletedCycles = 0
    Completed = $false
    MemoryIntegrityRunning = $integrity.Running
    HvciScan = $null
    Checks = $checks
  }
  $check = {
    param([int]$cycle, [string]$name, [bool]$ok, [string]$detail)
    $checks.Add([pscustomobject]@{ Cycle = $cycle; Check = $name; Ok = $ok; Detail = $detail })
    if ($ok) { Write-Host "  ok   $name $detail" } else { Write-Host "  FAIL $name $detail" }
    if (-not $ok) { throw "check failed: $name $detail" }
  }

  try {
    Initialize-DeviceClient
    $curl = "$env:SystemRoot\System32\curl.exe"
    if (-not (Test-Path $curl)) { throw "$curl is missing (Windows 10 1803 or later has it)" }
    $excludedExe = Join-Path $WorkDir 'urst-excluded.exe'
    $excludedShell = Join-Path $WorkDir 'urst-excluded-cmd.exe'
    Copy-Item $curl $excludedExe -Force
    Copy-Item "$env:SystemRoot\System32\cmd.exe" $excludedShell -Force
    $excluded = @([UrstDevice]::AppId($excludedExe), [UrstDevice]::AppId($excludedShell))
    Remove-TestService

    for ($cycle = 1; $cycle -le $Cycles; $cycle++) {
      Write-Step "cycle $cycle of $Cycles"

      # Load, as the service does: a demand-start kernel service, started.
      $create = Invoke-Native 'sc.exe' @('create', $ServiceName, 'type=', 'kernel', 'start=', 'demand', 'binPath=', $state.Driver)
      & $check $cycle 'create service' ($create.ExitCode -eq 0) $create.Output
      $start = Invoke-Native 'sc.exe' @('start', $ServiceName)
      & $check $cycle 'load' ($start.ExitCode -eq 0) ("sc start exit {0}; see Code Integrity event 3087 if memory integrity blocked it" -f $start.ExitCode)
      & $check $cycle 'running' ((Get-DriverState) -eq 'Running') (Get-DriverState)
      if ($cycle -eq 1) {
        $present = @(Get-WfpKeysPresent 'loaded')
        & $check $cycle 'WFP objects while loaded' ($present.Count -eq $WfpKeys.Count) ("{0} of {1} keys" -f $present.Count, $WfpKeys.Count)
        if ($HvciScan) {
          $scan = Invoke-Native $HvciScan @()
          $scan.Output | Set-Content (Join-Path $WorkDir 'hvciscan.txt') -Encoding ASCII
          $named = $scan.Output -match [regex]::Escape($DriverFileName)
          $run.HvciScan = $(if ($named) { 'names the driver' } else { 'clean' })
          & $check $cycle 'hvciscan' (-not $named) "hvciscan.txt"
        }
      }

      # Connect: exclude two apps, denylist, physical addresses, enabled.
      $handle = [UrstDevice]::Open($DevicePath)
      $physical = Get-PhysicalAddresses
      & $check $cycle 'SET_MODE denylist' (([UrstDevice]::Control($handle, [uint32]$Ioctl.SetMode, (New-UInt32Payload 0))) -eq 0) ''
      & $check $cycle 'SET_EXCLUDED_PATHS' (([UrstDevice]::Control($handle, [uint32]$Ioctl.SetExcludedPaths, (New-PathsPayload $excluded))) -eq 0) ''
      & $check $cycle 'SET_PHYSICAL_ADDRS' (([UrstDevice]::Control($handle, [uint32]$Ioctl.SetPhysicalAddrs, (New-PhysicalPayload $physical))) -eq 0) ("adapter {0}" -f $physical.Adapter)
      & $check $cycle 'SET_ENABLED' (([UrstDevice]::Control($handle, [uint32]$Ioctl.SetEnabled, (New-UInt32Payload 1))) -eq 0) ''

      # The excluded apps bind: curl directly, and curl as a child of the
      # excluded cmd copy (the process-create notify path). Results are logged.
      $probe = Start-Process -FilePath $excludedExe -ArgumentList @('-s', '-o', 'NUL', '--max-time', '5', $ProbeUrl) -NoNewWindow -Wait -PassThru
      $local = Start-Process -FilePath $excludedExe -ArgumentList @('-s', '-o', 'NUL', '--max-time', '2', 'http://127.0.0.1:9/') -NoNewWindow -Wait -PassThru
      $child = Start-Process -FilePath $excludedShell -ArgumentList @('/c', "`"$curl`" -s -o NUL --max-time 5 $ProbeUrl") -NoNewWindow -Wait -PassThru
      Write-Host ("  excluded app: probe exit {0}, loopback exit {1}, child exit {2}" -f $probe.ExitCode, $local.ExitCode, $child.ExitCode)

      # Allowlist: everything but the set is rebound (this script, the
      # controller, never is).
      & $check $cycle 'SET_MODE allowlist' (([UrstDevice]::Control($handle, [uint32]$Ioctl.SetMode, (New-UInt32Payload 1))) -eq 0) ''
      $other = Start-Process -FilePath $curl -ArgumentList @('-s', '-o', 'NUL', '--max-time', '5', $ProbeUrl) -NoNewWindow -Wait -PassThru
      Write-Host ("  app outside the set: exit {0}" -f $other.ExitCode)

      # A network change: the adapter restarts and the service supplies the
      # new addresses; or, with -SkipAdapterRestart, the addresses go away
      # and come back.
      if (-not $SkipAdapterRestart -and $physical.Adapter) {
        Restart-NetAdapter -Name $physical.Adapter -Confirm:$false
        $deadline = (Get-Date).AddSeconds(90)
        do { Start-Sleep -Seconds 2; $physical = Get-PhysicalAddresses } while ($physical.Index4 -eq 0 -and (Get-Date) -lt $deadline)
      } else {
        $none = @{ Index4 = 0; Index6 = 0; Address4 = $null; Address6 = $null }
        & $check $cycle 'SET_PHYSICAL_ADDRS none' (([UrstDevice]::Control($handle, [uint32]$Ioctl.SetPhysicalAddrs, (New-PhysicalPayload $none))) -eq 0) ''
      }
      & $check $cycle 'SET_PHYSICAL_ADDRS after the change' (([UrstDevice]::Control($handle, [uint32]$Ioctl.SetPhysicalAddrs, (New-PhysicalPayload $physical))) -eq 0) ("adapter {0}" -f $physical.Adapter)
      $after = Start-Process -FilePath $excludedExe -ArgumentList @('-s', '-o', 'NUL', '--max-time', '5', $ProbeUrl) -NoNewWindow -Wait -PassThru
      Write-Host ("  after the network change: exit {0}" -f $after.ExitCode)

      # Malformed input: refused or trimmed, never a bug check.
      & $check $cycle 'empty path entry' (([UrstDevice]::Control($handle, [uint32]$Ioctl.SetExcludedPaths, (New-PathsPayload @('', $excluded[0])))) -eq 0) ''
      & $check $cycle 'count beyond the payload' (([UrstDevice]::Control($handle, [uint32]$Ioctl.SetExcludedPaths, (New-PathsPayload @() 0xFFFFFFFFL))) -ne 0) ''
      & $check $cycle 'truncated path set' (([UrstDevice]::Control($handle, [uint32]$Ioctl.SetExcludedPaths, (New-PathsPayload @($excluded[0]) 3))) -eq 0) ''
      & $check $cycle 'short SET_ENABLED' (([UrstDevice]::Control($handle, [uint32]$Ioctl.SetEnabled, [byte[]]@(1, 0))) -ne 0) ''
      & $check $cycle 'unknown IOCTL' (([UrstDevice]::Control($handle, [uint32]0x8000A3FCL, $null)) -ne 0) ''

      # Disconnect: clear and close, as SplitTunnelClient::Close does.
      & $check $cycle 'CLEAR' (([UrstDevice]::Control($handle, [uint32]$Ioctl.Clear, $null)) -eq 0) ''
      $handle.Dispose()

      # The controller killed while armed: the driver disarms on its handle's close.
      $flag = Join-Path $WorkDir 'armed.flag'
      Remove-Item -Force -ErrorAction SilentlyContinue $flag
      $armer = Start-Process -FilePath 'powershell.exe' -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
        "`"$PSCommandPath`"", '-Phase', 'ArmAndWait', '-WorkDir', "`"$WorkDir`"") -WindowStyle Hidden -PassThru
      $deadline = (Get-Date).AddSeconds(60)
      while (-not (Test-Path $flag) -and -not $armer.HasExited -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 500 }
      & $check $cycle 'controller armed' (Test-Path $flag) ''
      Stop-Process -Id $armer.Id -Force
      $armer.WaitForExit()

      # Unload, as SplitTunnelClient::Close does: stop and delete the service.
      Invoke-Native 'sc.exe' @('stop', $ServiceName) | Out-Null
      $deadline = (Get-Date).AddSeconds(30)
      while ((Get-DriverState) -ne 'Stopped' -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 500 }
      & $check $cycle 'unloaded' ((Get-DriverState) -eq 'Stopped') ("state {0}" -f (Get-DriverState))
      $delete = Invoke-Native 'sc.exe' @('delete', $ServiceName)
      & $check $cycle 'service deleted' ($delete.ExitCode -eq 0) $delete.Output
      $left = @(Get-WfpKeysPresent 'unloaded')
      & $check $cycle 'no WFP object left after unload' ($left.Count -eq 0) ($left -join ', ')

      $run.CompletedCycles = $cycle
    }
    $run.Completed = $true
  } catch {
    $failed = $true
    Write-Host "Run stopped: $($_.Exception.Message)"
  } finally {
    Remove-TestService
    $run.FinishedAt = (Get-Date).ToUniversalTime().ToString('o')
    Save-Json $run $ResultsPath
    Stop-Transcript | Out-Null
  }
  Write-Step ("run {0}: {1} of {2} cycles; results in {3}" -f $(if ($failed) { 'stopped' } else { 'finished' }), $run.CompletedCycles, $Cycles, $ResultsPath)
  Write-Host "Next: $PSCommandPath -Phase Collect"
}

function Invoke-Collect {
  Assert-Administrator
  $state = Read-State
  $since = [DateTime]::Parse($state.EnabledAt).ToLocalTime()
  $fail = New-Object System.Collections.Generic.List[string]
  $notes = New-Object System.Collections.Generic.List[string]

  # Bug checks and unexpected restarts since Enable, and their dumps.
  $bugchecks = @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; ProviderName = 'Microsoft-Windows-WER-SystemErrorReporting'; Id = 1001; StartTime = $since } -ErrorAction SilentlyContinue)
  foreach ($entry in $bugchecks) { $fail.Add("bug check at $($entry.TimeCreated): $($entry.Message)") }
  $restarts = @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; ProviderName = 'Microsoft-Windows-Kernel-Power'; Id = 41; StartTime = $since } -ErrorAction SilentlyContinue)
  foreach ($entry in $restarts) { $fail.Add("unexpected restart at $($entry.TimeCreated) (Kernel-Power 41)") }
  $dumps = @(Get-ChildItem -Path "$env:SystemRoot\Minidump\*.dmp", "$env:SystemRoot\MEMORY.DMP" -ErrorAction SilentlyContinue |
    Where-Object { $_.LastWriteTime -ge $since })
  foreach ($dump in $dumps) { $fail.Add("crash dump $($dump.FullName) ($($dump.LastWriteTime)): WinDbg !analyze -v, then !verifier 3 $DriverFileName") }

  # Code Integrity: 3087 is memory integrity blocking a driver ("Memory
  # integrity enablement", Debugging Driver Issues).
  $integrityEvents = @(Get-WinEvent -FilterHashtable @{ LogName = 'Microsoft-Windows-CodeIntegrity/Operational'; StartTime = $since } -ErrorAction SilentlyContinue |
    Where-Object { $_.Message -match [regex]::Escape($DriverFileName) })
  foreach ($entry in $integrityEvents) {
    if ($entry.Id -eq 3087 -or $entry.Level -le 2) {
      $fail.Add("Code Integrity event $($entry.Id) at $($entry.TimeCreated): $($entry.Message)")
    } else {
      $notes.Add("Code Integrity event $($entry.Id) (level $($entry.Level)): $($entry.Message)")
    }
  }

  # Driver Verifier's counters for the driver.
  $query = (Invoke-Native 'verifier.exe' @('/query')).Output
  $query | Set-Content (Join-Path $WorkDir 'verifier-query.txt') -Encoding ASCII
  if ($query -match '(?is)splittunnel\.sys\W+loads:\s*(\d+)\W+unloads:\s*(\d+)') {
    $loads = [int]$Matches[1]
    $unloads = [int]$Matches[2]
    if ($loads -ne $unloads) { $fail.Add("Verifier counts $loads loads but $unloads unloads of $DriverFileName") }
    $notes.Add("Verifier: $loads loads, $unloads unloads")
  } else {
    $notes.Add("Verifier's counters for $DriverFileName were not found in verifier-query.txt; read it")
  }
  if ($query -match '(?is)splittunnel\.sys.*?CurrentNonPagedPoolAllocations:\s*(\d+)' -and [int]$Matches[1] -ne 0) {
    $fail.Add("Verifier counts $($Matches[1]) nonpaged allocations of $DriverFileName still outstanding")
  }

  # The scripted run, unless this was a pass with the app.
  $memoryIntegrity = (Get-MemoryIntegrity).Running
  $incomplete = $false
  if (-not $state.ProductPass) {
    if (-not (Test-Path $ResultsPath)) {
      $incomplete = $true
      $notes.Add("no run results: Run did not finish (a bug check stops it; see above)")
    } else {
      $run = Get-Content -Raw $ResultsPath | ConvertFrom-Json
      foreach ($item in @($run.Checks | Where-Object { -not $_.Ok })) { $fail.Add("cycle $($item.Cycle): $($item.Check) failed $($item.Detail)") }
      if (-not $run.Completed) { $incomplete = $true; $notes.Add("Run finished $($run.CompletedCycles) of $($run.Cycles) cycles") }
      if ($run.HvciScan -eq 'names the driver') { $fail.Add("hvciscan names $DriverFileName (hvciscan.txt)") }
      $memoryIntegrity = $memoryIntegrity -and $run.MemoryIntegrityRunning
    }
  }

  if ($fail.Count -gt 0) { $verdict = 'FAIL' }
  elseif ($incomplete) { $verdict = 'INCOMPLETE' }
  elseif (-not $memoryIntegrity) { $verdict = 'PASS (Driver Verifier only: memory integrity was off, so the HVCI-on run is still owed)' }
  else { $verdict = 'PASS' }

  $report = @("verdict: $verdict", "Verifier flags: $($state.Flags)", "since: $since") +
    @($fail | ForEach-Object { "FAIL: $_" }) + @($notes | ForEach-Object { "note: $_" })
  $report | Set-Content (Join-Path $WorkDir 'verdict.txt') -Encoding ASCII
  $report | ForEach-Object { Write-Host $_ }
  if ($verdict -eq 'FAIL') { exit 1 }
  if ($verdict -eq 'INCOMPLETE') { exit 2 }
  exit 0
}

function Invoke-Disable {
  Assert-Administrator
  Remove-TestService
  Invoke-Native 'verifier.exe' @('/reset') | Out-Null
  if (Test-Path $StatePath) {
    $state = Read-State
    if ($state.TestCertCreated -and $state.TestCertThumbprint) {
      foreach ($storeName in @('My', 'Root', 'TrustedPublisher')) {
        $path = "Cert:\LocalMachine\$storeName\$($state.TestCertThumbprint)"
        if (Test-Path $path) { Remove-Item -Path $path -Force }
      }
    }
  }
  Write-Step "Driver Verifier reset; the test service and certificate are removed. Evidence stays in $WorkDir"
  Write-Host "Next: restart the VM to finish turning Driver Verifier off."
}

switch ($Phase) {
  'Enable' { Invoke-Enable }
  'Run' { Invoke-Run }
  'Collect' { Invoke-Collect }
  'Disable' { Invoke-Disable }
  'SignInstalled' { Invoke-SignInstalled }
  'ArmAndWait' { Invoke-ArmAndWait }
}
