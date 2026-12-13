// Host model of the WFP management (fwpmk.h) interfaces Driver.c uses, for the
// driver lifecycle tests (see ntddk.h). lifecycle-tests.c implements the
// functions against a model filter engine with the documented session, object
// and callout lifetimes.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <ntddk.h>
#include <guiddef.h>
#include <fwpsk.h>

#define RPC_C_AUTHN_WINNT 10

#define STATUS_FWP_CALLOUT_NOT_FOUND ((NTSTATUS)0xC0220001L)
#define STATUS_FWP_SUBLAYER_NOT_FOUND ((NTSTATUS)0xC0220007L)
#define STATUS_FWP_ALREADY_EXISTS ((NTSTATUS)0xC0220009L)
#define STATUS_FWP_IN_USE ((NTSTATUS)0xC022000AL)

typedef struct FWPM_DISPLAY_DATA0_ {
  wchar_t* name;
  wchar_t* description;
} FWPM_DISPLAY_DATA0;

#define FWPM_SESSION_FLAG_DYNAMIC 0x00000001
typedef struct FWPM_SESSION0_ {
  GUID sessionKey;
  FWPM_DISPLAY_DATA0 displayData;
  UINT32 flags;
  UINT32 txnWaitTimeoutInMSec;
} FWPM_SESSION0;
typedef FWPM_SESSION0 FWPM_SESSION;

typedef struct FWPM_SUBLAYER0_ {
  GUID subLayerKey;
  FWPM_DISPLAY_DATA0 displayData;
  UINT32 flags;
  GUID* providerKey;
  FWP_BYTE_BLOB providerData;
  UINT16 weight;
} FWPM_SUBLAYER0;
typedef FWPM_SUBLAYER0 FWPM_SUBLAYER;

typedef struct FWPM_CALLOUT0_ {
  GUID calloutKey;
  FWPM_DISPLAY_DATA0 displayData;
  UINT32 flags;
  GUID* providerKey;
  FWP_BYTE_BLOB providerData;
  GUID applicableLayer;
  UINT32 calloutId;
} FWPM_CALLOUT0;
typedef FWPM_CALLOUT0 FWPM_CALLOUT;

typedef struct FWPM_ACTION0_ {
  FWP_ACTION_TYPE type;
  union {
    GUID filterType;
    GUID calloutKey;
  };
} FWPM_ACTION0;

#define FWPM_FILTER_FLAG_PERSISTENT 0x00000001
#define FWPM_FILTER_FLAG_PERMIT_IF_CALLOUT_UNREGISTERED 0x00000008
typedef struct FWPM_FILTER0_ {
  GUID filterKey;
  FWPM_DISPLAY_DATA0 displayData;
  UINT32 flags;
  GUID* providerKey;
  FWP_BYTE_BLOB providerData;
  GUID layerKey;
  GUID subLayerKey;
  FWP_VALUE0 weight;
  UINT32 numFilterConditions;
  void* filterCondition;
  FWPM_ACTION0 action;
  UINT64 rawContext;
  GUID* reserved;
  UINT64 filterId;
  FWP_VALUE0 effectiveWeight;
} FWPM_FILTER0;
typedef FWPM_FILTER0 FWPM_FILTER;

// The layers' management keys: synthetic values, the model needs only two
// distinct keys.
DEFINE_GUID(FWPM_LAYER_ALE_BIND_REDIRECT_V4, 0x00000004, 0x0000, 0x0000, 0, 0, 0, 0, 0, 0, 0, 4);
DEFINE_GUID(FWPM_LAYER_ALE_BIND_REDIRECT_V6, 0x00000006, 0x0000, 0x0000, 0, 0, 0, 0, 0, 0, 0, 6);

NTSTATUS FwpmEngineOpen(const wchar_t* serverName, UINT32 authnService, void* authIdentity,
                        const FWPM_SESSION* session, HANDLE* engineHandle);
NTSTATUS FwpmEngineClose(HANDLE engineHandle);
NTSTATUS FwpmSubLayerAdd(HANDLE engineHandle, const FWPM_SUBLAYER* subLayer, void* sd);
NTSTATUS FwpmSubLayerDeleteByKey(HANDLE engineHandle, const GUID* key);
NTSTATUS FwpmCalloutAdd(HANDLE engineHandle, const FWPM_CALLOUT* callout, void* sd, UINT32* id);
NTSTATUS FwpmFilterAdd(HANDLE engineHandle, const FWPM_FILTER* filter, void* sd, UINT64* id);
