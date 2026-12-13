// Host model of guiddef.h for the driver lifecycle tests (see ntddk.h). Like
// the real header, the GUID type is guarded but DEFINE_GUID is redefined on
// every inclusion, so a file that defines INITGUID before including it gets
// definitions instead of declarations.
//
// SPDX-License-Identifier: MPL-2.0
#ifndef URST_MODEL_GUID_TYPE
#define URST_MODEL_GUID_TYPE
#include <stdint.h>
#include <string.h>
typedef struct _GUID {
  uint32_t Data1;
  uint16_t Data2;
  uint16_t Data3;
  uint8_t Data4[8];
} GUID;
static inline int IsEqualGUID(const GUID* a, const GUID* b) { return memcmp(a, b, sizeof(GUID)) == 0; }
#endif

#ifdef DEFINE_GUID
#undef DEFINE_GUID
#endif
#ifdef INITGUID
#define DEFINE_GUID(name, l, w1, w2, b1, b2, b3, b4, b5, b6, b7, b8) \
  const GUID name = {l, w1, w2, {b1, b2, b3, b4, b5, b6, b7, b8}}
#else
#define DEFINE_GUID(name, l, w1, w2, b1, b2, b3, b4, b5, b6, b7, b8) extern const GUID name
#endif
