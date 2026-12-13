// Driver lifecycle tests: SplitTunnel.sys's Driver.c, compiled on the host
// against a model of the kernel and WFP interfaces it uses (model/*.h), driven
// through what the service does on connect and disconnect - load, IOCTLs,
// binds, process notifications, unload - plus failed loads, failed allocations,
// malformed input and racing IOCTLs. tests/driver_lifecycle_test.go builds and
// runs it on every host test run.
//
// Every model call checks the contract Microsoft documents for it, and the
// model keeps what Driver Verifier would track, so the run stops what a
// Verifier run on Windows would:
//
// - IRQL. The spin lock raises to DISPATCH_LEVEL (ExAcquireSpinLockShared);
//   RtlEqualUnicodeString is PASSIVE_LEVEL; the WFP management, callout
//   registration, process-notify and device calls are PASSIVE_LEVEL; a
//   classify runs at <= DISPATCH_LEVEL (classifyFn). Memory the system passes
//   to the process-notify routine is pageable here, and raising IRQL to
//   DISPATCH_LEVEL makes it inaccessible, as Force IRQL Checking does: touching
//   it then faults the run.
// - Pool. ExAllocatePool2 needs a non-zero size (bug check 0xC4, parameter
//   0x00) and NX pool (memory integrity, 0x2000); nothing may be left
//   allocated after unload (pool tracking, 0x62).
// - Spin locks: no recursive acquisition (it deadlocks), no release of a lock
//   not held.
// - WFP. A dynamic session's objects are deleted when it closes (FWPM_SESSION0);
//   other objects outlive the driver. A filter whose callout is unregistered
//   is a block filter unless it has FWPM_FILTER_FLAG_PERMIT_IF_CALLOUT_
//   UNREGISTERED (FwpsCalloutUnregisterById0). Callouts must be unregistered
//   before the device object is deleted ("Unloading a Callout Driver").
// - PsSetCreateProcessNotifyRoutineEx returns STATUS_ACCESS_DENIED unless the
//   image has IMAGE_DLLCHARACTERISTICS_FORCE_INTEGRITY: the build defines
//   URST_MODEL_FORCE_INTEGRITY from whether SplitTunnel.vcxproj links with
//   /INTEGRITYCHECK.
// - Device access. The I/O manager checks an open against the device's
//   security: IoCreateDevice's default gives administrators all access and
//   everyone else read, write and execute ("Controlling Device Access");
//   IoCreateDeviceSecure applies the SDDL it is given, and needs a class GUID.
// - Process images. PS_CREATE_NOTIFY_INFO names the image by the path it was
//   opened by (\??\C:\...); SeLocateProcessImageName gives its device path in a
//   buffer the caller frees with ExFreePool, which is pageable here.
//
// A broken contract prints a VIOLATION line, a wrong result a FAIL line; the
// exit status is non-zero if either happened.
//
// SPDX-License-Identifier: MPL-2.0

#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#ifndef URST_MODEL_FORCE_INTEGRITY
#error "define URST_MODEL_FORCE_INTEGRITY: 1 if SplitTunnel.vcxproj links with /INTEGRITYCHECK, else 0"
#endif

// Driver.c's own conversions are held to -Wconversion here, standing in for
// MSVC's C4244/C4267 under the driver build's warnings-as-errors.
#pragma GCC diagnostic push
#pragma GCC diagnostic error "-Wconversion"
#pragma GCC diagnostic error "-Wsign-conversion"
#include "../Driver.c"
#pragma GCC diagnostic pop

// Every model header this file implements, whether or not Driver.c includes it.
#include <ntifs.h>
#include <wdmsec.h>

#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS MAP_ANON
#endif

// ---- reporting --------------------------------------------------------------

static const char* g_scenario = "";
static int g_violations;
static int g_failures;

static void Violation(const char* format, ...) {
  va_list arguments;
  va_start(arguments, format);
  printf("VIOLATION [%s]: ", g_scenario);
  vprintf(format, arguments);
  printf("\n");
  va_end(arguments);
  ++g_violations;
}

static void Fail(const char* format, ...) {
  va_list arguments;
  va_start(arguments, format);
  printf("FAIL [%s]: ", g_scenario);
  vprintf(format, arguments);
  printf("\n");
  va_end(arguments);
  ++g_failures;
}

#define CHECK(condition, ...) \
  do {                        \
    if (!(condition)) Fail(__VA_ARGS__); \
  } while (0)

// ---- IRQL and pageable memory -----------------------------------------------

static KIRQL g_irql = PASSIVE_LEVEL;

#define MAX_PAGEABLE 8
static void* g_pageable[MAX_PAGEABLE];
static size_t g_pageableSize[MAX_PAGEABLE];
static int g_pageableDriverFrees[MAX_PAGEABLE];  // handed to the driver, which must free it

static void ProtectPageable(int protection) {
  for (int i = 0; i < MAX_PAGEABLE; ++i) {
    if (g_pageable[i] && mprotect(g_pageable[i], g_pageableSize[i], protection) != 0) {
      perror("mprotect");
      exit(2);
    }
  }
}

static void SetIrql(KIRQL irql) {
  if (irql >= DISPATCH_LEVEL && g_irql < DISPATCH_LEVEL) ProtectPageable(PROT_NONE);
  if (irql < DISPATCH_LEVEL && g_irql >= DISPATCH_LEVEL) ProtectPageable(PROT_READ | PROT_WRITE);
  g_irql = irql;
}

static void OnFault(int signal) {
  static const char message[] =
      "VIOLATION: pageable memory touched at DISPATCH_LEVEL; Driver Verifier's Force IRQL "
      "Checking stops this\n";
  (void)signal;
  ssize_t written = write(STDOUT_FILENO, message, sizeof(message) - 1);
  (void)written;
  _exit(3);
}

static void* PageableAlloc(size_t bytes, int driverFrees) {
  size_t page = (size_t)sysconf(_SC_PAGESIZE);
  size_t size = (bytes + page - 1) / page * page;
  for (int i = 0; i < MAX_PAGEABLE; ++i) {
    if (!g_pageable[i]) {
      void* memory = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
      if (memory == MAP_FAILED) {
        perror("mmap");
        exit(2);
      }
      g_pageable[i] = memory;
      g_pageableSize[i] = size;
      g_pageableDriverFrees[i] = driverFrees;
      return memory;
    }
  }
  fprintf(stderr, "too many pageable regions\n");
  exit(2);
}

static void PageableFree(void* memory) {
  for (int i = 0; i < MAX_PAGEABLE; ++i) {
    if (g_pageable[i] == memory) {
      munmap(memory, g_pageableSize[i]);
      g_pageable[i] = NULL;
      g_pageableDriverFrees[i] = 0;
      return;
    }
  }
}

// The pageable regions the driver was handed and has not freed.
static int PageableTheDriverOwes(void) {
  int count = 0;
  for (int i = 0; i < MAX_PAGEABLE; ++i) count += g_pageable[i] != NULL && g_pageableDriverFrees[i];
  return count;
}

static void RequirePassive(const char* routine) {
  if (g_irql != PASSIVE_LEVEL) {
    Violation("%s called at IRQL %d; its documented IRQL is PASSIVE_LEVEL", routine, g_irql);
  }
}

// ---- injected failures --------------------------------------------------------

typedef enum {
  FAIL_NONE,
  FAIL_CREATE_DEVICE,
  FAIL_SYMBOLIC_LINK,
  FAIL_NOTIFY_ROUTINE,
  FAIL_ENGINE_OPEN,
  FAIL_SUBLAYER_ADD,
  FAIL_CALLOUT_REGISTER,
  FAIL_CALLOUT_ADD,
  FAIL_FILTER_ADD,
} FailPoint;

static FailPoint g_failPoint;
static int g_failOccurrence;     // fail this call of g_failPoint (0 = the next)
static long g_failAllocationIn = -1;  // fail the allocation this many from now (0 = the next)
static int g_failEngineClose;

static int ShouldFail(FailPoint point) {
  if (g_failPoint != point) return 0;
  if (g_failOccurrence-- > 0) return 0;
  g_failPoint = FAIL_NONE;
  return 1;
}

// ---- pool ---------------------------------------------------------------------

typedef struct {
  void* address;
  size_t bytes;
  ULONG tag;
} Allocation;

#define MAX_ALLOCATIONS 1024
static Allocation g_allocations[MAX_ALLOCATIONS];
static int g_allocationCount;

PVOID ExAllocatePool2(POOL_FLAGS flags, SIZE_T bytes, ULONG tag) {
  if (g_irql > DISPATCH_LEVEL) Violation("ExAllocatePool2 above DISPATCH_LEVEL");
  if (bytes == 0) {
    Violation("zero-byte pool allocation: ExAllocatePool2 needs a non-zero size, and Driver "
              "Verifier stops it with bug check 0xC4, parameter 0x00");
  }
  if (flags & POOL_FLAG_NON_PAGED_EXECUTE) {
    Violation("executable pool: memory integrity requires no-execute pool (bug check 0xC4, "
              "parameter 0x2000)");
  }
  if (!(flags & POOL_FLAG_NON_PAGED)) {
    Violation("pageable pool: the driver touches its pool under the spin lock");
  }
  if (tag == 0) Violation("pool tag 0 is invalid (ExAllocatePool2)");
  // Nonpaged pool cannot satisfy a request this large; neither should the host.
  if (bytes > 256u * 1024 * 1024) return NULL;
  if (g_failAllocationIn == 0) {
    g_failAllocationIn = -1;
    return NULL;
  }
  if (g_failAllocationIn > 0) --g_failAllocationIn;
  if (g_allocationCount == MAX_ALLOCATIONS) {
    fprintf(stderr, "model allocation table full\n");
    exit(2);
  }
  void* memory = calloc(1, bytes ? bytes : 1);
  g_allocations[g_allocationCount].address = memory;
  g_allocations[g_allocationCount].bytes = bytes;
  g_allocations[g_allocationCount].tag = tag;
  ++g_allocationCount;
  return memory;
}

VOID ExFreePoolWithTag(PVOID memory, ULONG tag) {
  if (g_irql > DISPATCH_LEVEL) Violation("ExFreePoolWithTag above DISPATCH_LEVEL");
  for (int i = 0; i < g_allocationCount; ++i) {
    if (g_allocations[i].address == memory) {
      if (g_allocations[i].tag != tag) Violation("pool freed with a tag it was not allocated with");
      free(memory);
      g_allocations[i] = g_allocations[--g_allocationCount];
      return;
    }
  }
  Violation("freed memory that is not allocated pool (a double free?)");
}

// Frees pool of any tag: the driver's own, or a buffer the system handed it.
VOID ExFreePool(PVOID memory) {
  for (int i = 0; i < MAX_PAGEABLE; ++i) {
    if (g_pageable[i] == memory) {
      if (!g_pageableDriverFrees[i]) Violation("freed system memory the driver was not given to free");
      if (g_irql >= DISPATCH_LEVEL) Violation("freed pageable pool at DISPATCH_LEVEL");
      PageableFree(memory);
      return;
    }
  }
  for (int i = 0; i < g_allocationCount; ++i) {
    if (g_allocations[i].address == memory) {
      free(memory);
      g_allocations[i] = g_allocations[--g_allocationCount];
      return;
    }
  }
  Violation("ExFreePool of memory that is not pool (a double free?)");
}

// ---- spin lock ------------------------------------------------------------------

// Runs once, after the next exclusive release: a second caller arriving in the
// window between two of the first caller's critical sections.
static void (*g_afterExclusiveRelease)(void);

KIRQL ExAcquireSpinLockExclusive(EX_SPIN_LOCK* lock) {
  if (g_irql > DISPATCH_LEVEL) Violation("ExAcquireSpinLockExclusive above DISPATCH_LEVEL");
  if (*lock != 0) Violation("spin lock acquired while already held: recursive acquisition deadlocks");
  *lock = -1;
  KIRQL old = g_irql;
  SetIrql(DISPATCH_LEVEL);
  return old;
}

VOID ExReleaseSpinLockExclusive(EX_SPIN_LOCK* lock, KIRQL oldIrql) {
  if (*lock != -1) Violation("released a spin lock that is not held exclusively");
  *lock = 0;
  SetIrql(oldIrql);
  if (g_afterExclusiveRelease) {
    void (*hook)(void) = g_afterExclusiveRelease;
    g_afterExclusiveRelease = NULL;
    hook();
  }
}

KIRQL ExAcquireSpinLockShared(EX_SPIN_LOCK* lock) {
  if (g_irql > DISPATCH_LEVEL) Violation("ExAcquireSpinLockShared above DISPATCH_LEVEL");
  if (*lock != 0) Violation("spin lock acquired while already held: recursive acquisition deadlocks");
  *lock = 1;
  KIRQL old = g_irql;
  SetIrql(DISPATCH_LEVEL);
  return old;
}

VOID ExReleaseSpinLockShared(EX_SPIN_LOCK* lock, KIRQL oldIrql) {
  if (*lock != 1) Violation("released a spin lock that is not held shared");
  *lock = 0;
  SetIrql(oldIrql);
}

// ---- runtime --------------------------------------------------------------------

VOID RtlInitUnicodeString(PUNICODE_STRING destination, PCWSTR source) {
  size_t length = 0;
  while (source && source[length]) ++length;
  destination->Buffer = (PWCH)source;
  destination->Length = (USHORT)(length * sizeof(WCHAR));
  destination->MaximumLength = (USHORT)((length + 1) * sizeof(WCHAR));
}

static WCHAR AsciiLower(WCHAR c) { return (c >= 'A' && c <= 'Z') ? (WCHAR)(c + ('a' - 'A')) : c; }

// Lowercases ASCII and the Latin-1 capitals, which is all the scenarios use.
WCHAR RtlDowncaseUnicodeChar(WCHAR c) {
  RequirePassive("RtlDowncaseUnicodeChar");
  if (c >= 'A' && c <= 'Z') return (WCHAR)(c + ('a' - 'A'));
  if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return (WCHAR)(c + 0x20);
  return c;
}

BOOLEAN RtlEqualUnicodeString(PCUNICODE_STRING a, PCUNICODE_STRING b, BOOLEAN caseInsensitive) {
  RequirePassive("RtlEqualUnicodeString");
  if (a->Length != b->Length) return FALSE;
  for (size_t i = 0; i < a->Length / sizeof(WCHAR); ++i) {
    WCHAR x = caseInsensitive ? AsciiLower(a->Buffer[i]) : a->Buffer[i];
    WCHAR y = caseInsensitive ? AsciiLower(b->Buffer[i]) : b->Buffer[i];
    if (x != y) return FALSE;
  }
  return TRUE;
}

// ---- I/O manager ------------------------------------------------------------------

static DRIVER_OBJECT g_driver;
static DEVICE_OBJECT* g_device;
static int g_symbolicLinks;
// The device's security, in SDDL.
static char g_deviceSddl[256];

// "For most device types and characteristics, the default security
// descriptor gives full access (GENERIC_ALL) to administrators, and read,
// write, and execute access (GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE)
// access to everyone else" (Controlling Device Access).
#define DEFAULT_DEVICE_SDDL "D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGWGX;;;WD)"

// The predefined SDDL strings ("SDDL for Device Objects").
static const WCHAR kSysAllAdmAll[] = L"D:P(A;;GA;;;SY)(A;;GA;;;BA)";
static const WCHAR kSysAllAdmRwxWorldR[] = L"D:P(A;;GA;;;SY)(A;;GRGWGX;;;BA)(A;;GR;;;WD)";
const UNICODE_STRING SDDL_DEVOBJ_SYS_ALL_ADM_ALL = {
    sizeof(kSysAllAdmAll) - sizeof(WCHAR), sizeof(kSysAllAdmAll), (PWCH)kSysAllAdmAll};
const UNICODE_STRING SDDL_DEVOBJ_SYS_ALL_ADM_RWX_WORLD_R = {
    sizeof(kSysAllAdmRwxWorldR) - sizeof(WCHAR), sizeof(kSysAllAdmRwxWorldR), (PWCH)kSysAllAdmRwxWorldR};

static NTSTATUS CreateDevice(PDRIVER_OBJECT driver, PDEVICE_OBJECT* device, const char* sddl) {
  RequirePassive("IoCreateDevice");
  if (ShouldFail(FAIL_CREATE_DEVICE)) return STATUS_INSUFFICIENT_RESOURCES;
  if (g_device) Violation("a second device object");
  g_device = calloc(1, sizeof(DEVICE_OBJECT));
  g_device->DriverObject = driver;
  driver->DeviceObject = g_device;
  *device = g_device;
  snprintf(g_deviceSddl, sizeof(g_deviceSddl), "%s", sddl);
  return STATUS_SUCCESS;
}

NTSTATUS IoCreateDevice(PDRIVER_OBJECT driver, ULONG extensionSize, PUNICODE_STRING name,
                        ULONG type, ULONG characteristics, BOOLEAN exclusive,
                        PDEVICE_OBJECT* device) {
  (void)extensionSize, (void)name, (void)type, (void)characteristics, (void)exclusive;
  return CreateDevice(driver, device, DEFAULT_DEVICE_SDDL);
}

NTSTATUS WdmlibIoCreateDeviceSecure(PDRIVER_OBJECT driver, ULONG extensionSize, PUNICODE_STRING name,
                                    DEVICE_TYPE type, ULONG characteristics, BOOLEAN exclusive,
                                    PCUNICODE_STRING sddl, LPCGUID classGuid, PDEVICE_OBJECT* device) {
  (void)extensionSize, (void)name, (void)type, (void)characteristics, (void)exclusive;
  // "Non-WDM drivers must specify a default security descriptor and class GUID
  // for any named device objects they create" (Controlling Device Access).
  if (!classGuid) Violation("IoCreateDeviceSecure without a device class GUID of the driver's own");
  if (!sddl || !sddl->Buffer) {
    Violation("IoCreateDeviceSecure without an SDDL string");
    return STATUS_INVALID_PARAMETER;
  }
  char text[sizeof(g_deviceSddl)];
  size_t length = sddl->Length / sizeof(WCHAR);
  if (length >= sizeof(text)) length = sizeof(text) - 1;
  for (size_t i = 0; i < length; ++i) text[i] = (char)sddl->Buffer[i];
  text[length] = 0;
  return CreateDevice(driver, device, text);
}

static int RegisteredCalloutCount(void);

VOID IoDeleteDevice(PDEVICE_OBJECT device) {
  RequirePassive("IoDeleteDevice");
  if (!device || device != g_device) {
    Violation("deleted a device object that does not exist");
    return;
  }
  if (RegisteredCalloutCount() != 0) {
    Violation("device object deleted with %d callout(s) still registered against it; "
              "unregister them first (Unloading a Callout Driver)", RegisteredCalloutCount());
  }
  device->DriverObject->DeviceObject = NULL;
  free(device);
  g_device = NULL;
}

NTSTATUS IoCreateSymbolicLink(PUNICODE_STRING link, PUNICODE_STRING device) {
  (void)link, (void)device;
  RequirePassive("IoCreateSymbolicLink");
  if (ShouldFail(FAIL_SYMBOLIC_LINK)) return STATUS_INSUFFICIENT_RESOURCES;
  ++g_symbolicLinks;
  return STATUS_SUCCESS;
}

NTSTATUS IoDeleteSymbolicLink(PUNICODE_STRING link) {
  (void)link;
  RequirePassive("IoDeleteSymbolicLink");
  if (g_symbolicLinks == 0) {
    Violation("deleted a symbolic link that does not exist");
    return STATUS_UNSUCCESSFUL;
  }
  --g_symbolicLinks;
  return STATUS_SUCCESS;
}

VOID IoCompleteRequest(PIRP irp, char priorityBoost) {
  (void)priorityBoost;
  if (g_irql > DISPATCH_LEVEL) Violation("IoCompleteRequest above DISPATCH_LEVEL");
  ++irp->ModelCompletions;
}

// ---- process notifications ------------------------------------------------------------

static PCREATE_PROCESS_NOTIFY_ROUTINE_EX g_notifyRoutine;
static HANDLE g_currentProcessId;

NTSTATUS PsSetCreateProcessNotifyRoutineEx(PCREATE_PROCESS_NOTIFY_ROUTINE_EX routine,
                                           BOOLEAN remove) {
  RequirePassive("PsSetCreateProcessNotifyRoutineEx");
  if (remove) {
    if (g_notifyRoutine != routine) {
      Violation("removed a process notify routine that is not registered");
      return STATUS_INVALID_PARAMETER;
    }
    g_notifyRoutine = NULL;
    return STATUS_SUCCESS;
  }
  if (!URST_MODEL_FORCE_INTEGRITY) return STATUS_ACCESS_DENIED;
  if (ShouldFail(FAIL_NOTIFY_ROUTINE)) return STATUS_INVALID_PARAMETER;
  if (g_notifyRoutine) return STATUS_INVALID_PARAMETER;
  g_notifyRoutine = routine;
  return STATUS_SUCCESS;
}

HANDLE PsGetCurrentProcessId(void) { return g_currentProcessId; }

struct _EPROCESS {
  const char* devicePath;
};

// One buffer, the UNICODE_STRING then the name, as SeLocateProcessImageName's
// documentation describes it; pageable here, and the caller's to free.
NTSTATUS SeLocateProcessImageName(PEPROCESS process, PUNICODE_STRING* imageFileName) {
  RequirePassive("SeLocateProcessImageName");
  if (!process || !process->devicePath) return STATUS_NOT_FOUND;
  size_t length = strlen(process->devicePath);
  unsigned char* buffer = PageableAlloc(sizeof(UNICODE_STRING) + (length + 1) * sizeof(WCHAR), 1);
  UNICODE_STRING* name = (UNICODE_STRING*)buffer;
  WCHAR* text = (WCHAR*)(buffer + sizeof(UNICODE_STRING));
  for (size_t i = 0; i < length; ++i) text[i] = (WCHAR)(unsigned char)process->devicePath[i];
  text[length] = 0;
  name->Buffer = text;
  name->Length = (USHORT)(length * sizeof(WCHAR));
  name->MaximumLength = (USHORT)((length + 1) * sizeof(WCHAR));
  *imageFileName = name;
  return STATUS_SUCCESS;
}

// ---- filter engine ------------------------------------------------------------------

enum { KIND_SUBLAYER = 1, KIND_CALLOUT, KIND_FILTER };

typedef struct {
  int live;
  int kind;
  int session;
  GUID key;       // sublayer or callout key
  GUID layer;     // callout's applicable layer, filter's layer
  GUID sublayer;  // filter's sublayer
  GUID callout;   // filter's callout
  UINT32 flags;
  FWP_ACTION_TYPE action;
} BfeObject;

#define MAX_OBJECTS 64
static BfeObject g_objects[MAX_OBJECTS];

typedef struct {
  int open;
  int dynamic;
} Session;

#define MAX_SESSIONS 4
static Session g_sessions[MAX_SESSIONS];

typedef struct {
  int live;
  GUID key;
  UINT32 id;
  FWPS_CALLOUT_CLASSIFY_FN classify;
  void* device;
} RegisteredCallout;

#define MAX_REGISTERED 8
static RegisteredCallout g_registered[MAX_REGISTERED];
static UINT32 g_nextCalloutId = 0x101;
static int g_redirectHandles;
static int g_classifyHandles;

static int SessionIndex(HANDLE engine) {
  intptr_t index = (intptr_t)engine - 1;
  if (index < 0 || index >= MAX_SESSIONS || !g_sessions[index].open) {
    Violation("invalid or closed engine handle");
    return -1;
  }
  return (int)index;
}

static BfeObject* FindObject(int kind, const GUID* key) {
  for (int i = 0; i < MAX_OBJECTS; ++i) {
    if (g_objects[i].live && g_objects[i].kind == kind && IsEqualGUID(&g_objects[i].key, key)) {
      return &g_objects[i];
    }
  }
  return NULL;
}

static BfeObject* NewObject(int kind, int session) {
  for (int i = 0; i < MAX_OBJECTS; ++i) {
    if (!g_objects[i].live) {
      memset(&g_objects[i], 0, sizeof(g_objects[i]));
      g_objects[i].live = 1;
      g_objects[i].kind = kind;
      g_objects[i].session = session;
      return &g_objects[i];
    }
  }
  fprintf(stderr, "model object table full\n");
  exit(2);
}

static int LiveObjectCount(int kind) {
  int count = 0;
  for (int i = 0; i < MAX_OBJECTS; ++i) {
    if (g_objects[i].live && (kind == 0 || g_objects[i].kind == kind)) ++count;
  }
  return count;
}

static RegisteredCallout* FindRegistered(const GUID* key) {
  for (int i = 0; i < MAX_REGISTERED; ++i) {
    if (g_registered[i].live && IsEqualGUID(&g_registered[i].key, key)) return &g_registered[i];
  }
  return NULL;
}

static int RegisteredCalloutCount(void) {
  int count = 0;
  for (int i = 0; i < MAX_REGISTERED; ++i) count += g_registered[i].live;
  return count;
}

NTSTATUS FwpmEngineOpen(const wchar_t* serverName, UINT32 authnService, void* authIdentity,
                        const FWPM_SESSION* session, HANDLE* engineHandle) {
  (void)serverName, (void)authIdentity;
  RequirePassive("FwpmEngineOpen");
  if (authnService != RPC_C_AUTHN_WINNT) Violation("FwpmEngineOpen without RPC_C_AUTHN_WINNT");
  if (ShouldFail(FAIL_ENGINE_OPEN)) return STATUS_UNSUCCESSFUL;
  for (int i = 0; i < MAX_SESSIONS; ++i) {
    if (!g_sessions[i].open) {
      g_sessions[i].open = 1;
      g_sessions[i].dynamic = session && (session->flags & FWPM_SESSION_FLAG_DYNAMIC);
      *engineHandle = (HANDLE)(intptr_t)(i + 1);
      return STATUS_SUCCESS;
    }
  }
  Violation("too many engine sessions open");
  return STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS FwpmEngineClose(HANDLE engineHandle) {
  RequirePassive("FwpmEngineClose");
  int index = SessionIndex(engineHandle);
  if (index < 0) return STATUS_INVALID_PARAMETER;
  g_sessions[index].open = 0;
  if (g_failEngineClose) return STATUS_UNSUCCESSFUL;  // the session ended without its cleanup
  // A dynamic session's objects are deleted when it ends; the rest stay until
  // they are deleted or the BFE restarts.
  if (g_sessions[index].dynamic) {
    for (int i = 0; i < MAX_OBJECTS; ++i) {
      if (g_objects[i].live && g_objects[i].session == index) g_objects[i].live = 0;
    }
  }
  return STATUS_SUCCESS;
}

NTSTATUS FwpmSubLayerAdd(HANDLE engineHandle, const FWPM_SUBLAYER* subLayer, void* sd) {
  (void)sd;
  RequirePassive("FwpmSubLayerAdd");
  int index = SessionIndex(engineHandle);
  if (index < 0) return STATUS_INVALID_PARAMETER;
  if (ShouldFail(FAIL_SUBLAYER_ADD)) return STATUS_UNSUCCESSFUL;
  if (FindObject(KIND_SUBLAYER, &subLayer->subLayerKey)) return STATUS_FWP_ALREADY_EXISTS;
  NewObject(KIND_SUBLAYER, index)->key = subLayer->subLayerKey;
  return STATUS_SUCCESS;
}

NTSTATUS FwpmSubLayerDeleteByKey(HANDLE engineHandle, const GUID* key) {
  RequirePassive("FwpmSubLayerDeleteByKey");
  if (SessionIndex(engineHandle) < 0) return STATUS_INVALID_PARAMETER;
  BfeObject* sublayer = FindObject(KIND_SUBLAYER, key);
  if (!sublayer) return STATUS_FWP_SUBLAYER_NOT_FOUND;
  for (int i = 0; i < MAX_OBJECTS; ++i) {
    if (g_objects[i].live && g_objects[i].kind == KIND_FILTER &&
        IsEqualGUID(&g_objects[i].sublayer, key)) {
      return STATUS_FWP_IN_USE;
    }
  }
  sublayer->live = 0;
  return STATUS_SUCCESS;
}

NTSTATUS FwpmCalloutAdd(HANDLE engineHandle, const FWPM_CALLOUT* callout, void* sd, UINT32* id) {
  (void)sd, (void)id;
  RequirePassive("FwpmCalloutAdd");
  int index = SessionIndex(engineHandle);
  if (index < 0) return STATUS_INVALID_PARAMETER;
  if (ShouldFail(FAIL_CALLOUT_ADD)) return STATUS_UNSUCCESSFUL;
  if (FindObject(KIND_CALLOUT, &callout->calloutKey)) return STATUS_FWP_ALREADY_EXISTS;
  BfeObject* object = NewObject(KIND_CALLOUT, index);
  object->key = callout->calloutKey;
  object->layer = callout->applicableLayer;
  return STATUS_SUCCESS;
}

NTSTATUS FwpmFilterAdd(HANDLE engineHandle, const FWPM_FILTER* filter, void* sd, UINT64* id) {
  (void)sd, (void)id;
  RequirePassive("FwpmFilterAdd");
  int index = SessionIndex(engineHandle);
  if (index < 0) return STATUS_INVALID_PARAMETER;
  if (ShouldFail(FAIL_FILTER_ADD)) return STATUS_UNSUCCESSFUL;
  if (!FindObject(KIND_SUBLAYER, &filter->subLayerKey)) return STATUS_FWP_SUBLAYER_NOT_FOUND;
  if ((filter->action.type & FWP_ACTION_FLAG_CALLOUT) &&
      !FindObject(KIND_CALLOUT, &filter->action.calloutKey)) {
    return STATUS_FWP_CALLOUT_NOT_FOUND;
  }
  // FWPM_FILTER0: the flag is valid only with these two action types.
  if ((filter->flags & FWPM_FILTER_FLAG_PERMIT_IF_CALLOUT_UNREGISTERED) &&
      filter->action.type != FWP_ACTION_CALLOUT_TERMINATING &&
      filter->action.type != FWP_ACTION_CALLOUT_UNKNOWN) {
    return STATUS_INVALID_PARAMETER;
  }
  BfeObject* object = NewObject(KIND_FILTER, index);
  object->layer = filter->layerKey;
  object->sublayer = filter->subLayerKey;
  object->callout = filter->action.calloutKey;
  object->flags = filter->flags;
  object->action = filter->action.type;
  return STATUS_SUCCESS;
}

NTSTATUS FwpsCalloutRegister(void* deviceObject, const FWPS_CALLOUT* callout, UINT32* calloutId) {
  RequirePassive("FwpsCalloutRegister");
  if (!deviceObject || deviceObject != g_device) {
    Violation("callout registered without the driver's device object");
  }
  if (ShouldFail(FAIL_CALLOUT_REGISTER)) return STATUS_UNSUCCESSFUL;
  if (FindRegistered(&callout->calloutKey)) return STATUS_FWP_ALREADY_EXISTS;
  for (int i = 0; i < MAX_REGISTERED; ++i) {
    if (!g_registered[i].live) {
      g_registered[i].live = 1;
      g_registered[i].key = callout->calloutKey;
      g_registered[i].id = g_nextCalloutId++;
      g_registered[i].classify = callout->classifyFn;
      g_registered[i].device = deviceObject;
      *calloutId = g_registered[i].id;
      return STATUS_SUCCESS;
    }
  }
  return STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS FwpsCalloutUnregisterById(const UINT32 calloutId) {
  RequirePassive("FwpsCalloutUnregisterById");
  for (int i = 0; i < MAX_REGISTERED; ++i) {
    if (g_registered[i].live && g_registered[i].id == calloutId) {
      for (int j = 0; j < MAX_OBJECTS; ++j) {
        BfeObject* filter = &g_objects[j];
        if (!filter->live || filter->kind != KIND_FILTER ||
            !IsEqualGUID(&filter->callout, &g_registered[i].key)) {
          continue;
        }
        if (!(filter->flags & FWPM_FILTER_FLAG_PERMIT_IF_CALLOUT_UNREGISTERED)) {
          Violation("callout unregistered while a filter still names it: that filter is now "
                    "treated as FWP_ACTION_BLOCK (FwpsCalloutUnregisterById0), blocking every "
                    "bind at its layer until it is deleted");
        } else if (g_sessions[filter->session].open) {
          Violation("callout unregistered before the session that added its filter was closed; "
                    "close the engine first (the MIT inspect sample's order)");
        }
      }
      g_registered[i].live = 0;
      return STATUS_SUCCESS;
    }
  }
  return STATUS_FWP_CALLOUT_NOT_FOUND;
}

NTSTATUS FwpsRedirectHandleCreate(const GUID* providerGuid, UINT32 flags, HANDLE* redirectHandle) {
  (void)providerGuid, (void)flags;
  RequirePassive("FwpsRedirectHandleCreate");
  ++g_redirectHandles;
  *redirectHandle = (HANDLE)(intptr_t)(0x5000 + g_redirectHandles);
  return STATUS_SUCCESS;
}

VOID FwpsRedirectHandleDestroy(HANDLE redirectHandle) {
  (void)redirectHandle;
  if (g_redirectHandles == 0) {
    Violation("destroyed a redirect handle that does not exist");
    return;
  }
  --g_redirectHandles;
}

#define MODEL_CLASSIFY_HANDLE 0x77
static FWPS_BIND_REQUEST g_bindRequest;
static int g_bindApplied;

NTSTATUS FwpsAcquireClassifyHandle(void* classifyContext, UINT32 reserved, UINT64* classifyHandle) {
  (void)classifyContext, (void)reserved;
  if (g_irql > DISPATCH_LEVEL) Violation("FwpsAcquireClassifyHandle above DISPATCH_LEVEL");
  ++g_classifyHandles;
  *classifyHandle = MODEL_CLASSIFY_HANDLE;
  return STATUS_SUCCESS;
}

VOID FwpsReleaseClassifyHandle(UINT64 classifyHandle) {
  if (classifyHandle != MODEL_CLASSIFY_HANDLE || g_classifyHandles == 0) {
    Violation("released a classify handle that was not acquired");
    return;
  }
  --g_classifyHandles;
}

NTSTATUS FwpsAcquireWritableLayerDataPointer(UINT64 classifyHandle, UINT64 filterId, UINT32 flags,
                                             PVOID* writableLayerData,
                                             FWPS_CLASSIFY_OUT* classifyOut) {
  (void)filterId, (void)flags, (void)classifyOut;
  if (classifyHandle != MODEL_CLASSIFY_HANDLE || g_classifyHandles == 0) {
    Violation("writable layer data without a classify handle");
  }
  *writableLayerData = &g_bindRequest;
  return STATUS_SUCCESS;
}

VOID FwpsApplyModifiedLayerData(UINT64 classifyHandle, PVOID modifiedLayerData, UINT32 flags) {
  (void)classifyHandle, (void)flags;
  if (modifiedLayerData != &g_bindRequest) Violation("applied layer data that was not acquired");
  g_bindApplied = 1;
}

// ---- the system around the driver --------------------------------------------------------

// No lock held and back at PASSIVE_LEVEL after a driver routine returns.
static void CheckReturned(const char* routine) {
  if (g_irql != PASSIVE_LEVEL) Violation("%s returned at IRQL %d", routine, g_irql);
  if (g_state.lock != 0) Violation("%s returned holding the spin lock", routine);
}

static NTSTATUS Load(void) {
  memset(&g_driver, 0, sizeof(g_driver));
  UNICODE_STRING registryPath;
  RtlInitUnicodeString(&registryPath,
                       L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\URnetworkSplitTunnel");
  SetIrql(PASSIVE_LEVEL);
  NTSTATUS status = DriverEntry(&g_driver, &registryPath);
  CheckReturned("DriverEntry");
  return status;
}

// Everything the driver created is gone: what Driver Verifier and the filter
// engine would hold against it after an unload or a failed DriverEntry.
static void RequireNothingLeft(const char* after, int filterEngine) {
  if (filterEngine && LiveObjectCount(0) != 0) {
    Violation("%d WFP object(s) left in the filter engine after %s; they outlive the driver "
              "until the BFE restarts", LiveObjectCount(0), after);
  }
  for (int i = 0; i < MAX_SESSIONS; ++i) {
    if (g_sessions[i].open) Violation("engine handle left open after %s", after);
  }
  if (RegisteredCalloutCount() != 0) {
    Violation("%d callout(s) left registered after %s: the filter engine would call into an "
              "unloaded driver", RegisteredCalloutCount(), after);
  }
  if (g_allocationCount != 0) {
    Violation("%d pool allocation(s) left after %s; Driver Verifier's pool tracking stops an "
              "unload that leaks (bug check 0xC4, parameter 0x62)", g_allocationCount, after);
  }
  if (g_notifyRoutine) Violation("process notify routine left registered after %s", after);
  if (g_device) Violation("device object left after %s", after);
  if (g_symbolicLinks) Violation("symbolic link left after %s", after);
  if (g_redirectHandles) Violation("redirect handle left after %s", after);
  if (PageableTheDriverOwes()) {
    Violation("%d SeLocateProcessImageName buffer(s) left unfreed after %s", PageableTheDriverOwes(), after);
  }
}

static void Unload(int filterEngine) {
  if (!g_driver.DriverUnload) {
    Fail("the driver has no unload routine");
    return;
  }
  SetIrql(PASSIVE_LEVEL);
  g_driver.DriverUnload(&g_driver);
  CheckReturned("the unload routine");
  RequireNothingLeft("unload", filterEngine);
}

// Clears the model between scenarios, so one scenario's leftovers do not
// become the next one's findings.
static void ResetModel(void) {
  for (int i = 0; i < g_allocationCount; ++i) free(g_allocations[i].address);
  g_allocationCount = 0;
  memset(g_objects, 0, sizeof(g_objects));
  memset(g_sessions, 0, sizeof(g_sessions));
  memset(g_registered, 0, sizeof(g_registered));
  free(g_device);
  g_device = NULL;
  g_symbolicLinks = 0;
  g_redirectHandles = 0;
  g_classifyHandles = 0;
  g_notifyRoutine = NULL;
  g_failPoint = FAIL_NONE;
  g_failAllocationIn = -1;
  g_failEngineClose = 0;
  g_afterExclusiveRelease = NULL;
  SetIrql(PASSIVE_LEVEL);
  for (int i = 0; i < MAX_PAGEABLE; ++i) {
    if (g_pageable[i]) PageableFree(g_pageable[i]);
  }
  g_deviceSddl[0] = 0;
}

typedef enum { CALLER_SYSTEM, CALLER_ADMIN, CALLER_USER } Caller;

#define ACCESS_READ 1u
#define ACCESS_WRITE 2u
#define ACCESS_EXECUTE 4u
#define ACCESS_ALL 8u

// Whether the caller's token holds the SDDL SID: SYSTEM is in Administrators,
// an elevated administrator is, a standard user is in neither.
static int CallerHas(Caller caller, const char* sid) {
  static const char* const kSystem[] = {"SY", "BA", "WD", "AU", NULL};
  static const char* const kAdmin[] = {"BA", "WD", "AU", "BU", "IU", NULL};
  static const char* const kUser[] = {"WD", "AU", "BU", "IU", NULL};
  const char* const* sids = caller == CALLER_SYSTEM ? kSystem : caller == CALLER_ADMIN ? kAdmin : kUser;
  for (int i = 0; sids[i]; ++i) {
    if (strcmp(sids[i], sid) == 0) return 1;
  }
  return 0;
}

// The generic access the device's DACL gives the caller: the union of its
// allow entries, "(A;;rights;;;SID)", for the SIDs the caller holds.
static unsigned GrantedAccess(Caller caller) {
  unsigned granted = 0;
  for (const char* ace = strstr(g_deviceSddl, "(A;;"); ace; ace = strstr(ace + 1, "(A;;")) {
    const char* rights = ace + 4;
    const char* sidStart = strstr(rights, ";;;");
    const char* end = sidStart ? strchr(sidStart, ')') : NULL;
    if (!sidStart || !end) break;
    char sid[8];
    size_t sidLength = (size_t)(end - (sidStart + 3));
    if (sidLength >= sizeof(sid)) continue;
    memcpy(sid, sidStart + 3, sidLength);
    sid[sidLength] = 0;
    if (!CallerHas(caller, sid)) continue;
    for (const char* code = rights; code + 1 < sidStart; code += 2) {
      if (code[0] == 'G' && code[1] == 'A') granted |= ACCESS_ALL;
      if (code[0] == 'G' && code[1] == 'R') granted |= ACCESS_READ;
      if (code[0] == 'G' && code[1] == 'W') granted |= ACCESS_WRITE;
      if (code[0] == 'G' && code[1] == 'X') granted |= ACCESS_EXECUTE;
    }
  }
  return granted;
}

static NTSTATUS SendIrp(UCHAR major, ULONG code, const void* input, ULONG inputLength,
                        uintptr_t processId);

// An open of the device as the service makes it (GENERIC_READ |
// GENERIC_WRITE), checked by the I/O manager against the device's security
// before the driver sees it.
static NTSTATUS OpenAs(Caller caller, uintptr_t processId) {
  unsigned granted = GrantedAccess(caller);
  if (!(granted & ACCESS_ALL) && (granted & (ACCESS_READ | ACCESS_WRITE)) != (ACCESS_READ | ACCESS_WRITE)) {
    return STATUS_ACCESS_DENIED;
  }
  return SendIrp(IRP_MJ_CREATE, 0, NULL, 0, processId);
}

// METHOD_BUFFERED: the input is copied into a system buffer. The dispatch
// routine must complete the IRP once and return the status it completed it
// with (I/O Verification).
static NTSTATUS SendIrp(UCHAR major, ULONG code, const void* input, ULONG inputLength,
                        uintptr_t processId) {
  if (!g_driver.MajorFunction[major]) {
    Fail("no dispatch routine for IRP major function 0x%x", major);
    return STATUS_INVALID_DEVICE_REQUEST;
  }
  void* systemBuffer = NULL;
  if (inputLength) {
    systemBuffer = malloc(inputLength);
    memcpy(systemBuffer, input, inputLength);
  }
  IO_STACK_LOCATION stack;
  memset(&stack, 0, sizeof(stack));
  stack.MajorFunction = major;
  stack.Parameters.DeviceIoControl.IoControlCode = code;
  stack.Parameters.DeviceIoControl.InputBufferLength = inputLength;
  IRP irp;
  memset(&irp, 0, sizeof(irp));
  irp.AssociatedIrp.SystemBuffer = systemBuffer;
  irp.ModelCurrentStackLocation = &stack;
  g_currentProcessId = (HANDLE)processId;
  SetIrql(PASSIVE_LEVEL);
  NTSTATUS status = g_driver.MajorFunction[major](g_device, &irp);
  CheckReturned("a dispatch routine");
  if (irp.ModelCompletions != 1) Violation("IRP completed %d times", irp.ModelCompletions);
  if (status != irp.IoStatus.Status) {
    Violation("dispatch routine returned 0x%08x but completed the IRP with 0x%08x",
              (unsigned)status, (unsigned)irp.IoStatus.Status);
  }
  free(systemBuffer);
  return status;
}

static NTSTATUS Ioctl(ULONG code, const void* input, ULONG inputLength, uintptr_t processId) {
  return SendIrp(IRP_MJ_DEVICE_CONTROL, code, input, inputLength, processId);
}

static void Uint32Ioctl(ULONG code, UINT32 value, uintptr_t processId) {
  NTSTATUS status = Ioctl(code, &value, sizeof(value), processId);
  CHECK(status == STATUS_SUCCESS, "IOCTL 0x%08x(%u) returned 0x%08x", (unsigned)code,
        (unsigned)value, (unsigned)status);
}

// Packs paths as the service does: UINT32 count, then {UINT16 chars; WCHAR[]}.
static size_t PackPaths(unsigned char* out, UINT32 count, const char* const* paths, int pathCount) {
  size_t offset = 0;
  memcpy(out, &count, sizeof(count));
  offset += sizeof(count);
  for (int i = 0; i < pathCount; ++i) {
    UINT16 chars = (UINT16)strlen(paths[i]);
    memcpy(out + offset, &chars, sizeof(chars));
    offset += sizeof(chars);
    for (UINT16 c = 0; c < chars; ++c) {
      WCHAR wide = (WCHAR)(unsigned char)paths[i][c];
      memcpy(out + offset, &wide, sizeof(wide));
      offset += sizeof(wide);
    }
  }
  return offset;
}

static NTSTATUS SetPaths(const char* const* paths, int count, uintptr_t processId) {
  unsigned char buffer[4096];
  size_t length = PackPaths(buffer, (UINT32)count, paths, count);
  return Ioctl(IOCTL_URST_SET_EXCLUDED_PATHS, buffer, (ULONG)length, processId);
}

static void SetPhysical(UINT8 last, uintptr_t processId) {
  // RFC 5737 and RFC 3849 documentation addresses.
  URST_PHYSICAL_ADDRS physical;
  memset(&physical, 0, sizeof(physical));
  physical.InterfaceIndex4 = 7;
  physical.InterfaceIndex6 = 8;
  const UINT8 address4[4] = {192, 0, 2, last};
  const UINT8 address6[16] = {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, last};
  memcpy(physical.Address4, address4, sizeof(address4));
  memcpy(physical.Address6, address6, sizeof(address6));
  NTSTATUS status = Ioctl(IOCTL_URST_SET_PHYSICAL_ADDRS, &physical, sizeof(physical), processId);
  CHECK(status == STATUS_SUCCESS, "SET_PHYSICAL_ADDRS returned 0x%08x", (unsigned)status);
}

typedef struct {
  FWP_ACTION_TYPE action;
  int rewritten;
  UINT8 address[16];
} Bind;

// A bind by processId, whose image has the app id appId, classified by every
// filter at the bind-redirect layer as the filter engine would: a registered
// callout classifies it (at irql); a filter whose callout is gone permits it
// only with FWPM_FILTER_FLAG_PERMIT_IF_CALLOUT_UNREGISTERED, else blocks it.
static Bind BindFrom(int v6, uintptr_t processId, const char* appId, KIRQL irql) {
  Bind result;
  memset(&result, 0, sizeof(result));
  result.action = FWP_ACTION_PERMIT;

  // The app id as WFP passes it: UTF-16 with its terminator.
  WCHAR text[512];
  size_t length = strlen(appId);
  for (size_t i = 0; i < length; ++i) text[i] = (WCHAR)(unsigned char)appId[i];
  text[length] = 0;
  FWP_BYTE_BLOB blob;
  blob.size = (UINT32)((length + 1) * sizeof(WCHAR));
  blob.data = (UINT8*)text;
  FWPS_INCOMING_VALUE values[FWPS_FIELD_ALE_BIND_REDIRECT_MODEL_MAX];
  memset(values, 0, sizeof(values));
  UINT32 field = v6 ? FWPS_FIELD_ALE_BIND_REDIRECT_V6_ALE_APP_ID : FWPS_FIELD_ALE_BIND_REDIRECT_V4_ALE_APP_ID;
  values[field].value.type = FWP_BYTE_BLOB_TYPE;
  values[field].value.byteBlob = &blob;
  FWPS_INCOMING_VALUES incoming;
  incoming.layerId = (UINT16)(v6 ? FWPS_LAYER_ALE_BIND_REDIRECT_V6 : FWPS_LAYER_ALE_BIND_REDIRECT_V4);
  incoming.valueCount = FWPS_FIELD_ALE_BIND_REDIRECT_MODEL_MAX;
  incoming.incomingValue = values;
  FWPS_INCOMING_METADATA_VALUES metadata;
  metadata.currentMetadataValues = FWPS_METADATA_FIELD_PROCESS_ID;
  metadata.processId = (UINT64)processId;

  const GUID* layer = v6 ? &FWPM_LAYER_ALE_BIND_REDIRECT_V6 : &FWPM_LAYER_ALE_BIND_REDIRECT_V4;
  for (int i = 0; i < MAX_OBJECTS; ++i) {
    BfeObject* filter = &g_objects[i];
    if (!filter->live || filter->kind != KIND_FILTER || !IsEqualGUID(&filter->layer, layer)) continue;
    RegisteredCallout* callout = FindRegistered(&filter->callout);
    if (!callout) {
      result.action = (filter->flags & FWPM_FILTER_FLAG_PERMIT_IF_CALLOUT_UNREGISTERED)
                          ? FWP_ACTION_PERMIT
                          : FWP_ACTION_BLOCK;
      return result;
    }
    memset(&g_bindRequest, 0, sizeof(g_bindRequest));
    g_bindRequest.localAddressAndPort.ss_family = (USHORT)(v6 ? AF_INET6 : AF_INET);
    g_bindApplied = 0;
    FWPS_CLASSIFY_OUT out;
    memset(&out, 0, sizeof(out));
    out.actionType = FWP_ACTION_CONTINUE;
    out.rights = FWPS_RIGHT_ACTION_WRITE;
    FWPS_FILTER classifyFilter;
    classifyFilter.filterId = (UINT64)(i + 1);
    classifyFilter.flags = 0;
    int context = 0;
    SetIrql(irql);
    callout->classify(&incoming, &metadata, NULL, &context, &classifyFilter, 0, &out);
    if (g_irql != irql) Violation("classify returned at IRQL %d after entering at %d", g_irql, irql);
    SetIrql(PASSIVE_LEVEL);
    if (g_state.lock != 0) Violation("classify returned holding the spin lock");
    if (g_classifyHandles != 0) Violation("classify returned holding a classify handle");
    if (g_bindApplied) {
      result.rewritten = 1;
      if (v6) {
        memcpy(result.address, ((SOCKADDR_IN6*)&g_bindRequest.localAddressAndPort)->sin6_addr.Byte, 16);
      } else {
        memcpy(result.address, ((SOCKADDR_IN*)&g_bindRequest.localAddressAndPort)->sin_addr.s_b, 4);
      }
    }
    if (out.actionType == FWP_ACTION_PERMIT || out.actionType == FWP_ACTION_BLOCK) {
      result.action = out.actionType;
      return result;
    }
  }
  return result;
}

// A process created by creatorId with parent parentId: image is the path its
// image was opened by, as PS_CREATE_NOTIFY_INFO gives it (\??\C:\...), and
// devicePath the one SeLocateProcessImageName gives. Everything handed to the
// notify routine is pageable.
static void ProcessCreated(uintptr_t processId, uintptr_t parentId, uintptr_t creatorId,
                           const char* image, const char* devicePath) {
  if (!g_notifyRoutine) return;
  struct _EPROCESS process = {devicePath};
  size_t length = strlen(image);
  size_t bytes = sizeof(PS_CREATE_NOTIFY_INFO) + sizeof(UNICODE_STRING) + (length + 1) * sizeof(WCHAR);
  unsigned char* page = PageableAlloc(bytes, 0);
  PS_CREATE_NOTIFY_INFO* info = (PS_CREATE_NOTIFY_INFO*)page;
  UNICODE_STRING* name = (UNICODE_STRING*)(page + sizeof(PS_CREATE_NOTIFY_INFO));
  WCHAR* text = (WCHAR*)(page + sizeof(PS_CREATE_NOTIFY_INFO) + sizeof(UNICODE_STRING));
  for (size_t i = 0; i < length; ++i) text[i] = (WCHAR)(unsigned char)image[i];
  text[length] = 0;
  name->Buffer = text;
  name->Length = (USHORT)(length * sizeof(WCHAR));
  name->MaximumLength = (USHORT)((length + 1) * sizeof(WCHAR));
  info->Size = sizeof(PS_CREATE_NOTIFY_INFO);
  info->ParentProcessId = (HANDLE)parentId;
  info->CreatingThreadId.UniqueProcess = (HANDLE)creatorId;
  info->ImageFileName = name;
  SetIrql(PASSIVE_LEVEL);
  g_notifyRoutine(&process, (HANDLE)processId, info);
  CheckReturned("the process notify routine");
  PageableFree(page);
}

static void ProcessExited(uintptr_t processId) {
  if (!g_notifyRoutine) return;
  SetIrql(PASSIVE_LEVEL);
  g_notifyRoutine(NULL, (HANDLE)processId, NULL);
  CheckReturned("the process notify routine");
}

// ---- scenarios ------------------------------------------------------------------------

#define SERVICE 100
#define EXCLUDED_PROCESS 200
#define OTHER_PROCESS 300

static const char kExcluded[] = "\\device\\harddiskvolume3\\program files\\example\\excluded.exe";
static const char kExcludedUpper[] = "\\Device\\HarddiskVolume3\\Program Files\\Example\\Excluded.exe";
static const char kOther[] = "\\device\\harddiskvolume3\\program files\\example\\other.exe";
// The same images as PS_CREATE_NOTIFY_INFO and SeLocateProcessImageName name them.
static const char kExcludedOpened[] = "\\??\\C:\\Program Files\\Example\\Excluded.exe";
static const char kExcludedDevice[] = "\\Device\\HarddiskVolume3\\Program Files\\Example\\Excluded.exe";
static const char kOtherOpened[] = "\\??\\C:\\Program Files\\Example\\Other.exe";
static const char kOtherDevice[] = "\\Device\\HarddiskVolume3\\Program Files\\Example\\Other.exe";
// An image under a non-ASCII path (Latin-1 escapes, widened to UTF-16).
static const char kLatinAppId[] = "\\device\\harddiskvolume3\\users\\\xf6laf\\app.exe";
static const char kLatinOpened[] = "\\??\\C:\\Users\\\xd6laf\\App.exe";
static const char kLatinDevice[] = "\\Device\\HarddiskVolume3\\Users\\\xd6laf\\App.exe";
static const char kCmd[] = "\\device\\harddiskvolume3\\windows\\system32\\cmd.exe";
static const char kCmdOpened[] = "\\??\\C:\\Windows\\System32\\cmd.exe";
static const char kCmdDevice[] = "\\Device\\HarddiskVolume3\\Windows\\System32\\cmd.exe";

static int Redirected(Bind bind, int v6, UINT8 last) {
  if (bind.action != FWP_ACTION_PERMIT || !bind.rewritten) return 0;
  if (v6) return bind.address[0] == 0x20 && bind.address[3] == 0xb8 && bind.address[15] == last;
  return bind.address[0] == 192 && bind.address[2] == 2 && bind.address[3] == last;
}

static int Untouched(Bind bind) { return bind.action == FWP_ACTION_PERMIT && !bind.rewritten; }

static int LoadOrFail(void) {
  NTSTATUS status = Load();
  if (NT_SUCCESS(status)) return 1;
  Fail("DriverEntry failed: 0x%08x%s", (unsigned)status,
       status == STATUS_ACCESS_DENIED
           ? " (PsSetCreateProcessNotifyRoutineEx returns STATUS_ACCESS_DENIED unless the image "
             "is linked with /INTEGRITYCHECK)"
           : "");
  RequireNothingLeft("a failed DriverEntry", 1);
  return 0;
}

// A load registers everything, a disarmed driver passes binds through, and an
// unload leaves nothing behind: no WFP object, and no bind blocked after it.
static void LoadAndUnload(void) {
  if (!LoadOrFail()) return;
  CHECK(LiveObjectCount(KIND_SUBLAYER) == 1, "%d sublayers after load, want 1", LiveObjectCount(KIND_SUBLAYER));
  CHECK(LiveObjectCount(KIND_CALLOUT) == 2, "%d callout objects after load, want 2", LiveObjectCount(KIND_CALLOUT));
  CHECK(LiveObjectCount(KIND_FILTER) == 2, "%d filters after load, want 2", LiveObjectCount(KIND_FILTER));
  CHECK(RegisteredCalloutCount() == 2, "%d registered callouts after load, want 2", RegisteredCalloutCount());
  CHECK(Untouched(BindFrom(0, OTHER_PROCESS, kOther, DISPATCH_LEVEL)), "a disarmed driver rewrote a bind");
  Unload(1);
  CHECK(BindFrom(0, OTHER_PROCESS, kOther, PASSIVE_LEVEL).action == FWP_ACTION_PERMIT,
        "an IPv4 bind was blocked after unload");
  CHECK(BindFrom(1, OTHER_PROCESS, kOther, PASSIVE_LEVEL).action == FWP_ACTION_PERMIT,
        "an IPv6 bind was blocked after unload");
}

// What the service does per connect and disconnect, three times over, with the
// classify at DISPATCH_LEVEL: exclude an app, follow a network change, switch
// to allowlist mode, track a child process, disable, clear, and the service's
// handle closing while armed.
static void ConnectAndDisconnect(void) {
  for (int cycle = 0; cycle < 3; ++cycle) {
    if (!LoadOrFail()) return;
    CHECK(OpenAs(CALLER_SYSTEM, SERVICE) == STATUS_SUCCESS, "the service could not open the device");
    Uint32Ioctl(IOCTL_URST_SET_MODE, 0, SERVICE);
    const char* excluded[] = {kExcludedUpper};
    CHECK(SetPaths(excluded, 1, SERVICE) == STATUS_SUCCESS, "SET_EXCLUDED_PATHS failed");
    SetPhysical(10, SERVICE);
    Uint32Ioctl(IOCTL_URST_SET_ENABLED, 1, SERVICE);

    CHECK(Redirected(BindFrom(0, EXCLUDED_PROCESS, kExcluded, DISPATCH_LEVEL), 0, 10),
          "an excluded app's IPv4 bind was not rebound to the physical address");
    CHECK(Redirected(BindFrom(1, EXCLUDED_PROCESS, kExcluded, DISPATCH_LEVEL), 1, 10),
          "an excluded app's IPv6 bind was not rebound to the physical address");
    CHECK(Redirected(BindFrom(0, EXCLUDED_PROCESS, kExcluded, PASSIVE_LEVEL), 0, 10),
          "an excluded app's bind classified at PASSIVE_LEVEL was not rebound");
    CHECK(Untouched(BindFrom(0, OTHER_PROCESS, kOther, DISPATCH_LEVEL)),
          "a bind by an app that is not excluded was rewritten");
    CHECK(Untouched(BindFrom(0, SERVICE, kExcluded, DISPATCH_LEVEL)),
          "the controlling service's bind was rewritten");

    // A child of an excluded app is excluded until it exits.
    ProcessCreated(400, 1, 1, kExcludedOpened, kExcludedDevice);
    ProcessCreated(401, 400, 400, kOtherOpened, kOtherDevice);
    CHECK(Redirected(BindFrom(0, 401, kOther, DISPATCH_LEVEL), 0, 10),
          "a child of an excluded app was not rebound");
    ProcessExited(401);
    ProcessExited(400);
    CHECK(Untouched(BindFrom(0, 401, kOther, DISPATCH_LEVEL)), "an exited child stayed excluded");

    // A network change: the service supplies the new physical address.
    SetPhysical(20, SERVICE);
    CHECK(Redirected(BindFrom(0, EXCLUDED_PROCESS, kExcluded, DISPATCH_LEVEL), 0, 20),
          "a bind after a network change did not use the new physical address");

    // Allowlist: everything but the set is rebound; the service never is.
    Uint32Ioctl(IOCTL_URST_SET_MODE, 1, SERVICE);
    CHECK(Redirected(BindFrom(0, OTHER_PROCESS, kOther, DISPATCH_LEVEL), 0, 20),
          "allowlist mode did not rebind an app outside the set");
    CHECK(Untouched(BindFrom(0, EXCLUDED_PROCESS, kExcluded, DISPATCH_LEVEL)),
          "allowlist mode rebound an app in the set");
    CHECK(Untouched(BindFrom(0, SERVICE, kOther, DISPATCH_LEVEL)), "allowlist mode rebound the service");

    Uint32Ioctl(IOCTL_URST_SET_ENABLED, 0, SERVICE);
    CHECK(Untouched(BindFrom(0, OTHER_PROCESS, kOther, DISPATCH_LEVEL)), "a disabled driver rewrote a bind");
    CHECK(Ioctl(IOCTL_URST_CLEAR, NULL, 0, SERVICE) == STATUS_SUCCESS, "CLEAR failed");

    // Armed again, then the service's handle closes (however the service
    // ended): the driver disarms.
    CHECK(SetPaths(excluded, 1, SERVICE) == STATUS_SUCCESS, "SET_EXCLUDED_PATHS failed");
    Uint32Ioctl(IOCTL_URST_SET_MODE, 1, SERVICE);
    Uint32Ioctl(IOCTL_URST_SET_ENABLED, 1, SERVICE);
    CHECK(Redirected(BindFrom(0, OTHER_PROCESS, kOther, DISPATCH_LEVEL), 0, 20), "re-armed allowlist did not rebind");
    CHECK(SendIrp(IRP_MJ_CLOSE, 0, NULL, 0, SERVICE) == STATUS_SUCCESS, "close failed");
    CHECK(Untouched(BindFrom(0, OTHER_PROCESS, kOther, DISPATCH_LEVEL)),
          "the driver stayed armed after the service's handle closed");

    Unload(1);
    CHECK(BindFrom(0, OTHER_PROCESS, kOther, PASSIVE_LEVEL).action == FWP_ACTION_PERMIT,
          "a bind was blocked after disconnect %d", cycle + 1);
    ResetModel();
  }
}

// Malformed IOCTL input is refused or trimmed without a zero-byte, oversized
// or leaked allocation.
static void MalformedInput(void) {
  if (!LoadOrFail()) return;
  CHECK(OpenAs(CALLER_SYSTEM, SERVICE) == STATUS_SUCCESS, "the service could not open the device");

  unsigned char buffer[200000];
  UINT32 count = 0;
  CHECK(Ioctl(IOCTL_URST_SET_EXCLUDED_PATHS, NULL, 0, SERVICE) == STATUS_BUFFER_TOO_SMALL,
        "an empty SET_EXCLUDED_PATHS was not refused");
  CHECK(Ioctl(IOCTL_URST_SET_EXCLUDED_PATHS, &count, 2, SERVICE) == STATUS_BUFFER_TOO_SMALL,
        "a SET_EXCLUDED_PATHS shorter than its header was not refused");
  CHECK(Ioctl(IOCTL_URST_SET_EXCLUDED_PATHS, &count, sizeof(count), SERVICE) == STATUS_SUCCESS,
        "an empty path set was refused");

  // An empty path (the service sends one for a path it cannot resolve).
  const char* emptyAndOne[] = {"", kExcluded};
  CHECK(SetPaths(emptyAndOne, 2, SERVICE) == STATUS_SUCCESS, "a set with an empty path was refused");
  CHECK(g_state.pathCount == 1, "%u paths stored from an empty and a real path, want 1", (unsigned)g_state.pathCount);
  const char* onlyEmpty[] = {""};
  CHECK(SetPaths(onlyEmpty, 1, SERVICE) == STATUS_SUCCESS, "a set of one empty path was refused");
  CHECK(g_state.pathCount == 0 && g_state.paths == NULL, "an empty path was stored");

  // A count the payload cannot hold is refused before any allocation.
  int allocationsBefore = g_allocationCount;
  count = 0xFFFFFFFFu;
  CHECK(Ioctl(IOCTL_URST_SET_EXCLUDED_PATHS, &count, sizeof(count), SERVICE) == STATUS_INVALID_PARAMETER,
        "a path count larger than the payload was not refused");
  CHECK(g_allocationCount == allocationsBefore, "a refused path count allocated pool");

  // More entries counted than sent: the ones present are kept.
  const char* one[] = {kExcluded};
  size_t length = PackPaths(buffer, 3, one, 1);
  memset(buffer + length, 0, 4);  // room for two more lengths, both zero
  CHECK(Ioctl(IOCTL_URST_SET_EXCLUDED_PATHS, buffer, (ULONG)length + 4, SERVICE) == STATUS_SUCCESS,
        "a short path set was refused");
  CHECK(g_state.pathCount == 1, "%u paths stored from a short set, want 1", (unsigned)g_state.pathCount);

  // An entry longer than its payload is cut off.
  UINT32 single = 1;
  UINT16 claimed = 40000;
  memcpy(buffer, &single, 4);
  memcpy(buffer + 4, &claimed, 2);
  memset(buffer + 6, 'a', 100);
  CHECK(Ioctl(IOCTL_URST_SET_EXCLUDED_PATHS, buffer, 106, SERVICE) == STATUS_SUCCESS,
        "a truncated entry was refused");
  CHECK(g_state.pathCount == 0, "a truncated entry was stored");

  // The longest path a UNICODE_STRING holds is kept; one longer is skipped,
  // not truncated into a different path.
  UINT16 lengths[2] = {32767, 32768};
  for (int i = 0; i < 2; ++i) {
    memcpy(buffer, &single, 4);
    memcpy(buffer + 4, &lengths[i], 2);
    for (UINT32 c = 0; c < lengths[i]; ++c) {
      WCHAR wide = (WCHAR)'a';
      memcpy(buffer + 6 + c * sizeof(WCHAR), &wide, sizeof(wide));
    }
    ULONG total = (ULONG)(6 + lengths[i] * sizeof(WCHAR));
    CHECK(Ioctl(IOCTL_URST_SET_EXCLUDED_PATHS, buffer, total, SERVICE) == STATUS_SUCCESS,
          "a %u-character path was refused", (unsigned)lengths[i]);
    CHECK(g_state.pathCount == (i == 0 ? 1u : 0u), "%u paths stored from a %u-character path",
          (unsigned)g_state.pathCount, (unsigned)lengths[i]);
  }

  UINT8 small[3] = {0};
  CHECK(Ioctl(IOCTL_URST_SET_ENABLED, small, 3, SERVICE) == STATUS_BUFFER_TOO_SMALL, "a short SET_ENABLED was accepted");
  CHECK(Ioctl(IOCTL_URST_SET_MODE, NULL, 0, SERVICE) == STATUS_BUFFER_TOO_SMALL, "an empty SET_MODE was accepted");
  CHECK(Ioctl(IOCTL_URST_SET_PHYSICAL_ADDRS, buffer, sizeof(URST_PHYSICAL_ADDRS) - 1, SERVICE) == STATUS_BUFFER_TOO_SMALL,
        "a short SET_PHYSICAL_ADDRS was accepted");
  CHECK(Ioctl(CTL_CODE(URST_DEVICE_TYPE, 0x8ff, METHOD_BUFFERED, FILE_WRITE_ACCESS), NULL, 0, SERVICE) ==
            STATUS_INVALID_DEVICE_REQUEST,
        "an unknown IOCTL was accepted");
  CHECK(SendIrp(IRP_MJ_CLOSE, 0, NULL, 0, SERVICE) == STATUS_SUCCESS, "close failed");
  Unload(1);
}

// A failure at any step of DriverEntry fails the load and leaves nothing
// behind, and the next load still works.
static void FailedLoads(void) {
  static const struct {
    FailPoint point;
    int occurrence;
    const char* name;
  } kPoints[] = {
      {FAIL_CREATE_DEVICE, 0, "IoCreateDevice"},
      {FAIL_SYMBOLIC_LINK, 0, "IoCreateSymbolicLink"},
      {FAIL_NOTIFY_ROUTINE, 0, "PsSetCreateProcessNotifyRoutineEx"},
      {FAIL_ENGINE_OPEN, 0, "FwpmEngineOpen"},
      {FAIL_SUBLAYER_ADD, 0, "FwpmSubLayerAdd"},
      {FAIL_CALLOUT_REGISTER, 0, "FwpsCalloutRegister (IPv4)"},
      {FAIL_CALLOUT_REGISTER, 1, "FwpsCalloutRegister (IPv6)"},
      {FAIL_CALLOUT_ADD, 0, "FwpmCalloutAdd (IPv4)"},
      {FAIL_FILTER_ADD, 0, "FwpmFilterAdd (IPv4)"},
      {FAIL_CALLOUT_ADD, 1, "FwpmCalloutAdd (IPv6)"},
      {FAIL_FILTER_ADD, 1, "FwpmFilterAdd (IPv6)"},
  };
  for (size_t i = 0; i < sizeof(kPoints) / sizeof(kPoints[0]); ++i) {
    g_failPoint = kPoints[i].point;
    g_failOccurrence = kPoints[i].occurrence;
    NTSTATUS status = Load();
    if (NT_SUCCESS(status)) {
      Fail("DriverEntry succeeded although %s failed", kPoints[i].name);
      Unload(1);
    } else {
      RequireNothingLeft(kPoints[i].name, 1);
    }
    ResetModel();
    if (LoadOrFail()) Unload(1);
    ResetModel();
  }
}

// Allocation failures anywhere leave a consistent driver and no leak.
static void FailedAllocations(void) {
  for (long failAt = 0; failAt < 4; ++failAt) {
    if (!LoadOrFail()) return;
    CHECK(OpenAs(CALLER_SYSTEM, SERVICE) == STATUS_SUCCESS, "the service could not open the device");
    const char* three[] = {kExcluded, kOther, kExcludedUpper};
    g_failAllocationIn = failAt;
    NTSTATUS status = SetPaths(three, 3, SERVICE);
    CHECK(status == STATUS_SUCCESS || status == STATUS_INSUFFICIENT_RESOURCES,
          "SET_EXCLUDED_PATHS returned 0x%08x under allocation failure", (unsigned)status);
    g_failAllocationIn = -1;
    CHECK(SetPaths(three, 3, SERVICE) == STATUS_SUCCESS, "SET_EXCLUDED_PATHS failed");
    g_failAllocationIn = failAt;
    ProcessCreated(500, 1, 1, kExcludedOpened, kExcludedDevice);
    ProcessCreated(501, 500, 500, kOtherOpened, kOtherDevice);
    g_failAllocationIn = -1;
    ProcessExited(501);
    ProcessExited(500);
    CHECK(SendIrp(IRP_MJ_CLOSE, 0, NULL, 0, SERVICE) == STATUS_SUCCESS, "close failed");
    Unload(1);
    ResetModel();
  }
}

static void SecondCaller(void) {
  const char* second[] = {kOther};
  CHECK(SetPaths(second, 1, OTHER_PROCESS) == STATUS_SUCCESS, "the second SET_EXCLUDED_PATHS failed");
}

// Two SET_EXCLUDED_PATHS at once - the second arriving between the first's
// critical sections - leave one set installed and none leaked.
static void RacingPathSets(void) {
  if (!LoadOrFail()) return;
  CHECK(OpenAs(CALLER_SYSTEM, SERVICE) == STATUS_SUCCESS, "the service could not open the device");
  const char* first[] = {kExcluded};
  g_afterExclusiveRelease = SecondCaller;
  CHECK(SetPaths(first, 1, SERVICE) == STATUS_SUCCESS, "the first SET_EXCLUDED_PATHS failed");
  g_afterExclusiveRelease = NULL;
  CHECK(g_state.pathCount == 1, "%u paths installed after two racing sets, want 1", (unsigned)g_state.pathCount);
  CHECK(SendIrp(IRP_MJ_CLOSE, 0, NULL, 0, SERVICE) == STATUS_SUCCESS, "close failed");
  Unload(1);
}

// If the session's cleanup ever fails at unload, the filters left behind
// still permit binds: the driver fails open even then.
static void FailedSessionCleanup(void) {
  if (!LoadOrFail()) return;
  g_failEngineClose = 1;
  SetIrql(PASSIVE_LEVEL);
  g_driver.DriverUnload(&g_driver);
  CheckReturned("the unload routine");
  RequireNothingLeft("an unload whose session cleanup failed", 0);
  CHECK(BindFrom(0, OTHER_PROCESS, kOther, PASSIVE_LEVEL).action == FWP_ACTION_PERMIT,
        "an IPv4 bind was blocked by a filter left behind");
  CHECK(BindFrom(1, OTHER_PROCESS, kOther, PASSIVE_LEVEL).action == FWP_ACTION_PERMIT,
        "an IPv6 bind was blocked by a filter left behind");
}

// Only SYSTEM (the service) and Administrators can open the device, as
// Ioctl.h assumes: a standard user's open is refused before the driver sees it.
static void DeviceAccess(void) {
  if (!LoadOrFail()) return;
  NTSTATUS status = OpenAs(CALLER_USER, OTHER_PROCESS);
  CHECK(status == STATUS_ACCESS_DENIED,
        "a standard user opened the split-tunnel device, so any user could arm the driver (0x%08x)",
        (unsigned)status);
  if (NT_SUCCESS(status)) SendIrp(IRP_MJ_CLOSE, 0, NULL, 0, OTHER_PROCESS);
  CHECK(OpenAs(CALLER_ADMIN, 500) == STATUS_SUCCESS, "an administrator could not open the device");
  CHECK(SendIrp(IRP_MJ_CLOSE, 0, NULL, 0, 500) == STATUS_SUCCESS, "close failed");
  CHECK(OpenAs(CALLER_SYSTEM, SERVICE) == STATUS_SUCCESS, "SYSTEM, the service, could not open the device");
  CHECK(SendIrp(IRP_MJ_CLOSE, 0, NULL, 0, SERVICE) == STATUS_SUCCESS, "close failed");
  Unload(1);
}

// Paths match in one form, the app id. An excluded app launched as
// \??\C:\... is matched by its image's device path, lowercased, so its children
// are excluded too, under an ASCII path or not, until they exit; and an entry
// the service sends in another case matches the app id of a bind.
static void ChildrenOfExcludedApps(void) {
  if (!LoadOrFail()) return;
  CHECK(OpenAs(CALLER_SYSTEM, SERVICE) == STATUS_SUCCESS, "the service could not open the device");
  const char* excluded[] = {kExcluded, kLatinAppId};
  CHECK(SetPaths(excluded, 2, SERVICE) == STATUS_SUCCESS, "SET_EXCLUDED_PATHS failed");
  SetPhysical(10, SERVICE);
  Uint32Ioctl(IOCTL_URST_SET_ENABLED, 1, SERVICE);

  ProcessCreated(700, 1, 1, kExcludedOpened, kExcludedDevice);
  ProcessCreated(701, 700, 700, kCmdOpened, kCmdDevice);
  CHECK(Redirected(BindFrom(0, 701, kCmd, DISPATCH_LEVEL), 0, 10), "a child of an excluded app was not rebound");
  ProcessCreated(710, 1, 1, kLatinOpened, kLatinDevice);
  ProcessCreated(711, 710, 710, kCmdOpened, kCmdDevice);
  CHECK(Redirected(BindFrom(0, 711, kCmd, DISPATCH_LEVEL), 0, 10),
        "a child of an excluded app under a non-ASCII path was not rebound");
  ProcessExited(701);
  ProcessExited(711);
  ProcessExited(700);
  ProcessExited(710);
  CHECK(Untouched(BindFrom(0, 701, kCmd, DISPATCH_LEVEL)), "an exited child stayed excluded");

  // An entry in another case: stored in the app id form, it matches a bind's.
  const char* otherCase[] = {kLatinDevice};
  CHECK(SetPaths(otherCase, 1, SERVICE) == STATUS_SUCCESS, "SET_EXCLUDED_PATHS failed");
  Uint32Ioctl(IOCTL_URST_SET_ENABLED, 1, SERVICE);
  CHECK(Redirected(BindFrom(0, 720, kLatinAppId, DISPATCH_LEVEL), 0, 10),
        "an entry sent in another case did not match the app's app id");
  CHECK(SendIrp(IRP_MJ_CLOSE, 0, NULL, 0, SERVICE) == STATUS_SUCCESS, "close failed");
  Unload(1);
}

static void Run(const char* name, void (*scenario)(void)) {
  int before = g_failures + g_violations;
  g_scenario = name;
  scenario();
  ResetModel();
  if (g_failures + g_violations == before) printf("ok %s\n", name);
}

int main(void) {
  setvbuf(stdout, NULL, _IONBF, 0);
  struct sigaction fault;
  memset(&fault, 0, sizeof(fault));
  fault.sa_handler = OnFault;
  sigaction(SIGSEGV, &fault, NULL);
  sigaction(SIGBUS, &fault, NULL);

  Run("load and unload", LoadAndUnload);
  Run("connect and disconnect", ConnectAndDisconnect);
  Run("malformed input", MalformedInput);
  Run("failed loads", FailedLoads);
  Run("failed allocations", FailedAllocations);
  Run("racing path sets", RacingPathSets);
  Run("failed session cleanup", FailedSessionCleanup);
  Run("device access", DeviceAccess);
  Run("children of excluded apps", ChildrenOfExcludedApps);

  printf("%d failure(s), %d violation(s)\n", g_failures, g_violations);
  return (g_failures || g_violations) ? 1 : 0;
}
