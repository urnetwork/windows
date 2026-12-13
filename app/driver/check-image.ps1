# Checks a built SplitTunnel.sys against the image rules of memory integrity
# (HVCI) that Microsoft lists in "Driver compatibility with memory integrity and
# VBS" and Driver Verifier enforces as bug check 0xC4, parameters 0x2003-0x2005:
#
#   - no section both writable and executable (Execute-Write Section, 0x2003);
#   - SectionAlignment and every section's address a multiple of 0x1000
#     (Section Alignment Failures, 0x2004);
#   - the import address table outside every executable section (IAT in
#     Executable Section, 0x2005; what a /MERGE of .rdata into .text causes);
#
# and the two hardening flags SplitTunnel.vcxproj links with:
#
#   - IMAGE_DLLCHARACTERISTICS_GUARD_CF (0x4000): Control Flow Guard, /GUARD:CF;
#   - IMAGE_DLLCHARACTERISTICS_FORCE_INTEGRITY (0x0080): /INTEGRITYCHECK,
#     without which PsSetCreateProcessNotifyRoutineEx refuses the driver.
#
# The offsets and flags are the "PE Format" specification's (Microsoft Learn).
# The runtime rules - no-execute pool, MdlMappingNoExecute, no executable page
# protections - are checked in the source by tests/driver_hvci_test.go and at
# run time by Driver Verifier's code integrity checks (driver\verify-driver.ps1).
# Any finding throws, so app\build.ps1 fails. See driver\HVCI.md.
#
# Windows PowerShell 5.1 and later; ASCII only.
#
# SPDX-License-Identifier: MPL-2.0
[CmdletBinding()]
param(
  [Parameter(Mandatory = $true)][string]$Path
)

$ErrorActionPreference = "Stop"

# [System.IO.File] resolves a relative path against the process directory, not
# PowerShell's location, so resolve it here.
$imagePath = (Resolve-Path -LiteralPath $Path).ProviderPath
$bytes = [System.IO.File]::ReadAllBytes($imagePath)

function Read-UInt16([long]$offset) {
  if ($offset -lt 0 -or $offset + 2 -gt $bytes.Length) { throw "$imagePath is truncated at offset $offset" }
  return [long][BitConverter]::ToUInt16($bytes, [int]$offset)
}

function Read-UInt32([long]$offset) {
  if ($offset -lt 0 -or $offset + 4 -gt $bytes.Length) { throw "$imagePath is truncated at offset $offset" }
  return [long][BitConverter]::ToUInt32($bytes, [int]$offset)
}

# PE format: section flags and DLL characteristics.
$ImageScnMemExecute = 0x20000000L
$ImageScnMemWrite = 0x80000000L
$DllCharacteristicsForceIntegrity = 0x0080L
$DllCharacteristicsGuardCf = 0x4000L
$PageSize = 0x1000L

if ($bytes.Length -lt 0x40 -or $bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) {
  throw "$imagePath is not a PE image (no MZ header)"
}
$peOffset = Read-UInt32 0x3C
if ((Read-UInt32 $peOffset) -ne 0x00004550L) { throw "$imagePath has no PE signature" }
$coffHeader = $peOffset + 4
$sectionCount = Read-UInt16 ($coffHeader + 2)
$optionalHeaderSize = Read-UInt16 ($coffHeader + 16)
$optionalHeader = $coffHeader + 20
$magic = Read-UInt16 $optionalHeader
if ($magic -eq 0x20BL) {
  # PE32+
  $rvaCountOffset = $optionalHeader + 108
  $dataDirectories = $optionalHeader + 112
} elseif ($magic -eq 0x10BL) {
  # PE32
  $rvaCountOffset = $optionalHeader + 92
  $dataDirectories = $optionalHeader + 96
} else {
  throw ("{0} has an unknown optional header magic 0x{1:X}" -f $imagePath, $magic)
}
$sectionAlignment = Read-UInt32 ($optionalHeader + 32)
$dllCharacteristics = Read-UInt16 ($optionalHeader + 70)
$rvaCount = Read-UInt32 $rvaCountOffset

# Data directory 12 is the import address table.
$iatAddress = 0L
$iatSize = 0L
if ($rvaCount -gt 12) {
  $iatAddress = Read-UInt32 ($dataDirectories + 12 * 8)
  $iatSize = Read-UInt32 ($dataDirectories + 12 * 8 + 4)
}

$findings = New-Object System.Collections.Generic.List[string]
if (($sectionAlignment % $PageSize) -ne 0) {
  $findings.Add(("SectionAlignment is 0x{0:X}, not a multiple of 0x1000" -f $sectionAlignment))
}

$sectionTable = $optionalHeader + $optionalHeaderSize
for ($index = 0; $index -lt $sectionCount; $index++) {
  $header = $sectionTable + 40 * $index
  if ($header + 40 -gt $bytes.Length) { throw "$imagePath is truncated in its section table" }
  $name = [System.Text.Encoding]::ASCII.GetString($bytes, [int]$header, 8).TrimEnd([char]0)
  $virtualSize = Read-UInt32 ($header + 8)
  $virtualAddress = Read-UInt32 ($header + 12)
  $rawSize = Read-UInt32 ($header + 16)
  $characteristics = Read-UInt32 ($header + 36)
  $executable = ($characteristics -band $ImageScnMemExecute) -ne 0
  $writable = ($characteristics -band $ImageScnMemWrite) -ne 0
  if ($executable -and $writable) {
    $findings.Add(("section {0} is writable and executable (characteristics 0x{1:X8})" -f $name, $characteristics))
  }
  if (($virtualAddress % $PageSize) -ne 0) {
    $findings.Add(("section {0} starts at RVA 0x{1:X}, not on a page boundary" -f $name, $virtualAddress))
  }
  $span = [Math]::Max($virtualSize, $rawSize)
  if ($executable -and $iatSize -gt 0 -and $iatAddress -ge $virtualAddress -and $iatAddress -lt ($virtualAddress + $span)) {
    $findings.Add(("the import address table (RVA 0x{0:X}) is in executable section {1}" -f $iatAddress, $name))
  }
}

if (($dllCharacteristics -band $DllCharacteristicsGuardCf) -eq 0) {
  $findings.Add("Control Flow Guard is off (no IMAGE_DLLCHARACTERISTICS_GUARD_CF): link with /GUARD:CF")
}
if (($dllCharacteristics -band $DllCharacteristicsForceIntegrity) -eq 0) {
  $findings.Add("no IMAGE_DLLCHARACTERISTICS_FORCE_INTEGRITY: link with /INTEGRITYCHECK")
}

if ($findings.Count -gt 0) {
  throw ("{0} breaks the memory integrity (HVCI) image rules (driver\HVCI.md):`n  {1}" -f
    $imagePath, ($findings -join "`n  "))
}
Write-Host ("== {0}: memory integrity image rules pass ({1} sections, SectionAlignment 0x{2:X}, CFG, FORCE_INTEGRITY) ==" -f
  $imagePath, $sectionCount, $sectionAlignment)
