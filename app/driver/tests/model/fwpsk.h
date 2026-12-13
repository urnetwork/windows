// Host model of the WFP callout (fwpsk.h) interfaces Driver.c uses, for the
// driver lifecycle tests (see ntddk.h). lifecycle-tests.c implements the
// functions against a model filter engine.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <ntddk.h>
#include <guiddef.h>

typedef enum FWP_DATA_TYPE_ {
  FWP_EMPTY = 0,
  FWP_UINT8 = 1,
  FWP_UINT16 = 2,
  FWP_UINT32 = 3,
  FWP_UINT64 = 4,
  FWP_BYTE_BLOB_TYPE = 12,
} FWP_DATA_TYPE;

typedef struct FWP_BYTE_BLOB_ {
  UINT32 size;
  UINT8* data;
} FWP_BYTE_BLOB;

typedef struct FWP_VALUE0_ {
  FWP_DATA_TYPE type;
  union {
    UINT8 uint8;
    UINT16 uint16;
    UINT32 uint32;
    UINT64* uint64;
    FWP_BYTE_BLOB* byteBlob;
  };
} FWP_VALUE0;

typedef struct FWPS_INCOMING_VALUE0_ {
  FWP_VALUE0 value;
} FWPS_INCOMING_VALUE0;
typedef FWPS_INCOMING_VALUE0 FWPS_INCOMING_VALUE;

typedef struct FWPS_INCOMING_VALUES0_ {
  UINT16 layerId;
  UINT32 valueCount;
  FWPS_INCOMING_VALUE0* incomingValue;
} FWPS_INCOMING_VALUES0;
typedef FWPS_INCOMING_VALUES0 FWPS_INCOMING_VALUES;

#define FWPS_METADATA_FIELD_PROCESS_ID 0x00000020
typedef struct FWPS_INCOMING_METADATA_VALUES0_ {
  UINT32 currentMetadataValues;
  UINT64 processId;
} FWPS_INCOMING_METADATA_VALUES0;
typedef FWPS_INCOMING_METADATA_VALUES0 FWPS_INCOMING_METADATA_VALUES;
#define FWPS_IS_METADATA_FIELD_PRESENT(metadataValues, metadataField) \
  (((metadataValues)->currentMetadataValues & (metadataField)) == (metadataField))

// Run-time layer ids and the ALE_BIND_REDIRECT fields.
#define FWPS_LAYER_ALE_BIND_REDIRECT_V4 80
#define FWPS_LAYER_ALE_BIND_REDIRECT_V6 82
#define FWPS_FIELD_ALE_BIND_REDIRECT_V4_ALE_APP_ID 0
#define FWPS_FIELD_ALE_BIND_REDIRECT_V6_ALE_APP_ID 0
#define FWPS_FIELD_ALE_BIND_REDIRECT_MODEL_MAX 6

typedef UINT32 FWP_ACTION_TYPE;
#define FWP_ACTION_FLAG_TERMINATING 0x00001000
#define FWP_ACTION_FLAG_NON_TERMINATING 0x00002000
#define FWP_ACTION_FLAG_CALLOUT 0x00004000
#define FWP_ACTION_BLOCK (0x00000001 | FWP_ACTION_FLAG_TERMINATING)
#define FWP_ACTION_PERMIT (0x00000002 | FWP_ACTION_FLAG_TERMINATING)
#define FWP_ACTION_CALLOUT_TERMINATING (0x00000003 | FWP_ACTION_FLAG_CALLOUT | FWP_ACTION_FLAG_TERMINATING)
#define FWP_ACTION_CALLOUT_INSPECTION (0x00000004 | FWP_ACTION_FLAG_CALLOUT | FWP_ACTION_FLAG_NON_TERMINATING)
#define FWP_ACTION_CALLOUT_UNKNOWN (0x00000005 | FWP_ACTION_FLAG_CALLOUT)
#define FWP_ACTION_CONTINUE (0x00000006 | FWP_ACTION_FLAG_NON_TERMINATING)
#define FWP_ACTION_NONE 0x00000007

#define FWPS_RIGHT_ACTION_WRITE 0x00000001
typedef struct FWPS_CLASSIFY_OUT0_ {
  FWP_ACTION_TYPE actionType;
  UINT64 outContext;
  UINT64 filterId;
  UINT32 rights;
  UINT32 flags;
  UINT32 reserved;
} FWPS_CLASSIFY_OUT0;
typedef FWPS_CLASSIFY_OUT0 FWPS_CLASSIFY_OUT;

typedef struct FWPS_FILTER_ {
  UINT64 filterId;
  UINT32 flags;
} FWPS_FILTER;

#define AF_INET 2
#define AF_INET6 23
typedef struct SOCKADDR_STORAGE_ {
  USHORT ss_family;
  UINT8 ss_data[126];
} SOCKADDR_STORAGE;
typedef struct IN_ADDR_ {
  UINT8 s_b[4];
} IN_ADDR;
typedef struct SOCKADDR_IN_ {
  short sin_family;
  USHORT sin_port;
  IN_ADDR sin_addr;
  UINT8 sin_zero[8];
} SOCKADDR_IN;
typedef struct IN6_ADDR_ {
  UINT8 Byte[16];
} IN6_ADDR;
typedef struct SOCKADDR_IN6_ {
  short sin6_family;
  USHORT sin6_port;
  ULONG sin6_flowinfo;
  IN6_ADDR sin6_addr;
  ULONG sin6_scope_id;
} SOCKADDR_IN6;

typedef struct FWPS_BIND_REQUEST0_ {
  SOCKADDR_STORAGE localAddressAndPort;
  UINT64 portReservationToken;
  struct FWPS_BIND_REQUEST0_* previousVersion;
  UINT64 modifierFilterId;
} FWPS_BIND_REQUEST0;
typedef FWPS_BIND_REQUEST0 FWPS_BIND_REQUEST;

typedef enum FWPS_CALLOUT_NOTIFY_TYPE_ {
  FWPS_CALLOUT_NOTIFY_ADD_FILTER,
  FWPS_CALLOUT_NOTIFY_DELETE_FILTER,
  FWPS_CALLOUT_NOTIFY_TYPE_MAX
} FWPS_CALLOUT_NOTIFY_TYPE;

typedef void(NTAPI* FWPS_CALLOUT_CLASSIFY_FN)(const FWPS_INCOMING_VALUES* inFixedValues,
                                              const FWPS_INCOMING_METADATA_VALUES* inMetaValues,
                                              void* layerData, const void* classifyContext,
                                              const FWPS_FILTER* filter, UINT64 flowContext,
                                              FWPS_CLASSIFY_OUT* classifyOut);
typedef NTSTATUS(NTAPI* FWPS_CALLOUT_NOTIFY_FN)(FWPS_CALLOUT_NOTIFY_TYPE notifyType,
                                                const GUID* filterKey, const FWPS_FILTER* filter);
typedef void(NTAPI* FWPS_CALLOUT_FLOW_DELETE_NOTIFY_FN)(UINT16 layerId, UINT32 calloutId,
                                                        UINT64 flowContext);
typedef struct FWPS_CALLOUT_ {
  GUID calloutKey;
  UINT32 flags;
  FWPS_CALLOUT_CLASSIFY_FN classifyFn;
  FWPS_CALLOUT_NOTIFY_FN notifyFn;
  FWPS_CALLOUT_FLOW_DELETE_NOTIFY_FN flowDeleteFn;
} FWPS_CALLOUT;

NTSTATUS FwpsCalloutRegister(void* deviceObject, const FWPS_CALLOUT* callout, UINT32* calloutId);
NTSTATUS FwpsCalloutUnregisterById(const UINT32 calloutId);
NTSTATUS FwpsAcquireClassifyHandle(void* classifyContext, UINT32 reserved, UINT64* classifyHandle);
VOID FwpsReleaseClassifyHandle(UINT64 classifyHandle);
NTSTATUS FwpsAcquireWritableLayerDataPointer(UINT64 classifyHandle, UINT64 filterId, UINT32 flags,
                                             PVOID* writableLayerData,
                                             FWPS_CLASSIFY_OUT* classifyOut);
VOID FwpsApplyModifiedLayerData(UINT64 classifyHandle, PVOID modifiedLayerData, UINT32 flags);
NTSTATUS FwpsRedirectHandleCreate(const GUID* providerGuid, UINT32 flags, HANDLE* redirectHandle);
VOID FwpsRedirectHandleDestroy(HANDLE redirectHandle);
