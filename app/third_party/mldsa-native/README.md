# mldsa-native (vendored, verify only)

The update helper checks the ML-DSA-87 signature on a release's `SHA256SUMS`
(`src/Common/ReleaseSignatures.h`). Windows 10 has no ML-DSA, and the helper
loads no library of ours, so the check is compiled in: mldsa-native, C, from
the Post-Quantum Cryptography Alliance, with parts formally proven.

- Version: v2.1.0, from
  https://github.com/pq-code-package/mldsa-native/archive/refs/tags/v2.1.0.tar.gz
  (SHA-256 `6983c47f9df878dc327d09bf512ccbf092b8077f8dcde8c7c4c43935f5220a5f`).
- Kept: `mldsa/` without its assembly backends (`src/native`,
  `src/fips202/native`, `mldsa_native_asm.S`), and `LICENSE`.
- License: Apache-2.0 OR ISC OR MIT (see `LICENSE`).
- Built through `urnw_mldsa87.c`: ML-DSA-87 only, verification only (no key
  generation, no signing, no randomness), portable C. `urnw_mldsa87.h` is
  the one function the helper calls.

To update: replace `mldsa/` from a newer release the same way, update the
version and hash above, and run `go test ./tests -run TestUpdateSignature`
(the shared signature cases must still pass).
