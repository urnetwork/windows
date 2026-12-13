// Host model of the ntifs.h routines Driver.c uses, for the driver lifecycle
// tests (see ntddk.h).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <ntddk.h>

NTSTATUS SeLocateProcessImageName(PEPROCESS Process, PUNICODE_STRING* pImageFileName);
