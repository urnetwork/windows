# Vendored dependencies

Most are fetched by `tools/fetch-deps.ps1`, not committed; the `.gitignore`
excludes those payloads. `qrcodegen/`, `mldsa-native/` and
`vendor-include/nlohmann/` are committed.

## `urnetwork-sdk/{amd64,arm64}/`

The C ABI + C++ wrapper produced by `sdk/cgo`. Each arch dir holds:

- `URnetworkSdk.dll` — the SDK (embeds the Go runtime, wintun is separate)
- `URnetworkSdk.lib` — import library, generated from `urnetwork_sdk.def` via
  `lib /def:urnetwork_sdk.def /machine:{x64|arm64} /out:URnetworkSdk.lib`
- `urnetwork_sdk.h` — the raw C ABI
- `urnetwork_sdk.hpp` — the header-only C++17 wrapper (the API the app uses)

Built on the macOS build server: `make -C ../../sdk/cgo build_windows` produces
`sdk/cgo/build/URnetworkSdkWindows.zip` with `windows/{amd64,arm64}/` inside.
`fetch-deps.ps1` unzips it here and generates the import libs.

## `wintun/`

The upstream-signed Wintun DLLs (wintun.net). Pinned by SHA256 and Authenticode
signer thumbprint, exactly as Mullvad does (plan §2). Layout after fetch:

- `wintun.h`
- `bin/amd64/wintun.dll`, `bin/arm64/wintun.dll`

We redistribute these unmodified per the Wintun Prebuilt Binaries License; we do
not build or sign the driver ourselves.

## `qrcodegen/`

Project Nayuki's QR Code generator library (C++) v1.8.0, COMMITTED (not
fetched): two dependency-free files, and pinning the bytes is what makes the
extender share code reproducible across build machines. See
`qrcodegen/README.md` for the exact provenance, hashes and re-vendor command.
It is also compiled into `tools/extender-tests.cpp`, which is what proves on a
non-Windows host that the vendored copy still builds.

## `zxing-cpp/`

The QR DECODER for the extender import sheet (a chosen image file; there is no
camera path on windows). Fetched by `tools/fetch-deps.ps1` from a pinned
upstream release and built headless into a static lib, because it is far larger
than the encoder and only the windows build needs it. Layout after fetch:

- `zxing-cpp/include/ZXing/*.h`
- `zxing-cpp/lib/{x64,ARM64}/ZXing.lib`
- `zxing-cpp/zxing-cpp-license.txt`

## `vendor-include/nlohmann/`

nlohmann/json ("JSON for Modern C++") 3.12.0, the single-header release,
COMMITTED (not fetched): the app and the host tests in `../../tests` compile the
same pinned bytes, on Windows, macOS and Linux, with nothing downloaded.

- upstream: https://github.com/nlohmann/json
- version:  v3.12.0
- files:    `json.hpp`, unmodified, from
            https://github.com/nlohmann/json/releases/download/v3.12.0/json.hpp
            (byte-identical to the tag's `single_include/nlohmann/json.hpp`);
            `LICENSE.MIT` from the tag
- sha256:   json.hpp     aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63
            LICENSE.MIT  46a65cffd1ea955132d95a8dd921640714a8d6b537d2e4e482d31145ae95b603
- license:  MIT (`LICENSE.MIT` beside it, and ../THIRD-PARTY-NOTICES.txt)

`tools/fetch-deps.ps1` checks `json.hpp`'s sha256 on every run and downloads
nothing. The directory's `.gitattributes` turns off line-ending conversion, so an
`autocrlf` checkout keeps the released bytes. To re-vendor another version, fetch
both URLs above for the new tag, check the two copies of `json.hpp` match, and
update the pin here and in `fetch-deps.ps1`.

wil (Windows Implementation Libraries) is not used: it was declared in the old
vcpkg manifest but never included.
