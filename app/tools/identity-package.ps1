# Writes what the identity package (installer\identity, SIGNING.md section 3) needs for one build:
#   <OutDir>\identity.manifest          for the program: msbuild /p:UrnIdentityManifest=<it>
#   <OutDir>\package\AppxManifest.xml   the package's own
# and with -Pack also the unsigned package itself. It signs and installs nothing.
#
# SPDX-License-Identifier: MPL-2.0
param(
  # The Subject of the certificate that signs the package, to the letter, as
  # "CN=Example, O=Example, C=US": Windows refuses the package otherwise.
  [Parameter(Mandatory = $true)][string]$Publisher,
  # a.b.c.d. Windows doesn't register a version again that it has.
  [Parameter(Mandatory = $true)][string]$Version,
  [Parameter(Mandatory = $true)][string]$OutDir,
  # where the .msix goes; needs makeappx.exe of the Windows SDK on PATH
  [string]$Pack = ""
)

$ErrorActionPreference = "Stop"
if ($Version -notmatch '^\d+\.\d+\.\d+\.\d+$') { throw "the package's version is a.b.c.d, not '$Version'" }
foreach ($field in $Version.Split(".")) {
  if ([int64]$field -gt 65535) { throw "a field of the package's version is above 65535: $Version" }
}
if ($Publisher -notmatch '^\s*[A-Za-z.0-9]+=') { throw "not a certificate's subject: '$Publisher'" }

$templates = Join-Path $PSScriptRoot "..\installer\identity"
$package = Join-Path $OutDir "package"
if (Test-Path $package) { Remove-Item $package -Recurse -Force }
New-Item -ItemType Directory -Force $package | Out-Null
$publisherText = [System.Security.SecurityElement]::Escape($Publisher)
foreach ($file in @(@("identity.manifest", (Join-Path $OutDir "identity.manifest")),
    @("AppxManifest.xml", (Join-Path $package "AppxManifest.xml")))) {
  $text = [IO.File]::ReadAllText((Join-Path $templates $file[0]))
  $text = $text.Replace("@PUBLISHER@", $publisherText).Replace("@VERSION@", $Version)
  $null = [xml]$text
  [IO.File]::WriteAllText($file[1], $text, (New-Object System.Text.UTF8Encoding($false)))
}

if ($Pack) {
  # /nv: the files that the manifest names are the installed app's, not the package's
  makeappx.exe pack /o /d $package /nv /p $Pack
  if ($LASTEXITCODE -ne 0) { throw "makeappx failed for $Pack" }
}
