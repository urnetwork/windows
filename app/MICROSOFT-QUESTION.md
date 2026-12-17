# Question for Microsoft: signing the split-tunnel driver (task #23)

Drafted 2026-12-12 for the owner to send through Partner Center, as a
Hardware Dev Center support request. Send the text between the two rules as
it is; this header and the note at the end are not part of it. Why it is
needed: [SIGNING.md](SIGNING.md), section 2.

---

**Subject:** Is attestation signing supported for a production WFP callout
driver that we ship in our own MSI?

Hello,

We are about to sign a kernel-mode driver through the Hardware Dev Center.
Before we commit to a signing path, we need a written answer on which path is
supported for a production release.

**The driver**

- A Windows Filtering Platform (WFP) callout driver. It registers callouts at
  the ALE bind redirect and ALE connect redirect layers
  (FWPM_LAYER_ALE_BIND_REDIRECT_V4/V6 and FWPM_LAYER_ALE_CONNECT_REDIRECT_V4/V6).
- Purpose: per-app split tunneling in a consumer VPN app. It redirects the
  sockets of the apps a user selects to the physical network interface, so
  their traffic bypasses the VPN tunnel.
- A software driver: no hardware and no hardware ID.

**Targets:** Windows 10, version 1607 and later, and Windows 11; client
editions only; amd64 and arm64.

**Distribution:** installed by our own Authenticode-signed MSI, together with
our app. It is not distributed through Windows Update, and does not need to
be.

**Questions**

1. The Driver Signing Options page (revised 2026-03-23) now titles its
   attestation section "Attestation signed drivers for testing scenarios" and
   says "For testing purposes only." Is attestation signing a supported path
   for a production, retail-released driver of this kind, distributed as
   described above? If it is, under what conditions?
2. If it is not, which WHCP path applies to a WFP callout driver with no
   hardware: which product type or test category should we submit under, and
   which HLK playlist applies?
3. Do the default driver-loading rules introduced in April 2026 for Windows 11,
   version 24H2 and later, affect attestation-signed drivers? Will an
   attestation-signed driver of this kind load by default on Windows 11 24H2,
   25H2 and 26H1?
4. Beyond an EV code signing certificate attached to our Hardware Dev Center
   account, are there other requirements or lead times we should plan for,
   such as account verification, agreements, per-architecture submissions or
   review times?

A written answer we can rely on would help us most. Thank you.

---

When the answer comes, record it under task #23 in SIGNING.md. Attestation
for production means the pipeline there stands; otherwise the driver needs the
WHCP/HLK path the answer names. Either way the installer installs the driver by
default only once a Microsoft-signed build is staged (SIGNING.md, "The
installer's default").
