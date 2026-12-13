# Memory integrity (HVCI) and Driver Verifier

Memory integrity, also called hypervisor-protected code integrity (HVCI), is on by
default on clean installs of Windows 11 on compatible hardware. It refuses to load a
driver that breaks its rules, even one Microsoft has signed. This file lists those
rules, how `SplitTunnel.sys` meets each one, what checks it, and how to run the
Driver Verifier pass on a Windows VM.

The sources are Microsoft Learn pages, listed at the end and in `PROVENANCE.md`.

## The rules and their checks

| Rule (Microsoft's name) | The driver | Checked by |
| --- | --- | --- |
| No executable pool (Execute Pool Type) | Every allocation is `ExAllocatePool2(POOL_FLAG_NON_PAGED, ...)`, which is no-execute | guard test; Verifier code integrity (bug check 0xC4, 0x2000) |
| MDL mappings with `MdlMappingNoExecute` (Execute Page Mapping) | No MDL mappings | guard test; Verifier (0x2002) |
| No executable page protection (Execute Page Protection) | No `PAGE_EXECUTE*` | guard test; Verifier (0x2001) |
| No dynamic code; no change to executable memory; no data loaded as executable | None of the DDIs Microsoft lists as able to allocate or map executable memory | guard test |
| No section both writable and executable (Execute-Write Section) | No section pragmas, `__declspec(allocate)`, `/MERGE` or `/SECTION` | guard test (sources and project); `check-image.ps1`; Verifier (0x2003) |
| Sections page aligned (Section Alignment) | WDK default alignment; no `/ALIGN` | `check-image.ps1`; Verifier (0x2004) |
| Import address table outside executable sections (IAT in Executable Section) | No `/MERGE` of `.rdata` into code | `check-image.ps1`; Verifier (0x2005) |
| Control Flow Guard (hardening; memory integrity protects the kernel CFG bitmap) | `/guard:cf` and `/GUARD:CF` in every configuration | project test; `check-image.ps1` (`IMAGE_DLLCHARACTERISTICS_GUARD_CF`) |
| `/INTEGRITYCHECK` (needed by `PsSetCreateProcessNotifyRoutineEx`, else `STATUS_ACCESS_DENIED`) | In every configuration | project test; `check-image.ps1`; lifecycle test |

The checks:

- **Guard test** (`tests/driver_hvci_test.go`, every host test run): scans every
  source the project compiles for executable pool types and flags, older allocators
  without an NX pool type, MDL mappings without `MdlMappingNoExecute`,
  `PAGE_EXECUTE*`, the DDIs on Microsoft's list, and section or linker directives.
  It also checks the project (CFG, `/INTEGRITYCHECK`, no `/MERGE`, `/SECTION`,
  `/ALIGN` or a mitigation turned off), that the build runs the image check, and
  that `verify-driver.ps1`'s IOCTL codes, WFP keys, names and Verifier flags match the
  driver.
- **Lifecycle test** (`tests/driver_lifecycle_test.go` with
  `app/driver/tests/lifecycle-tests.c`, every host test run): `Driver.c` compiled on
  the host against a model of the kernel and WFP calls it makes, each call checked
  against its documented contract (IRQL, pool, spin locks, WFP object and callout
  lifetime, device security). It runs load and unload, three connect and
  disconnect cycles, failed loads at every step, failed allocations, malformed
  and racing IOCTLs, opens by a standard user, and children of excluded apps.
  Negative controls put each fixed defect back and require the matching failure.
- **Image check** (`check-image.ps1`, run by `app/build.ps1` on every
  `-IncludeDriver` build, including the nightly): reads the built `SplitTunnel.sys`
  and fails the build on a writable and executable section, a section or
  `SectionAlignment` off a 0x1000 boundary, the IAT in an executable section, or a
  missing `GUARD_CF` or `FORCE_INTEGRITY` flag.
- **Code Analysis for Drivers** (opt-in): `app/build.ps1 -IncludeDriver
  -DriverCodeAnalysis` also builds the driver with `/p:RunCodeAnalysis=true`, the
  WDK's default driver rule set, which includes the memory integrity warnings
  C30029-C30035; any finding fails the build. It is off by default because it has
  not yet run on the ARM64 build VM. The nightly passes extra `build.ps1` arguments
  through `WIN_BUILD_APP_POWERSHELL_ARGUMENTS`. Microsoft is retiring Code Analysis
  for drivers in favor of CodeQL, which the Windows Hardware Compatibility Program
  requires.
- **Driver Verifier run** (`verify-driver.ps1`, on a Windows VM; below).

There is no WDK project setting for HVCI. `hvciscan` (`hvciscan_amd64.exe`,
`hvciscan_arm64.exe`) is not a WDK tool. It is the "Memory integrity system
readiness scan tool" on the Microsoft Download Center (id 105437, version
10.0.25884.1000), and it scans the drivers of the machine it runs on, not a file.
So the build runs `check-image.ps1`, and the VM run passes `hvciscan` with
`-HvciScan` while the driver is loaded.

## What the audit found (2026-12-12)

The driver already met the memory rules: all of its pool was `ExAllocatePool2`
nonpaged, which is no-execute, and it had no MDL mappings, executable protections,
dynamic code or custom sections. The guard test protects that.

Fixed in the same pass:

- **The driver could not load.** `PsSetCreateProcessNotifyRoutineEx` returns
  `STATUS_ACCESS_DENIED` unless the image has `IMAGE_DLLCHARACTERISTICS_FORCE_INTEGRITY`,
  and the project did not link with `/INTEGRITYCHECK`. It does now.
- **Control Flow Guard** is on in every configuration.
- **Unload left WFP filters behind that would block binds.** The sublayer,
  callouts and filters were added outside a dynamic session, and unload unregistered
  the callouts without deleting the filters. A filter whose callout is unregistered
  is treated as `FWP_ACTION_BLOCK` (`FwpsCalloutUnregisterById0`). These filters had
  no conditions, so they would have matched every bind on the machine. Because the
  service unloads the driver at every disconnect, that would have lasted until the
  next load or a BFE restart. It never happened only because the driver could not
  load. Now the objects live in a dynamic session, which unload closes before it
  unregisters the callouts, as Microsoft's WFP inspect sample does. The filters also
  carry `FWPM_FILTER_FLAG_PERMIT_IF_CALLOUT_UNREGISTERED`, so a filter that is ever
  left behind permits.
- **A failed `DriverEntry` left callouts registered** against a deleted device,
  and an open engine handle. Every setup status is now checked, and a failed setup
  tears down what it added.
- **IRQL.** Path matching called `RtlEqualUnicodeString` (documented
  `PASSIVE_LEVEL`) under the spin lock, at `DISPATCH_LEVEL`, on every bind and
  process creation. It now uses a comparison that ignores ASCII case and is safe at
  `DISPATCH_LEVEL`; both sides are app ids that Windows has already normalized. The
  process-notify routine read what the system passes it, which is not documented
  as nonpaged, under the lock; it now reads it first, copying the image name to
  nonpaged pool.
- **Pool.** An empty path entry made a zero-byte allocation, which Verifier stops
  (bug check 0xC4, parameter 0x00). A path count was trusted to size an allocation
  before the payload was checked. Two `SET_EXCLUDED_PATHS` calls racing could each
  install a set and leak one. Each is fixed, and unload resets everything it frees.

Fixed in a second pass:

- **Any user could open the device.** It was created with `IoCreateDevice`, whose
  default security gives everyone read, write and execute access ("Controlling
  Device Access"), so any user could send the write-access IOCTLs that `Ioctl.h`
  assumed only the service could. A non-WDM driver must name a default security
  descriptor and a class GUID of its own with `IoCreateDeviceSecure`, which now
  uses `SDDL_DEVOBJ_SYS_ALL_ADM_ALL`: "the kernel, system, and administrator
  complete control over the device. No other users may access the device" ("SDDL
  for Device Objects"). The project links `wdmsec.lib`.
- **Children of excluded apps were never excluded.** The process-create tracker
  compared the image name the notification carries (the path it was opened by,
  `\??\C:\...`) with app ids (`\device\harddiskvolume1\...`), which never match.
  Paths now match in one form, the app id: "the lower-case fully qualified device
  path" (`FWPM_CONDITION_ALE_APP_ID`). The driver stores the service's entries
  lowercased, and takes a new process's image path from
  `SeLocateProcessImageName` and lowercases it with `RtlDowncaseUnicodeChar`, all
  at `PASSIVE_LEVEL` (both routines' documented IRQL) before the lock, so non-ASCII
  paths match too.

Both have lifecycle scenarios ("device access", "children of excluded apps"):
the model applies `IoCreateDevice`'s documented default security and the SDDL
given to `IoCreateDeviceSecure` to each open, and gives each new process a
`\??\C:\...` notification name with a separate device path. Both failed before the
fix, and negative controls put each defect back.

Open, not changed here:

- The classify path reads WFP's app id blob under the spin lock. WFP passes it to a
  classify that may run at `DISPATCH_LEVEL`, so it should be nonpaged. Force IRQL
  Checking in the Verifier run would catch it if it were not.

## The Driver Verifier run

### What it needs

- A Windows build machine with Visual Studio 2022 and the WDK (the build VM) to
  build `SplitTunnel.sys`. For example, `app\build.ps1 -Version 0.0.0-0 -SdkZip
  <zip> -Platforms x64 -IncludeDriver` leaves it, with its `.pdb`, in
  `app\driver\x64\Release\`.
- A Windows 10 or 11 test VM of the same architecture. On Hyper-V, use generation 2,
  which supports virtualization-based security. It needs:
  - test signing: `bcdedit /set testsigning on`, which needs Secure Boot off;
  - memory integrity on: Windows Security > Device security > Core isolation >
    Memory integrity, or `EnableVirtualizationBasedSecurity`=1 and
    `Scenarios\HypervisorEnforcedCodeIntegrity\Enabled`=1 under
    `HKLM\SYSTEM\CurrentControlSet\Control\DeviceGuard`, then a restart. Check it
    with `Get-CimInstance -ClassName Win32_DeviceGuard -Namespace
    root\Microsoft\Windows\DeviceGuard`: `SecurityServicesRunning` contains 2;
  - crash dumps on (the default), so a Verifier bug check leaves a dump;
  - no URnetwork app connected (the scripted run owns the driver service);
  - optionally `hvciscan` from the Download Center.

  `verifier.exe` ships with Windows. Copy `check-image.ps1`, `verify-driver.ps1` and
  the built `SplitTunnel.sys` to the VM; nothing needs installing.
- Microsoft's VBS requirements list Secure Boot, and test signing needs it off. If
  memory integrity does not run on the VM with Secure Boot off, do two passes. Run
  the test-signed pass with `-AllowHvciOff`: Verifier's code integrity checks still
  apply the memory integrity rules, and the verdict says that memory integrity was
  off. Then run the memory-integrity-on pass, with Secure Boot on and test signing
  off, once the driver has a Microsoft signature (attestation, `app/SIGNING.md`).
  Enable accepts a validly signed driver without test signing.

### Steps

Run each step from an elevated Windows PowerShell in the folder with the scripts.

1. `.\verify-driver.ps1 -Phase Enable -DriverPath C:\path\SplitTunnel.sys`. This
   runs a preflight report, then `check-image.ps1` on a copy of the driver in
   `C:\urst-verify`. If the copy has no valid signature, it test-signs it with a
   throwaway certificate, trusted on the VM only. Then it runs `verifier /flags
   0x020209BB /driver SplitTunnel.sys`. Restart the VM after this step.
2. `.\verify-driver.ps1 -Phase Run -Cycles 10`, adding `-HvciScan
   C:\tools\hvciscan_amd64.exe` if you have it. Over RDP, add `-SkipAdapterRestart`,
   because restarting the adapter drops the session. A Verifier violation stops the
   VM with a bug check; after it restarts, go to step 3.
3. `.\verify-driver.ps1 -Phase Collect` prints the verdict and writes
   `C:\urst-verify\verdict.txt`. Its exit code is 0 for PASS, 1 for FAIL and 2 for
   INCOMPLETE.
4. Optional, allocation failures: Enable again with `-LowResources`, restart, Run,
   Collect. Low Resources Simulation starts failing the driver's allocations 7
   minutes after boot, and Run waits for that.
5. Optional, with the app: install an MSI built with `-IncludeDriver`, with
   `INSTALLDRIVER=1` if the installer installs the driver only on request. Enable
   with `-DriverPath` set to the installed `SplitTunnel.sys` (next to
   `urnetworkd.exe`), restart, then run `-Phase SignInstalled`. In the app: exclude an app, connect,
   use the excluded app, switch networks (for example Wi-Fi to Ethernet), disconnect,
   connect again, quit, and uninstall. Then Collect.
6. `.\verify-driver.ps1 -Phase Disable`, then restart. This resets Verifier and
   removes the test service and certificate.

### The Verifier flags

`0x020209BB` is the standard set and code integrity checks:

| Flag | Option | Why |
| --- | --- | --- |
| 0x1 | Special pool | Overruns of the path and pid buffers |
| 0x2 | Force IRQL checking | Pageable code or data touched under the spin lock or in classify |
| 0x8 | Pool tracking | Leaks: an unload that still holds pool stops with 0xC4, 0x62 |
| 0x10 | I/O verification | The dispatch routines' IRP handling |
| 0x20 | Deadlock detection | Spin lock use |
| 0x80 | DMA verification | Standard set; the driver does no DMA |
| 0x100 | Security checks | Standard set |
| 0x800 | Miscellaneous checks | Freed memory holding live objects |
| 0x20000 | DDI compliance checking | IRQL and usage rules of the DDIs called |
| 0x2000000 | Code integrity checks | The memory integrity rules at run time (0xC4, 0x2000-0x2005) |

`-LowResources` adds 0x4, Low Resources Simulation. WDF verification, part of
`/standard`, does not apply to this WDM driver. NDIS/WIFI verification is for NDIS
drivers, not WFP callouts. Microsoft deprecated kernel synchronization delay fuzzing
after build 19042.

### The scenarios (Run, per cycle)

Each cycle does what `SplitTunnelClient` does when the service connects and
disconnects, with the scripted process acting as the service.

1. Load: create and start the demand-start kernel service.
2. Exclude two apps: a copy of `curl.exe`, and a copy of `cmd.exe` that starts
   curl as a child. Send their app ids (`FwpmGetAppIdFromFileName0`), denylist mode,
   the default route's addresses, and enable.
3. The excluded apps bind: a fetch of `-ProbeUrl`, a loopback connect, and the
   child. Then switch to allowlist mode, and an app outside the set binds.
4. Network change: restart the adapter, then send the new addresses. With
   `-SkipAdapterRestart`, send no addresses, then the current ones.
5. Malformed input: an empty path entry, a count larger than the payload, a
   truncated set, a short `SET_ENABLED` and an unknown IOCTL.
6. `CLEAR`, then close the handle.
7. Kill the controlling process while the driver is armed: a child PowerShell
   arms the driver and is killed, so the handle closes without a `CLEAR`.
8. Unload: stop the service, which must reach Stopped within 30 s, then delete it.
   `netsh wfp show state` must hold none of the driver's sublayer or callout keys.

In cycle 1, `netsh wfp show state` must hold all three keys while the driver is
loaded, and `hvciscan` runs if given.

### PASS and FAIL

PASS needs all of these:

1. No bug check since Enable: no `Microsoft-Windows-WER-SystemErrorReporting`
   event 1001, no unexpected restart (`Kernel-Power` 41), and no new minidump or
   `MEMORY.DMP`. Verifier reports violations as bug checks: 0xC4 (for example 0x62
   leaked pool at unload, 0x00 a zero-byte allocation, 0x2000-0x2005 code
   integrity), 0xD1 or 0xA (IRQL), 0xC9 (I/O verification), and 0xCE (unloaded with
   operations pending).
2. Every scripted check passed in every cycle. The driver loaded under Verifier,
   each IOCTL returned what it should, each unload finished within 30 s, and no WFP
   object of the driver was left after unload.
3. No Code Integrity event names `SplitTunnel.sys` with ID 3087 (memory integrity
   blocked it) or at level Error.
4. Where `verifier /query` lists the driver, loads equal unloads, and no nonpaged
   allocations are outstanding.
5. If `-HvciScan` was given, its output does not name `SplitTunnel.sys`.
6. Memory integrity ran for the whole run. If it did not, the verdict is "PASS
   (Driver Verifier only ...)", and the memory-integrity-on pass is still owed.

FAIL means one of 1 to 5 was broken. INCOMPLETE means the run did not finish and
nothing failed: run it again.

After a FAIL with a dump, open it in WinDbg with the driver's `.pdb`, then run
`!analyze -v`. For leaked pool, also run `!verifier 3 SplitTunnel.sys`.

The formal test for the Windows Hardware Compatibility Program is the HLK
"HyperVisor Code Integrity Readiness Test". Attestation signing does not need it.

## Sources (Microsoft Learn)

- Driver compatibility with memory integrity (HLK reference):
  https://learn.microsoft.com/windows-hardware/test/hlk/testref/driver-compatibility-with-device-guard
- Implement memory integrity compatible code:
  https://learn.microsoft.com/windows-hardware/drivers/driversecurity/implement-hvci-compatible-code
- Memory integrity enablement (Code Integrity event 3087):
  https://learn.microsoft.com/windows-hardware/design/device-experiences/oem-hvci-enablement
- Enable memory integrity (registry keys, `Win32_DeviceGuard`):
  https://learn.microsoft.com/windows/security/hardware-security/enable-virtualization-based-protection-of-code-integrity
- Virtualization-based Security (VBS) requirements:
  https://learn.microsoft.com/windows-hardware/design/device-experiences/oem-vbs
- Driver Verifier command syntax (flags, rule classes, return codes):
  https://learn.microsoft.com/windows-hardware/drivers/devtest/verifier-command-line
- Bug check 0xC4 DRIVER_VERIFIER_DETECTED_VIOLATION:
  https://learn.microsoft.com/windows-hardware/drivers/debugger/bug-check-0xc4--driver-verifier-detected-violation
- `FwpsCalloutUnregisterById0`, `FWPM_FILTER0`, `FWPM_SESSION0`, Unloading a Callout
  Driver, `FWPS_CALLOUT_CLASSIFY_FN2`; `PsSetCreateProcessNotifyRoutineEx`,
  `ExAllocatePool2`, `RtlEqualUnicodeString`, `RtlUpcaseUnicodeChar`,
  `ExAcquireSpinLockShared` (WDK reference).
- `/guard (Enable Control Flow Guard)` and `/INTEGRITYCHECK` (MSVC reference); PE
  Format (Win32).
- Code Analysis for Drivers; How to run Code Analysis for drivers; C30029.
- Memory integrity system readiness scan tool (`hvciscan`):
  https://www.microsoft.com/download/details.aspx?id=105437
- MIT Windows-driver-samples `network/trans/inspect/sys/TL_drv.c`: a dynamic WFP
  session, and the engine closed before the callouts are unregistered.
