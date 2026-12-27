// webauthn.dll's functions for an app that answers Windows' own passkey questions, and the COM
// interface that Windows calls it by. Windows 11 has them since version 24H2 with the updates of
// late 2025; the SDK that this app is built with declares none of them, and an older Windows
// must start the app all the same, so they are found by name as the app runs.
//
// The layouts and names are those of webauthnplugin.h, webauthn.h (API version 9) and
// pluginauthenticator.idl in Microsoft's Windows SDK (Copyright (c) Microsoft Corporation, MIT
// License). A structure that webauthn.dll makes is declared as far as it is read. The sizes at
// the end were compared with those headers.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <windows.h>
#include <unknwn.h>

#include <cstddef>

namespace urnw::sidecar::burner::passkeys::abi {

// ---- webauthn.h ----

struct RpEntity {
  DWORD version;
  PCWSTR id;
  PCWSTR name;
  PCWSTR icon;
};

struct UserEntity {
  DWORD version;
  DWORD idSize;
  BYTE* id;
  PCWSTR name;
  PCWSTR icon;
  PCWSTR displayName;
};
inline constexpr DWORD kUserEntityVersion = 1;

struct CoseParameter {
  DWORD version;
  PCWSTR type;
  LONG algorithm;
};

struct CoseParameters {
  DWORD count;
  CoseParameter* parameters;
};

struct Credential {
  DWORD version;
  DWORD idSize;
  BYTE* id;
  PCWSTR type;
};
inline constexpr DWORD kCredentialVersion = 1;
inline constexpr wchar_t kPublicKey[] = L"public-key";

struct CredentialEx {
  DWORD version;
  DWORD idSize;
  BYTE* id;
  PCWSTR type;
  DWORD transports;
};

struct CredentialList {
  DWORD count;
  CredentialEx** credentials;
};

struct Extensions {
  DWORD count;
  void* extensions;
};

struct CredentialAttestation {
  DWORD version;
  PCWSTR format;
  DWORD authenticatorDataSize;
  BYTE* authenticatorData;
  DWORD attestationSize;
  BYTE* attestation;
  DWORD decodeType;
  void* decoded;
  DWORD attestationObjectSize;
  BYTE* attestationObject;
  DWORD credentialIdSize;
  BYTE* credentialId;
  Extensions extensions;
  DWORD usedTransport;
  BOOL enterpriseAttestation;
  BOOL largeBlobSupported;
  BOOL residentKey;
  BOOL prfEnabled;
  DWORD unsignedOutputsSize;
  BYTE* unsignedOutputs;
  void* hmacSecret;
  BOOL thirdPartyPayment;
  DWORD transports;
  DWORD clientDataSize;
  BYTE* clientData;
  DWORD registrationSize;
  BYTE* registration;
};
inline constexpr DWORD kCredentialAttestationVersion = 8;
inline constexpr wchar_t kAttestationNone[] = L"none";

struct Assertion {
  DWORD version;
  DWORD authenticatorDataSize;
  BYTE* authenticatorData;
  DWORD signatureSize;
  BYTE* signature;
  Credential credential;
  DWORD userIdSize;
  BYTE* userId;
  Extensions extensions;
  DWORD largeBlobSize;
  BYTE* largeBlob;
  DWORD largeBlobStatus;
  void* hmacSecret;
  DWORD usedTransport;
  DWORD unsignedOutputsSize;
  BYTE* unsignedOutputs;
  DWORD clientDataSize;
  BYTE* clientData;
  DWORD responseSize;
  BYTE* response;
};
inline constexpr DWORD kAssertionVersion = 6;

// ---- webauthnplugin.h ----

enum class AuthenticatorState : int { Disabled = 0, Enabled = 1 };

struct AddAuthenticatorOptions {
  PCWSTR name;
  const CLSID* clsid;
  PCWSTR pluginRpId;
  // base64 of an SVG, or none
  PCWSTR lightLogo;
  PCWSTR darkLogo;
  DWORD infoSize;
  const BYTE* info;
  // none: every site
  DWORD rpIdCount;
  const PCWSTR* rpIds;
};

struct AddAuthenticatorResponse {
  DWORD signingKeySize;
  BYTE* signingKey;
};

struct CredentialDetails {
  DWORD credentialIdSize;
  const BYTE* credentialId;
  PCWSTR rpId;
  PCWSTR rpName;
  DWORD userIdSize;
  const BYTE* userId;
  PCWSTR userName;
  PCWSTR userDisplayName;
};

struct AuthenticatorOptions {
  DWORD version;
  // 1 for true, -1 for false, 0 for not said
  LONG present;
  LONG verified;
  LONG residentKey;
};

struct MakeCredentialRequest {
  DWORD version;
  DWORD rpIdSize;
  BYTE* rpId;
  DWORD clientDataHashSize;
  BYTE* clientDataHash;
  const RpEntity* rp;
  const UserEntity* user;
  CoseParameters algorithms;
  CredentialList excluded;
  DWORD extensionsSize;
  BYTE* extensions;
  AuthenticatorOptions* options;
  // and what isn't read
};

struct GetAssertionRequest {
  DWORD version;
  PCWSTR rpIdText;
  DWORD rpIdSize;
  BYTE* rpId;
  DWORD clientDataHashSize;
  BYTE* clientDataHash;
  CredentialList allowed;
  DWORD extensionsSize;
  BYTE* extensions;
  AuthenticatorOptions* options;
  // and what isn't read
};

struct GetAssertionResponse {
  Assertion assertion;
  const UserEntity* user;
  DWORD credentialCount;
  LONG userSelected;
  DWORD largeBlobKeySize;
  BYTE* largeBlobKey;
  DWORD unsignedOutputsSize;
  BYTE* unsignedOutputs;
};

using StatusChanged = void(CALLBACK*)(void* context);

// Null for a function that this Windows doesn't have.
struct Functions {
  HRESULT(WINAPI* GetAuthenticatorState)(REFCLSID, AuthenticatorState*) = nullptr;
  HRESULT(WINAPI* AddAuthenticator)(const AddAuthenticatorOptions*, AddAuthenticatorResponse**) = nullptr;
  void(WINAPI* FreeAddAuthenticatorResponse)(AddAuthenticatorResponse*) = nullptr;
  HRESULT(WINAPI* AddCredentials)(REFCLSID, DWORD, const CredentialDetails*) = nullptr;
  HRESULT(WINAPI* RemoveCredentials)(REFCLSID, DWORD, const CredentialDetails*) = nullptr;
  HRESULT(WINAPI* RemoveAllCredentials)(REFCLSID) = nullptr;
  HRESULT(WINAPI* GetAllCredentials)(REFCLSID, DWORD*, CredentialDetails**) = nullptr;
  void(WINAPI* FreeCredentialDetailsArray)(DWORD, CredentialDetails*) = nullptr;
  HRESULT(WINAPI* GetOperationSigningPublicKey)(REFCLSID, DWORD*, BYTE**) = nullptr;
  void(WINAPI* FreePublicKeyResponse)(BYTE*) = nullptr;
  HRESULT(WINAPI* DecodeMakeCredentialRequest)(DWORD, const BYTE*, MakeCredentialRequest**) = nullptr;
  void(WINAPI* FreeDecodedMakeCredentialRequest)(MakeCredentialRequest*) = nullptr;
  HRESULT(WINAPI* EncodeMakeCredentialResponse)(const CredentialAttestation*, DWORD*, BYTE**) = nullptr;
  HRESULT(WINAPI* DecodeGetAssertionRequest)(DWORD, const BYTE*, GetAssertionRequest**) = nullptr;
  void(WINAPI* FreeDecodedGetAssertionRequest)(GetAssertionRequest*) = nullptr;
  HRESULT(WINAPI* EncodeGetAssertionResponse)(const GetAssertionResponse*, DWORD*, BYTE**) = nullptr;
  HRESULT(WINAPI* RegisterStatusChangeCallback)(StatusChanged, void*, REFCLSID, DWORD*) = nullptr;
  HRESULT(WINAPI* UnregisterStatusChangeCallback)(DWORD*) = nullptr;
};

// ---- pluginauthenticator.idl ----

inline constexpr int kRequestCtap2Cbor = 1;

struct OperationRequest {
  HWND window;
  GUID transactionId;
  DWORD signatureSize;
  BYTE* signature;
  int type;
  DWORD encodedSize;
  BYTE* encoded;
};

struct OperationResponse {
  DWORD encodedSize;
  // of CoTaskMemAlloc: COM frees it
  BYTE* encoded;
};

struct CancelRequest {
  GUID transactionId;
  DWORD signatureSize;
  BYTE* signature;
};

enum class LockStatus : int { Locked = 0, Unlocked = 1 };

struct __declspec(uuid("d26bcf6f-b54c-43ff-9f06-d5bf148625f7")) IPluginAuthenticator : ::IUnknown {
  virtual HRESULT STDMETHODCALLTYPE MakeCredential(const OperationRequest* request, OperationResponse* response) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetAssertion(const OperationRequest* request, OperationResponse* response) = 0;
  virtual HRESULT STDMETHODCALLTYPE CancelOperation(const CancelRequest* request) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetLockStatus(LockStatus* status) = 0;
};

static_assert(sizeof(void*) == 8);
static_assert(sizeof(CredentialAttestation) == 192 && offsetof(CredentialAttestation, registration) == 184);
static_assert(sizeof(Assertion) == 168 && offsetof(Assertion, response) == 160);
static_assert(sizeof(GetAssertionResponse) == 216 && offsetof(GetAssertionResponse, user) == 168);
static_assert(offsetof(MakeCredentialRequest, options) == 96 && offsetof(GetAssertionRequest, options) == 80);
static_assert(sizeof(AddAuthenticatorOptions) == 72 && sizeof(CredentialDetails) == 64);
static_assert(sizeof(OperationRequest) == 56 && sizeof(CancelRequest) == 32);

}  // namespace urnw::sidecar::burner::passkeys::abi

#ifdef __CRT_UUID_DECL
// mingw's headers, which check these sources beside Windows, take the id of an interface from here
__CRT_UUID_DECL(urnw::sidecar::burner::passkeys::abi::IPluginAuthenticator, 0xd26bcf6f, 0xb54c, 0x43ff, 0x9f, 0x06, 0xd5,
                0xbf, 0x14, 0x86, 0x25, 0xf7)
#endif
