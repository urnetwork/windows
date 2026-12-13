/*
 * URnetwork split-tunnel driver (SplitTunnel.sys).
 *
 * A WFP callout driver that redirects excluded processes' outbound socket
 * binds to the physical interface, so those apps bypass the VPN tunnel.
 * Clean-room from Microsoft docs + MIT Windows-driver-samples (PROVENANCE.md).
 *
 * Memory integrity (HVCI): every allocation is ExAllocatePool2 with
 * POOL_FLAG_NON_PAGED, which is no-execute; there are no MDL mappings, no
 * executable page protections, no dynamic code and no custom sections. HVCI.md
 * lists the rules and how each is checked (guard test, image check, Driver
 * Verifier).
 *
 * IRQL: the lock is an EX_SPIN_LOCK, so everything done under it runs at
 * DISPATCH_LEVEL and touches only nonpaged memory, as does the classify path
 * (classifyFn runs at IRQL <= DISPATCH_LEVEL).
 *
 * Unload leaves nothing behind: the WFP objects live in a dynamic session that
 * unload, or a failed DriverEntry, closes before unregistering the callouts,
 * and every allocation is freed.
 *
 * Access: only SYSTEM (the service) and Administrators can open the device
 * (IoCreateDeviceSecure, SDDL_DEVOBJ_SYS_ALL_ADM_ALL).
 *
 * Paths are matched in one form, the WFP app id: the lower-case device path
 * (FWPM_CONDITION_ALE_APP_ID). The service sends app ids, stored lowercased; a
 * bind's ALE_APP_ID is one; a new process's image path is made one
 * (UrstProcessAppId).
 *
 * SPDX-License-Identifier: MPL-2.0
 */

#include <ntifs.h>  // SeLocateProcessImageName; before ntddk.h
#include <ntddk.h>
#include <wdmsec.h>  // IoCreateDeviceSecure, SDDL_DEVOBJ_SYS_ALL_ADM_ALL
#define INITGUID
#include <guiddef.h>
#include <fwpsk.h>
#include <fwpmk.h>

#include "Ioctl.h"

// ---- identity ------------------------------------------------------------

// WFP sublayer + callout GUIDs (stable; registered in DriverEntry).
//
// The redirect decision is PROCESS-based, never destination-based: we redirect
// the socket binds of excluded processes and consult no remote/destination IP.
// ALE_BIND_REDIRECT is therefore the right layer — it fires at bind() with the
// owning process id in the metadata and no destination in scope, so the
// exclusion is inherently "which socket", not "which destination".
// (Microsoft WFP redirection docs; MIT trans samples.)
// {2B3C4D5E-6F70-4811-9A2B-3C4D5E6F7081}
DEFINE_GUID(URST_SUBLAYER, 0x2b3c4d5e, 0x6f70, 0x4811, 0x9a, 0x2b, 0x3c, 0x4d, 0x5e, 0x6f, 0x70, 0x81);
// {3C4D5E6F-7081-4922-AB3C-4D5E6F708192}
DEFINE_GUID(URST_CALLOUT_BIND_V4, 0x3c4d5e6f, 0x7081, 0x4922, 0xab, 0x3c, 0x4d, 0x5e, 0x6f, 0x70, 0x81, 0x92);
// {4D5E6F70-8192-4A33-BC4D-5E6F70819203}
DEFINE_GUID(URST_CALLOUT_BIND_V6, 0x4d5e6f70, 0x8192, 0x4a33, 0xbc, 0x4d, 0x5e, 0x6f, 0x70, 0x81, 0x92, 0x03);
// The device's setup class for IoCreateDeviceSecure: a class of its own, as
// WdmlibIoCreateDeviceSecure's documentation requires, so an administrator's
// registry override of the class's security applies to this device alone.
// {55DDED85-9715-4AB6-AA28-BEA8AC8C4B0D}
DEFINE_GUID(URST_DEVICE_CLASS, 0x55dded85, 0x9715, 0x4ab6, 0xaa, 0x28, 0xbe, 0xa8, 0xac, 0x8c, 0x4b, 0x0d);

#define URST_DEVICE_NAME L"\\Device\\URnetworkSplitTunnel"
#define URST_SYMLINK_NAME L"\\DosDevices\\URnetworkSplitTunnel"
#define URST_POOL_TAG 'tSrU'
// The longest path a UNICODE_STRING holds: its Length is a USHORT byte count.
#define URST_MAX_PATH_BYTES 0xFFFEUL

// Function role types (wdm.h), so Code Analysis for Drivers knows each entry
// point's contract; see HVCI.md.
DRIVER_INITIALIZE DriverEntry;
static DRIVER_UNLOAD UrstUnload;
_Dispatch_type_(IRP_MJ_CREATE) _Dispatch_type_(IRP_MJ_CLOSE)
static DRIVER_DISPATCH UrstCreateClose;
_Dispatch_type_(IRP_MJ_DEVICE_CONTROL)
static DRIVER_DISPATCH UrstDeviceControl;

// ---- state ---------------------------------------------------------------

typedef struct _URST_STATE {
  HANDLE engine;              // WFP engine handle
  UINT32 calloutIdV4;         // registered callout ids (for unregister)
  UINT32 calloutIdV6;
  HANDLE injectHandle;        // redirect handle (FwpsRedirectHandleCreate)
  DEVICE_OBJECT* device;

  EX_SPIN_LOCK lock;          // guards the fields below
  BOOLEAN enabled;
  BOOLEAN allowlist;          // FALSE = denylist (redirect the path set); TRUE = allowlist (redirect all BUT the set)
  HANDLE servicePid;          // the process that opened the device (urnetworkd); never redirected, in either mode
  URST_PHYSICAL_ADDRS physical;

  // excluded image paths (owned copies)
  UNICODE_STRING* paths;
  ULONG pathCount;

  // tracked excluded process ids (excluded image or descendant); simple growable
  // array for the skeleton — a hash set is the hardening follow-up.
  HANDLE* trackedPids;
  ULONG trackedCount;
  ULONG trackedCapacity;
} URST_STATE;

static URST_STATE g_state;

// ---- exclusion set helpers ----------------------------------------------

static BOOLEAN UrstIsPidTracked(HANDLE pid) {
  // caller holds the lock (shared)
  for (ULONG i = 0; i < g_state.trackedCount; ++i) {
    if (g_state.trackedPids[i] == pid) return TRUE;
  }
  return FALSE;
}

static VOID UrstTrackPid(HANDLE pid) {
  // caller holds the lock (exclusive)
  if (UrstIsPidTracked(pid)) return;
  if (g_state.trackedCount == g_state.trackedCapacity) {
    ULONG newCap = g_state.trackedCapacity ? g_state.trackedCapacity * 2 : 32;
    HANDLE* grown = ExAllocatePool2(POOL_FLAG_NON_PAGED, newCap * sizeof(HANDLE), URST_POOL_TAG);
    if (!grown) return;
    if (g_state.trackedPids) {
      RtlCopyMemory(grown, g_state.trackedPids, g_state.trackedCount * sizeof(HANDLE));
      ExFreePoolWithTag(g_state.trackedPids, URST_POOL_TAG);
    }
    g_state.trackedPids = grown;
    g_state.trackedCapacity = newCap;
  }
  g_state.trackedPids[g_state.trackedCount++] = pid;
}

static VOID UrstUntrackPid(HANDLE pid) {
  for (ULONG i = 0; i < g_state.trackedCount; ++i) {
    if (g_state.trackedPids[i] == pid) {
      g_state.trackedPids[i] = g_state.trackedPids[--g_state.trackedCount];
      return;
    }
  }
}

// Equal paths, ignoring ASCII case. It runs under the spin lock, at
// DISPATCH_LEVEL, where RtlEqualUnicodeString (documented IRQL PASSIVE_LEVEL)
// and RtlUpcaseUnicodeChar (<= APC_LEVEL) may not be called. Both sides are
// already in the one form paths are matched in (the file header), lowercased
// at PASSIVE_LEVEL with RtlDowncaseUnicodeChar; the ASCII folding is only a
// tolerance.
static BOOLEAN UrstPathEqual(PCUNICODE_STRING a, PCUNICODE_STRING b) {
  if (a->Length != b->Length) return FALSE;
  USHORT count = (USHORT)(a->Length / sizeof(WCHAR));
  for (USHORT i = 0; i < count; ++i) {
    WCHAR x = a->Buffer[i];
    WCHAR y = b->Buffer[i];
    if (x >= L'A' && x <= L'Z') x = (WCHAR)(x + (L'a' - L'A'));
    if (y >= L'A' && y <= L'Z') y = (WCHAR)(y + (L'a' - L'A'));
    if (x != y) return FALSE;
  }
  return TRUE;
}

// Match of an image path against the current path set (denylist: the bypass
// set; allowlist: the keep-on-tunnel set). Used by the process-create tracker
// and the classify direct-match on ALE_APP_ID. Caller holds the lock, and the
// image is in nonpaged memory.
static BOOLEAN UrstImageInSet(PCUNICODE_STRING image) {
  for (ULONG i = 0; i < g_state.pathCount; ++i) {
    if (UrstPathEqual(image, &g_state.paths[i])) return TRUE;
  }
  return FALSE;
}

// Frees a path set. Called with no lock held.
static VOID UrstFreePaths(UNICODE_STRING* paths, ULONG count) {
  if (!paths) return;
  for (ULONG i = 0; i < count; ++i) {
    if (paths[i].Buffer) ExFreePoolWithTag(paths[i].Buffer, URST_POOL_TAG);
  }
  ExFreePoolWithTag(paths, URST_POOL_TAG);
}

// Installs a new path set (NULL, 0 to clear) and disarms, as IOCTL_URST_CLEAR
// always has: disabled, denylist, no tracked pids. The swap is one critical
// section, so two concurrent callers can never drop a set without freeing it;
// the old set is freed after the lock is released.
static VOID UrstReplacePaths(UNICODE_STRING* paths, ULONG count) {
  KIRQL irql = ExAcquireSpinLockExclusive(&g_state.lock);
  UNICODE_STRING* oldPaths = g_state.paths;
  ULONG oldCount = g_state.pathCount;
  g_state.paths = paths;
  g_state.pathCount = count;
  g_state.trackedCount = 0;  // stop tracking; new launches re-evaluate
  g_state.enabled = FALSE;
  g_state.allowlist = FALSE;  // reset to denylist default
  ExReleaseSpinLockExclusive(&g_state.lock, irql);
  UrstFreePaths(oldPaths, oldCount);
}

// ---- process create/exit notify ------------------------------------------
// PsSetCreateProcessNotifyRoutineEx (Microsoft docs): track excluded image
// launches and their descendants; drop pids on exit. This is how "child of an
// excluded app is also excluded" is implemented (README spec).

// A new process's image as an app id - its full path, which
// SeLocateProcessImageName gives as a device path, lowercased with
// RtlDowncaseUnicodeChar (FWPM_CONDITION_ALE_APP_ID is "the lower-case fully
// qualified device path") - copied to nonpaged pool, which the caller frees.
// Left empty if there is none or no memory: then there is no direct match. Not
// the name in PS_CREATE_NOTIFY_INFO: that is the path the image was opened by
// (\??\C:\...), which never equals an app id. PASSIVE_LEVEL, as both routines
// require.
static VOID UrstProcessAppId(PEPROCESS process, UNICODE_STRING* appId) {
  PUNICODE_STRING name = NULL;
  if (!NT_SUCCESS(SeLocateProcessImageName(process, &name)) || !name) return;
  if (name->Buffer && name->Length) {
    appId->Buffer = ExAllocatePool2(POOL_FLAG_NON_PAGED, name->Length, URST_POOL_TAG);
    if (appId->Buffer) {
      USHORT count = (USHORT)(name->Length / sizeof(WCHAR));
      for (USHORT i = 0; i < count; ++i) appId->Buffer[i] = RtlDowncaseUnicodeChar(name->Buffer[i]);
      appId->Length = name->Length;
      appId->MaximumLength = name->Length;
    }
  }
  // The caller frees SeLocateProcessImageName's buffer (its Remarks).
  ExFreePool(name);
}

static VOID UrstCreateProcessNotify(PEPROCESS process, HANDLE pid,
                                    PPS_CREATE_NOTIFY_INFO info) {
  if (info) {
    // Process created. Nothing the system passes here is documented as
    // nonpaged, and the match runs under the spin lock at DISPATCH_LEVEL, so
    // read it all first, here at PASSIVE_LEVEL (the notify routine's IRQL).
    HANDLE parent = info->ParentProcessId;
    HANDLE creator = info->CreatingThreadId.UniqueProcess;
    UNICODE_STRING image = {0};
    UrstProcessAppId(process, &image);
    KIRQL irql = ExAcquireSpinLockExclusive(&g_state.lock);
    BOOLEAN excluded = (BOOLEAN)(image.Buffer != NULL && UrstImageInSet(&image));
    if (!excluded) {
      // inherit exclusion from an excluded parent (child-process inheritance)
      excluded = (BOOLEAN)(UrstIsPidTracked(parent) || UrstIsPidTracked(creator));
    }
    if (excluded) UrstTrackPid(pid);
    ExReleaseSpinLockExclusive(&g_state.lock, irql);
    if (image.Buffer) ExFreePoolWithTag(image.Buffer, URST_POOL_TAG);
  } else {
    // process exited
    KIRQL irql = ExAcquireSpinLockExclusive(&g_state.lock);
    UrstUntrackPid(pid);
    ExReleaseSpinLockExclusive(&g_state.lock, irql);
  }
}

// ---- WFP classify (the redirect) -----------------------------------------
// At ALE_BIND_REDIRECT the flow's owning process id is in the metadata; if it
// is tracked (excluded) and redirection is enabled with a physical interface,
// rewrite the bind to egress the physical interface. Fail-open otherwise.

static void NTAPI UrstClassify(const FWPS_INCOMING_VALUES* inFixedValues,
                               const FWPS_INCOMING_METADATA_VALUES* inMetaValues,
                               void* layerData, const void* classifyContext,
                               const FWPS_FILTER* filter, UINT64 flowContext,
                               FWPS_CLASSIFY_OUT* classifyOut) {
  UNREFERENCED_PARAMETER(flowContext);
  UNREFERENCED_PARAMETER(layerData);

  // Default: permit unchanged (fail-open).
  classifyOut->actionType = FWP_ACTION_PERMIT;
  if (!(classifyOut->rights & FWPS_RIGHT_ACTION_WRITE)) return;

  // The ONLY exclusion criterion is the owning process. We look at no remote or
  // destination address here — this is per-socket (per-process) redirection.
  if (!FWPS_IS_METADATA_FIELD_PRESENT(inMetaValues, FWPS_METADATA_FIELD_PROCESS_ID))
    return;
  HANDLE pid = (HANDLE)(ULONG_PTR)inMetaValues->processId;

  // WFP hands us the binding process's IMAGE PATH as the ALE_APP_ID fixed value
  // (NT device-path form). Matching on it directly classifies ANY process -
  // already-running or new - on its next bind, with no relaunch and no pre-
  // tracking. Defensive: validate valueCount/type/blob before use; if unavailable,
  // appId stays empty and we fall back to the tracked-pid set (fail-safe: no match).
  UNICODE_STRING appId;
  appId.Buffer = NULL;
  appId.Length = 0;
  appId.MaximumLength = 0;
  if (inFixedValues) {
    UINT32 idx = (inFixedValues->layerId == FWPS_LAYER_ALE_BIND_REDIRECT_V6)
                     ? FWPS_FIELD_ALE_BIND_REDIRECT_V6_ALE_APP_ID
                     : FWPS_FIELD_ALE_BIND_REDIRECT_V4_ALE_APP_ID;
    if (idx < inFixedValues->valueCount) {
      const FWP_VALUE0* v = &inFixedValues->incomingValue[idx].value;
      if (v->type == FWP_BYTE_BLOB_TYPE && v->byteBlob && v->byteBlob->data &&
          v->byteBlob->size >= sizeof(WCHAR)) {
        SIZE_T bytes = v->byteBlob->size - sizeof(WCHAR);  // drop the null terminator
        if (bytes > 0xFFFE) bytes = 0xFFFE;                // UNICODE_STRING.Length is USHORT
        appId.Buffer = (PWCH)v->byteBlob->data;
        appId.Length = (USHORT)bytes;
        appId.MaximumLength = (USHORT)bytes;
      }
    }
  }

  // Snapshot the decision + physical source under the lock. The controlling VPN
  // service (urnetworkd) is NEVER rebound in either mode. A process MATCHES if its
  // image is in the set (catches already-running apps) OR it is a tracked
  // descendant of a matched app. Denylist: redirect matches (the bypass set).
  // Allowlist: redirect everything EXCEPT matches (the keep-on-tunnel set).
  // The app id is WFP's classify data, read here at DISPATCH_LEVEL; the Driver
  // Verifier run's Force IRQL Checking would catch it being pageable (HVCI.md).
  URST_PHYSICAL_ADDRS physical;
  KIRQL irql = ExAcquireSpinLockShared(&g_state.lock);
  BOOLEAN match = (appId.Length != 0 && UrstImageInSet(&appId)) || UrstIsPidTracked(pid);
  BOOLEAN isService = (g_state.servicePid != NULL && pid == g_state.servicePid);
  BOOLEAN redirect = g_state.enabled && !isService &&
                     (g_state.allowlist ? !match : match);
  physical = g_state.physical;
  ExReleaseSpinLockShared(&g_state.lock, irql);
  if (!redirect) return;

  // Rewrite this excluded socket's bind to the physical interface's source
  // address, so it egresses the physical NIC and bypasses the tun's default
  // route. Purely process-scoped; no destination is consulted.
  // (FwpsAcquireWritableLayerDataPointer + FwpsApplyModifiedLayerData, WFP
  //  bind-redirect sample.) Hardening surface (R10): Driver Verifier + tests.
  // FwpsAcquireClassifyHandle/AcquireWritableLayerDataPointer/ApplyModifiedLayerData/
  // ReleaseClassifyHandle take a UINT64 classify handle (not a HANDLE) - using HANDLE
  // trips C4047/C4024 (indirection mismatch) -> C2220 under warnings-as-errors.
  UINT64 classifyHandle = 0;
  NTSTATUS status = FwpsAcquireClassifyHandle((void*)classifyContext, 0, &classifyHandle);
  if (!NT_SUCCESS(status)) return;  // fail-open

  FWPS_BIND_REQUEST* bindRequest = NULL;
  status = FwpsAcquireWritableLayerDataPointer(classifyHandle, filter->filterId, 0,
                                               (PVOID*)&bindRequest, classifyOut);
  if (NT_SUCCESS(status) && bindRequest) {
    SOCKADDR_STORAGE* local = &bindRequest->localAddressAndPort;
    if (local->ss_family == AF_INET && physical.InterfaceIndex4 != 0) {
      SOCKADDR_IN* sin = (SOCKADDR_IN*)local;
      RtlCopyMemory(&sin->sin_addr, physical.Address4, sizeof(physical.Address4));
    } else if (local->ss_family == AF_INET6 && physical.InterfaceIndex6 != 0) {
      SOCKADDR_IN6* sin6 = (SOCKADDR_IN6*)local;
      RtlCopyMemory(&sin6->sin6_addr, physical.Address6, sizeof(physical.Address6));
    }
    FwpsApplyModifiedLayerData(classifyHandle, bindRequest, 0);
  }
  FwpsReleaseClassifyHandle(classifyHandle);

  // Known refinement (not destination-based exclusion): an excluded process that
  // talks to 127.0.0.1 after we rebind it to the physical source would break its
  // loopback. Mullvad-style designs add a COMPLEMENTARY connect-redirect that,
  // for loopback/local *destinations only*, reverts the source to loopback. That
  // is a safety fixup keyed on the destination being local — it never changes
  // WHICH sockets are excluded (still purely the process set). Deferred to the
  // hardening pass (R10) so we do not ship an unverified second callout.
}

static NTSTATUS NTAPI UrstNotify(FWPS_CALLOUT_NOTIFY_TYPE type,
                                 const GUID* filterKey, const FWPS_FILTER* filter) {
  UNREFERENCED_PARAMETER(type);
  UNREFERENCED_PARAMETER(filterKey);
  UNREFERENCED_PARAMETER(filter);
  return STATUS_SUCCESS;
}

// ---- WFP setup -----------------------------------------------------------

static NTSTATUS UrstRegisterCallout(const GUID* calloutKey, UINT32* calloutId) {
  FWPS_CALLOUT callout = {0};
  callout.calloutKey = *calloutKey;
  callout.classifyFn = UrstClassify;
  callout.notifyFn = UrstNotify;
  return FwpsCalloutRegister(g_state.device, &callout, calloutId);
}

static NTSTATUS UrstAddFilter(const GUID* layerKey, const GUID* calloutKey,
                              const wchar_t* name) {
  FWPM_CALLOUT mCallout = {0};
  mCallout.calloutKey = *calloutKey;
  mCallout.displayData.name = (wchar_t*)name;
  mCallout.applicableLayer = *layerKey;
  NTSTATUS status = FwpmCalloutAdd(g_state.engine, &mCallout, NULL, NULL);
  if (!NT_SUCCESS(status)) return status;

  FWPM_FILTER filter = {0};
  filter.layerKey = *layerKey;
  filter.subLayerKey = URST_SUBLAYER;
  filter.displayData.name = (wchar_t*)name;
  // Fail open if this filter ever outlives its callout: a filter whose callout
  // is unregistered is otherwise treated as FWP_ACTION_BLOCK, for every bind on
  // the machine (FwpsCalloutUnregisterById0 remarks; FWPM_FILTER0 flags).
  filter.flags = FWPM_FILTER_FLAG_PERMIT_IF_CALLOUT_UNREGISTERED;
  filter.action.type = FWP_ACTION_CALLOUT_UNKNOWN;
  filter.action.calloutKey = *calloutKey;
  filter.weight.type = FWP_EMPTY;  // auto-weight
  filter.numFilterConditions = 0;  // all flows; the classify decides
  return FwpmFilterAdd(g_state.engine, &filter, NULL, NULL);
}

// Any failure fails DriverEntry, whose cleanup (UrstTeardownWfp) removes
// whatever was added, so a driver that loads always has all of its filters.
static NTSTATUS UrstSetupWfp(void) {
  // A dynamic session: the objects added during it (the sublayer, callouts and
  // filters below) are deleted when it ends (FWPM_SESSION0), so closing the
  // engine handle at unload leaves nothing in the filter engine (MIT WFP
  // inspect sample, TL_drv.c).
  FWPM_SESSION session = {0};
  session.flags = FWPM_SESSION_FLAG_DYNAMIC;
  NTSTATUS status = FwpmEngineOpen(NULL, RPC_C_AUTHN_WINNT, NULL, &session, &g_state.engine);
  if (!NT_SUCCESS(status)) return status;

  FWPM_SUBLAYER sublayer = {0};
  sublayer.subLayerKey = URST_SUBLAYER;
  sublayer.displayData.name = L"URnetwork split tunnel";
  sublayer.weight = 0x8000;
  status = FwpmSubLayerAdd(g_state.engine, &sublayer, NULL);

  // Callouts are registered before the filters that name them are added.
  if (NT_SUCCESS(status))
    status = UrstRegisterCallout(&URST_CALLOUT_BIND_V4, &g_state.calloutIdV4);
  if (NT_SUCCESS(status))
    status = UrstRegisterCallout(&URST_CALLOUT_BIND_V6, &g_state.calloutIdV6);
  if (NT_SUCCESS(status))
    status = UrstAddFilter(&FWPM_LAYER_ALE_BIND_REDIRECT_V4, &URST_CALLOUT_BIND_V4, L"URnetwork bind v4");
  if (NT_SUCCESS(status))
    status = UrstAddFilter(&FWPM_LAYER_ALE_BIND_REDIRECT_V6, &URST_CALLOUT_BIND_V6, L"URnetwork bind v6");
  if (!NT_SUCCESS(status)) return status;

  FwpsRedirectHandleCreate(&URST_SUBLAYER, 0, &g_state.injectHandle);
  return STATUS_SUCCESS;
}

// Closes the dynamic session first, which deletes the filters (and the callout
// and sublayer objects) this driver added, then unregisters the callouts, so no
// filter names a callout when it is unregistered (the MIT inspect sample's
// order). The driver associates no flow contexts, so unregistering cannot
// return STATUS_DEVICE_BUSY. Safe after a partial setup: each step undoes only
// what exists.
static VOID UrstTeardownWfp(void) {
  if (g_state.engine) {
    FwpmEngineClose(g_state.engine);
    g_state.engine = NULL;
  }
  if (g_state.calloutIdV4) {
    FwpsCalloutUnregisterById(g_state.calloutIdV4);
    g_state.calloutIdV4 = 0;
  }
  if (g_state.calloutIdV6) {
    FwpsCalloutUnregisterById(g_state.calloutIdV6);
    g_state.calloutIdV6 = 0;
  }
  if (g_state.injectHandle) {
    FwpsRedirectHandleDestroy(g_state.injectHandle);
    g_state.injectHandle = NULL;
  }
}

// ---- IOCTL ---------------------------------------------------------------

static VOID UrstClearExcluded(void) { UrstReplacePaths(NULL, 0); }

// Parse the packed URST_EXCLUDED_PATHS payload into owned UNICODE_STRINGs. A
// truncated payload keeps the entries before the cut, as it always has.
static NTSTATUS UrstSetExcludedPaths(const UINT8* buf, ULONG len) {
  if (len < sizeof(URST_EXCLUDED_PATHS_HEADER)) return STATUS_BUFFER_TOO_SMALL;
  const URST_EXCLUDED_PATHS_HEADER* hdr = (const URST_EXCLUDED_PATHS_HEADER*)buf;
  ULONG count = hdr->Count;
  ULONG offset = (ULONG)sizeof(URST_EXCLUDED_PATHS_HEADER);

  // Every entry takes at least its UINT16 length, so a count the payload cannot
  // hold is malformed: refuse it before sizing a nonpaged allocation by it.
  if (count > (len - offset) / sizeof(UINT16)) return STATUS_INVALID_PARAMETER;

  UNICODE_STRING* paths = NULL;
  if (count) {
    paths = ExAllocatePool2(POOL_FLAG_NON_PAGED, count * sizeof(UNICODE_STRING), URST_POOL_TAG);
    if (!paths) return STATUS_INSUFFICIENT_RESOURCES;
  }
  ULONG stored = 0;
  for (ULONG entry = 0; entry < count; ++entry) {
    if (len - offset < sizeof(UINT16)) break;
    UINT16 chars = *(const UINT16*)(buf + offset);
    offset += (ULONG)sizeof(UINT16);
    ULONG bytes = (ULONG)(chars * sizeof(WCHAR));
    if (len - offset < bytes) break;
    const UINT8* text = buf + offset;
    offset += bytes;
    // An empty path matches nothing, and allocating it would be a zero-byte
    // allocation, which ExAllocatePool2 does not allow and Driver Verifier
    // stops with bug check 0xC4, parameter 0x00. A path longer than a
    // UNICODE_STRING holds would be truncated into a different path. Skip both.
    if (chars == 0 || bytes > URST_MAX_PATH_BYTES) continue;
    WCHAR* copy = ExAllocatePool2(POOL_FLAG_NON_PAGED, bytes, URST_POOL_TAG);
    if (!copy) break;
    RtlCopyMemory(copy, text, bytes);
    // Stored in the one form paths are matched in, lowercased; IOCTLs arrive
    // at PASSIVE_LEVEL, RtlDowncaseUnicodeChar's IRQL.
    for (UINT16 c = 0; c < chars; ++c) copy[c] = RtlDowncaseUnicodeChar(copy[c]);
    paths[stored].Buffer = copy;
    paths[stored].Length = (USHORT)bytes;
    paths[stored].MaximumLength = (USHORT)bytes;
    ++stored;
  }
  if (paths && stored == 0) {
    ExFreePoolWithTag(paths, URST_POOL_TAG);
    paths = NULL;
  }

  UrstReplacePaths(paths, stored);
  return STATUS_SUCCESS;
}

static NTSTATUS UrstDeviceControl(DEVICE_OBJECT* device, IRP* irp) {
  UNREFERENCED_PARAMETER(device);
  IO_STACK_LOCATION* stack = IoGetCurrentIrpStackLocation(irp);
  ULONG code = stack->Parameters.DeviceIoControl.IoControlCode;
  ULONG inLen = stack->Parameters.DeviceIoControl.InputBufferLength;
  void* buf = irp->AssociatedIrp.SystemBuffer;
  NTSTATUS status = STATUS_SUCCESS;

  switch (code) {
    case IOCTL_URST_SET_ENABLED:
      if (inLen >= sizeof(URST_ENABLED)) {
        KIRQL irql = ExAcquireSpinLockExclusive(&g_state.lock);
        g_state.enabled = ((URST_ENABLED*)buf)->Enabled != 0;
        ExReleaseSpinLockExclusive(&g_state.lock, irql);
      } else status = STATUS_BUFFER_TOO_SMALL;
      break;
    case IOCTL_URST_SET_PHYSICAL_ADDRS:
      if (inLen >= sizeof(URST_PHYSICAL_ADDRS)) {
        KIRQL irql = ExAcquireSpinLockExclusive(&g_state.lock);
        g_state.physical = *(URST_PHYSICAL_ADDRS*)buf;
        ExReleaseSpinLockExclusive(&g_state.lock, irql);
      } else status = STATUS_BUFFER_TOO_SMALL;
      break;
    case IOCTL_URST_SET_EXCLUDED_PATHS:
      status = UrstSetExcludedPaths((const UINT8*)buf, inLen);
      break;
    case IOCTL_URST_SET_MODE:
      if (inLen >= sizeof(URST_MODE)) {
        KIRQL irql = ExAcquireSpinLockExclusive(&g_state.lock);
        g_state.allowlist = ((URST_MODE*)buf)->Allowlist != 0;
        ExReleaseSpinLockExclusive(&g_state.lock, irql);
      } else status = STATUS_BUFFER_TOO_SMALL;
      break;
    case IOCTL_URST_CLEAR:
      UrstClearExcluded();
      break;
    default:
      status = STATUS_INVALID_DEVICE_REQUEST;
      break;
  }

  irp->IoStatus.Status = status;
  irp->IoStatus.Information = 0;
  IoCompleteRequest(irp, IO_NO_INCREMENT);
  return status;
}

static NTSTATUS UrstCreateClose(DEVICE_OBJECT* device, IRP* irp) {
  UNREFERENCED_PARAMETER(device);
  // Record the controlling service (urnetworkd) as the process that opens this
  // device, so the classify path can ALWAYS exempt it. This is essential in
  // allowlist mode, where every non-included process is redirected and the
  // create-notify tracker cannot catch the already-running service. Only an
  // admin/SYSTEM handle can open the device (FILE_WRITE_ACCESS, see Ioctl.h).
  IO_STACK_LOCATION* stack = IoGetCurrentIrpStackLocation(irp);
  if (stack->MajorFunction == IRP_MJ_CREATE) {
    KIRQL irql = ExAcquireSpinLockExclusive(&g_state.lock);
    g_state.servicePid = PsGetCurrentProcessId();
    ExReleaseSpinLockExclusive(&g_state.lock, irql);
  } else if (stack->MajorFunction == IRP_MJ_CLOSE) {
    BOOLEAN wasController;
    KIRQL irql = ExAcquireSpinLockExclusive(&g_state.lock);
    wasController = (BOOLEAN)(g_state.servicePid == PsGetCurrentProcessId());
    if (wasController) g_state.servicePid = NULL;
    ExReleaseSpinLockExclusive(&g_state.lock, irql);

    // The controlling service just went away — and the kernel issues this IRP
    // however it went, including TerminateProcess, so this is the ONLY cleanup
    // that survives an abnormal exit. Disarm rather than fail open.
    //
    // Leaving the rules armed is worse than having no split tunneling at all.
    // In allowlist mode redirect is !match, so every process outside the
    // keep-set keeps having its bind rewritten to the physical source address
    // the now-dead service last supplied. One DHCP renew or NIC change later
    // that address no longer exists and EVERY process on the machine loses
    // network until reboot. Nothing in user mode recovers it — not the
    // service's startup sweep, not `urnetworkd revert` — because the state
    // lives here. UrstClearExcluded frees the path set and clears enabled.
    if (wasController) UrstClearExcluded();
  }
  irp->IoStatus.Status = STATUS_SUCCESS;
  irp->IoStatus.Information = 0;
  IoCompleteRequest(irp, IO_NO_INCREMENT);
  return STATUS_SUCCESS;
}

// ---- lifecycle -----------------------------------------------------------

// Undoes DriverEntry in reverse: the notify routine (removal waits for
// in-flight callbacks, PsSetCreateProcessNotifyRoutineEx), the WFP objects and
// callouts, every allocation, then the symbolic link and the device, which is
// deleted only after its callouts are unregistered ("Unloading a Callout
// Driver"). Driver Verifier's pool tracking stops an unload that leaks pool
// (bug check 0xC4, parameter 0x62).
static VOID UrstUnload(DRIVER_OBJECT* driver) {
  UNICODE_STRING symlink;
  RtlInitUnicodeString(&symlink, URST_SYMLINK_NAME);
  PsSetCreateProcessNotifyRoutineEx(UrstCreateProcessNotify, TRUE /*remove*/);
  UrstTeardownWfp();
  UrstClearExcluded();
  if (g_state.trackedPids) {
    ExFreePoolWithTag(g_state.trackedPids, URST_POOL_TAG);
    g_state.trackedPids = NULL;
    g_state.trackedCapacity = 0;
  }
  IoDeleteSymbolicLink(&symlink);
  if (driver->DeviceObject) IoDeleteDevice(driver->DeviceObject);
}

NTSTATUS DriverEntry(DRIVER_OBJECT* driver, UNICODE_STRING* registryPath) {
  UNREFERENCED_PARAMETER(registryPath);
  RtlZeroMemory(&g_state, sizeof(g_state));

  UNICODE_STRING deviceName, symlink;
  RtlInitUnicodeString(&deviceName, URST_DEVICE_NAME);
  RtlInitUnicodeString(&symlink, URST_SYMLINK_NAME);

  // Only SYSTEM (the service) and Administrators may open the device, which is
  // what Ioctl.h assumes. IoCreateDevice's default security gives everyone
  // else read, write and execute ("Controlling Device Access"); a non-WDM
  // driver names its own with IoCreateDeviceSecure and a class GUID of its own.
  // SDDL_DEVOBJ_SYS_ALL_ADM_ALL "allows the kernel, system, and administrator
  // complete control over the device. No other users may access the device"
  // ("SDDL for Device Objects"). FILE_DEVICE_SECURE_OPEN applies it to opens
  // of names under the device too.
  NTSTATUS status = IoCreateDeviceSecure(driver, 0, &deviceName, FILE_DEVICE_NETWORK,
                                         FILE_DEVICE_SECURE_OPEN, FALSE, &SDDL_DEVOBJ_SYS_ALL_ADM_ALL,
                                         &URST_DEVICE_CLASS, &g_state.device);
  if (!NT_SUCCESS(status)) return status;
  status = IoCreateSymbolicLink(&symlink, &deviceName);
  if (!NT_SUCCESS(status)) {
    IoDeleteDevice(g_state.device);
    return status;
  }

  driver->MajorFunction[IRP_MJ_CREATE] = UrstCreateClose;
  driver->MajorFunction[IRP_MJ_CLOSE] = UrstCreateClose;
  driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = UrstDeviceControl;
  driver->DriverUnload = UrstUnload;

  // Returns STATUS_ACCESS_DENIED unless the image has
  // IMAGE_DLLCHARACTERISTICS_FORCE_INTEGRITY, which SplitTunnel.vcxproj sets
  // with /INTEGRITYCHECK (PsSetCreateProcessNotifyRoutineEx return values).
  status = PsSetCreateProcessNotifyRoutineEx(UrstCreateProcessNotify, FALSE);
  if (!NT_SUCCESS(status)) {
    IoDeleteSymbolicLink(&symlink);
    IoDeleteDevice(g_state.device);
    return status;
  }

  status = UrstSetupWfp();
  if (!NT_SUCCESS(status)) {
    // Close the session and unregister the callouts before the device goes: a
    // failed load leaves no WFP object, no callout and no notify routine.
    UrstTeardownWfp();
    PsSetCreateProcessNotifyRoutineEx(UrstCreateProcessNotify, TRUE);
    IoDeleteSymbolicLink(&symlink);
    IoDeleteDevice(g_state.device);
    return status;
  }

  return STATUS_SUCCESS;
}
