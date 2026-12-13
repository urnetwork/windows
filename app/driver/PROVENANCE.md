# Split-tunnel driver — provenance & clean-room record

This driver is a **clean-room implementation** so the entire URnetwork Windows
distribution stays free of GPL code and the driver ships under **MPL-2.0**, like
the rest of URnetwork. GPL split-tunnel drivers (e.g. Mullvad's
`win-split-tunnel`) were **not** consulted for their source.

## Permitted sources (only these)

The mechanism — redirecting a process's socket binds via a WFP callout — is a
documented Windows platform capability. Implementation draws ONLY from:

1. **Microsoft Learn / WDK documentation** (public API reference):
   - WFP redirection layers: `FWPM_LAYER_ALE_BIND_REDIRECT_V4/V6`,
     `FWPM_LAYER_ALE_CONNECT_REDIRECT_V4/V6`.
   - Redirect APIs: `FwpsRedirectHandleCreate`, `FwpsAcquireWritableLayerDataPointer`,
     `FwpsApplyModifiedLayerData`, `FwpsAcquireClassifyHandle`,
     `FwpsPendClassify`, `FwpsCompleteClassify`.
   - Callout registration: `FwpsCalloutRegister`, `FwpmCalloutAdd`,
     `FwpmFilterAdd`, `FwpmSubLayerAdd`, `FwpmEngineOpen`.
   - Process tracking: `PsSetCreateProcessNotifyRoutineEx`,
     `ZwQueryInformationProcess` / `SeLocateProcessImageName`.
   - WDM/WDF device + IOCTL: `IoCreateDevice`, `IoCreateSymbolicLink`,
     `IRP_MJ_DEVICE_CONTROL`.
   - Memory integrity (HVCI) hardening (2026-12-12; `HVCI.md`): "Driver
     compatibility with memory integrity" (HLK), "Implement memory integrity
     compatible code", "Memory integrity enablement", "Enable memory
     integrity", "Virtualization-based Security (VBS)", Driver Verifier command
     syntax, bug check 0xC4, `FwpsCalloutUnregisterById0`, `FWPM_FILTER0`,
     `FWPM_SESSION0`, "Unloading a Callout Driver", `FWPS_CALLOUT_CLASSIFY_FN2`,
     `PsSetCreateProcessNotifyRoutineEx`, `ExAllocatePool2`,
     `RtlEqualUnicodeString`, `RtlUpcaseUnicodeChar`, `ExAcquireSpinLockShared`,
     the MSVC `/guard` and `/INTEGRITYCHECK` pages, the PE Format, "Code Analysis
     for Drivers", "Index of Windows Driver Kit Tools", `netsh wfp`, and the
     Download Center page for the memory integrity readiness scan tool
     (`hvciscan`).
   - Device access and path matching (2026-12-13; `HVCI.md`):
     `WdmlibIoCreateDeviceSecure` (`IoCreateDeviceSecure`), "SDDL for Device
     Objects", "Controlling Device Access (WDM)", `SeLocateProcessImageName`,
     `RtlDowncaseUnicodeChar`, and "Filtering condition identifiers"
     (`FWPM_CONDITION_ALE_APP_ID`: the lower-case device path).
2. **Microsoft Windows-driver-samples** (MIT-licensed, github.com/microsoft/Windows-driver-samples):
   - `network/trans/*` WFP callout samples (inspection/proxy/redirect) for the
     callout registration and classify/redirect mechanics.
   - `network/trans/inspect/sys/TL_drv.c`: the dynamic engine session
     (`FWPM_SESSION_FLAG_DYNAMIC`) and the unload order (close the engine, then
     unregister the callouts) that `UrstSetupWfp` and `UrstTeardownWfp` follow.
3. Public vendor **design write-ups / blog posts** (prose only) may inform the
   behavioral spec in `README.md` — never their source code.

## Discipline

- No developer who writes or reviews driver code reads any GPL driver source.
- Every non-obvious API use cites the Microsoft doc or MIT sample it came from,
  in a comment at the call site.
- This file is updated when a new source is consulted. If in doubt, it is out.
- The host test model (`tests/model/*.h`) declares only what `Driver.c` uses,
  under the WDK's names, written from the Microsoft Learn reference pages, not
  copied from WDK headers; its layer keys are synthetic.

## Attestation signing

The built `SplitTunnel.sys` is a kernel driver: Windows 10 1607+ requires
Microsoft attestation signing (EV cert + Partner Center `.cab` submission). That
pipeline is release infrastructure separate from this source and is set up in
M0. The driver here is unsigned dev-built; test-signing mode is required to load
it during development (`bcdedit /set testsigning on`).
