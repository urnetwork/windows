// Host model of wdmsec.h for the driver lifecycle tests (see ntddk.h):
// IoCreateDeviceSecure and the predefined device object SDDL strings that
// lifecycle-tests.c defines.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <ntddk.h>
#include <guiddef.h>

typedef ULONG DEVICE_TYPE;
typedef const GUID* LPCGUID;

extern const UNICODE_STRING SDDL_DEVOBJ_SYS_ALL_ADM_ALL;
extern const UNICODE_STRING SDDL_DEVOBJ_SYS_ALL_ADM_RWX_WORLD_R;

NTSTATUS WdmlibIoCreateDeviceSecure(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize,
                                    PUNICODE_STRING DeviceName, DEVICE_TYPE DeviceType,
                                    ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                                    PCUNICODE_STRING DefaultSDDLString, LPCGUID DeviceClassGuid,
                                    PDEVICE_OBJECT* DeviceObject);
#define IoCreateDeviceSecure WdmlibIoCreateDeviceSecure
