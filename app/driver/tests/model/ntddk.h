// Host model of the kernel interfaces Driver.c uses, for the driver lifecycle
// tests (lifecycle-tests.c, run by tests/driver_lifecycle_test.go). Types and
// prototypes only, under the WDK's names; lifecycle-tests.c implements them and
// checks each call against its documented contract (IRQL, pool, spin lock,
// device and callout lifetime). It is not the WDK header and models only what
// Driver.c needs.
//
// Built with -fshort-wchar, so wchar_t and L"" literals are 16-bit, as on
// Windows.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifndef _KERNEL_MODE
#define _KERNEL_MODE 1
#endif

#define VOID void
typedef void* PVOID;
typedef unsigned char UCHAR;
typedef unsigned char BOOLEAN;
typedef unsigned char UINT8;
typedef unsigned short USHORT;
typedef unsigned short UINT16;
typedef wchar_t WCHAR;
typedef WCHAR* PWCH;
typedef const WCHAR* PCWSTR;
typedef uint32_t ULONG;
typedef uint32_t UINT32;
typedef int32_t LONG;
typedef int32_t NTSTATUS;
typedef uint64_t UINT64;
typedef uint64_t POOL_FLAGS;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef void* HANDLE;
typedef UCHAR KIRQL;
typedef volatile LONG EX_SPIN_LOCK;

#define TRUE 1
#define FALSE 0
#define NTAPI
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define _Dispatch_type_(type)

#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2

#define NT_SUCCESS(status) (((NTSTATUS)(status)) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0x00000000L)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001L)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000DL)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022L)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023L)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010L)
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011L)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225L)

// CTL_CODE and friends, which wdm.h provides in kernel mode (Ioctl.h).
// Unsigned here, so the vendor device type 0x8000 does not shift into the
// sign bit of an int; the value is the WDK macro's.
#define CTL_CODE(DeviceType, Function, Method, Access)                     \
  ((((ULONG)(DeviceType)) << 16) | (((ULONG)(Access)) << 14) | \
   (((ULONG)(Function)) << 2) | ((ULONG)(Method)))
#define METHOD_BUFFERED 0
#define FILE_WRITE_ACCESS 0x0002

#define POOL_FLAG_NON_PAGED 0x0000000000000040ULL
#define POOL_FLAG_NON_PAGED_EXECUTE 0x0000000000000080ULL
#define POOL_FLAG_PAGED 0x0000000000000100ULL

#define RtlCopyMemory(destination, source, length) memcpy((destination), (source), (length))
#define RtlZeroMemory(destination, length) memset((destination), 0, (length))

typedef struct _UNICODE_STRING {
  USHORT Length;
  USHORT MaximumLength;
  PWCH Buffer;
} UNICODE_STRING;
typedef UNICODE_STRING* PUNICODE_STRING;
typedef const UNICODE_STRING* PCUNICODE_STRING;

// ---- I/O manager ----------------------------------------------------------

#define IRP_MJ_CREATE 0x00
#define IRP_MJ_CLOSE 0x02
#define IRP_MJ_DEVICE_CONTROL 0x0e
#define IRP_MJ_MAXIMUM_FUNCTION 0x1b
#define IO_NO_INCREMENT 0
#define FILE_DEVICE_NETWORK 0x00000012
#define FILE_DEVICE_SECURE_OPEN 0x00000100

typedef struct _DEVICE_OBJECT {
  struct _DRIVER_OBJECT* DriverObject;
} DEVICE_OBJECT;
typedef DEVICE_OBJECT* PDEVICE_OBJECT;

typedef struct _IO_STATUS_BLOCK {
  NTSTATUS Status;
  ULONG_PTR Information;
} IO_STATUS_BLOCK;

typedef struct _IO_STACK_LOCATION {
  UCHAR MajorFunction;
  union {
    struct {
      ULONG OutputBufferLength;
      ULONG InputBufferLength;
      ULONG IoControlCode;
      PVOID Type3InputBuffer;
    } DeviceIoControl;
  } Parameters;
} IO_STACK_LOCATION;

typedef struct _IRP {
  IO_STATUS_BLOCK IoStatus;
  union {
    PVOID SystemBuffer;
  } AssociatedIrp;
  IO_STACK_LOCATION* ModelCurrentStackLocation;  // model only
  int ModelCompletions;                          // model only
} IRP;
typedef IRP* PIRP;

struct _DRIVER_OBJECT;
typedef NTSTATUS DRIVER_INITIALIZE(struct _DRIVER_OBJECT* DriverObject, PUNICODE_STRING RegistryPath);
typedef VOID DRIVER_UNLOAD(struct _DRIVER_OBJECT* DriverObject);
typedef NTSTATUS DRIVER_DISPATCH(struct _DEVICE_OBJECT* DeviceObject, struct _IRP* Irp);
typedef DRIVER_UNLOAD* PDRIVER_UNLOAD;
typedef DRIVER_DISPATCH* PDRIVER_DISPATCH;

typedef struct _DRIVER_OBJECT {
  PDEVICE_OBJECT DeviceObject;
  PDRIVER_UNLOAD DriverUnload;
  PDRIVER_DISPATCH MajorFunction[IRP_MJ_MAXIMUM_FUNCTION + 1];
} DRIVER_OBJECT;
typedef DRIVER_OBJECT* PDRIVER_OBJECT;

static inline IO_STACK_LOCATION* IoGetCurrentIrpStackLocation(IRP* irp) {
  return irp->ModelCurrentStackLocation;
}

NTSTATUS IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize,
                        PUNICODE_STRING DeviceName, ULONG DeviceType,
                        ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                        PDEVICE_OBJECT* DeviceObject);
VOID IoDeleteDevice(PDEVICE_OBJECT DeviceObject);
NTSTATUS IoCreateSymbolicLink(PUNICODE_STRING SymbolicLinkName, PUNICODE_STRING DeviceName);
NTSTATUS IoDeleteSymbolicLink(PUNICODE_STRING SymbolicLinkName);
VOID IoCompleteRequest(PIRP Irp, char PriorityBoost);

// ---- executive, runtime, process -----------------------------------------

PVOID ExAllocatePool2(POOL_FLAGS Flags, SIZE_T NumberOfBytes, ULONG Tag);
VOID ExFreePoolWithTag(PVOID P, ULONG Tag);
VOID ExFreePool(PVOID P);
KIRQL ExAcquireSpinLockExclusive(EX_SPIN_LOCK* SpinLock);
VOID ExReleaseSpinLockExclusive(EX_SPIN_LOCK* SpinLock, KIRQL OldIrql);
KIRQL ExAcquireSpinLockShared(EX_SPIN_LOCK* SpinLock);
VOID ExReleaseSpinLockShared(EX_SPIN_LOCK* SpinLock, KIRQL OldIrql);
VOID RtlInitUnicodeString(PUNICODE_STRING DestinationString, PCWSTR SourceString);
BOOLEAN RtlEqualUnicodeString(PCUNICODE_STRING String1, PCUNICODE_STRING String2,
                              BOOLEAN CaseInSensitive);
WCHAR RtlDowncaseUnicodeChar(WCHAR SourceCharacter);

typedef struct _EPROCESS* PEPROCESS;
typedef struct _CLIENT_ID {
  HANDLE UniqueProcess;
  HANDLE UniqueThread;
} CLIENT_ID;
typedef struct _PS_CREATE_NOTIFY_INFO {
  SIZE_T Size;
  ULONG Flags;
  HANDLE ParentProcessId;
  CLIENT_ID CreatingThreadId;
  struct _FILE_OBJECT* FileObject;
  PCUNICODE_STRING ImageFileName;
  PCUNICODE_STRING CommandLine;
  NTSTATUS CreationStatus;
} PS_CREATE_NOTIFY_INFO;
typedef PS_CREATE_NOTIFY_INFO* PPS_CREATE_NOTIFY_INFO;
typedef VOID (*PCREATE_PROCESS_NOTIFY_ROUTINE_EX)(PEPROCESS Process, HANDLE ProcessId,
                                                  PPS_CREATE_NOTIFY_INFO CreateInfo);

NTSTATUS PsSetCreateProcessNotifyRoutineEx(PCREATE_PROCESS_NOTIFY_ROUTINE_EX NotifyRoutine,
                                           BOOLEAN Remove);
HANDLE PsGetCurrentProcessId(void);
