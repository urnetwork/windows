// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"encoding/xml"
	"io"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// SplitTunnel.sys by default (windows#28). Windows loads only a
// Microsoft-signed kernel driver, and the release MSIs installed a build of our
// own by default (INSTALLDRIVER defaulted to 1 whenever the package carried
// the driver), which Windows refused on every PC without test signing. The
// default now follows the build: a package built with DriverMicrosoftSigned,
// which build.ps1 defines only after staging and checking a Microsoft-signed
// .sys, installs it; any other installs it only with INSTALLDRIVER=1 on the
// msiexec command line, the dev path for test-signing machines.
//
// Package.wxs is read as the WiX preprocessor reads it (its ifdef, ifndef,
// else and endif instructions, the only conditionals it uses) for each set of
// definitions a build passes, and the driver component's condition is
// evaluated against the properties that package defines, as Windows Installer
// evaluates it at costing.

// The driver component's attributes (nil when the package does not carry the
// driver) and every INSTALLDRIVER property's, in the package Package.wxs
// compiles to with `defined`.
func splitTunnelDriverPackage(t *testing.T, source string, defined map[string]bool) (map[string]string, []map[string]string) {
	t.Helper()
	decoder := xml.NewDecoder(strings.NewReader(source))
	// one frame per open conditional: whether the region around it is compiled
	// and whether its current branch is taken
	type frame struct{ outer, taken bool }
	var frames []frame
	compiled := func() bool {
		if len(frames) == 0 {
			return true
		}
		top := frames[len(frames)-1]
		return top.outer && top.taken
	}
	var component map[string]string
	var properties []map[string]string
	for {
		token, err := decoder.Token()
		if err == io.EOF {
			break
		}
		if err != nil {
			t.Fatalf("read Package.wxs: %v", err)
		}
		switch token := token.(type) {
		case xml.ProcInst:
			argument := strings.TrimSpace(string(token.Inst))
			switch token.Target {
			case "xml":
			case "ifdef", "ifndef":
				taken := defined[argument]
				if token.Target == "ifndef" {
					taken = !taken
				}
				frames = append(frames, frame{outer: compiled(), taken: taken})
			case "else":
				if len(frames) == 0 {
					t.Fatal("Package.wxs has an else outside a conditional")
				}
				frames[len(frames)-1].taken = !frames[len(frames)-1].taken
			case "endif":
				if len(frames) == 0 {
					t.Fatal("Package.wxs has an endif outside a conditional")
				}
				frames = frames[:len(frames)-1]
			default:
				t.Fatalf("Package.wxs uses the preprocessor instruction <?%s?>, which this contract does not read; extend it", token.Target)
			}
		case xml.StartElement:
			if !compiled() {
				continue
			}
			attributes := map[string]string{}
			for _, attribute := range token.Attr {
				attributes[attribute.Name.Local] = attribute.Value
			}
			switch {
			case token.Name.Local == "Component" && attributes["Id"] == "SplitTunnelDriver":
				component = attributes
			case token.Name.Local == "Property" && attributes["Id"] == "INSTALLDRIVER":
				properties = append(properties, attributes)
			}
		}
	}
	if len(frames) != 0 {
		t.Fatal("Package.wxs leaves a conditional open")
	}
	return component, properties
}

// Windows Installer's reading of a condition of the one form the driver
// component uses, PROPERTY=integer: an unset property is empty, and empty
// equals no integer.
func msiPropertyEqualsCondition(t *testing.T, condition string, properties map[string]string) bool {
	t.Helper()
	match := regexp.MustCompile(`^\s*([A-Z_][A-Z0-9_]*)\s*=\s*([0-9]+)\s*$`).FindStringSubmatch(condition)
	if match == nil {
		t.Fatalf("the driver component's condition is %q; this contract reads only PROPERTY=integer", condition)
	}
	value, set := properties[match[1]]
	return set && strings.TrimSpace(value) == match[2]
}

func TestSplitTunnelDriverInstallDefault(t *testing.T) {
	data, err := os.ReadFile(filepath.Join(RepositoryRoot(t), "app", "installer", "Package.wxs"))
	if err != nil {
		t.Fatal(err)
	}
	source := string(data)
	cases := []struct {
		name        string
		defined     map[string]bool
		commandLine map[string]string
		packaged    bool
		installed   bool
	}{
		{name: "a build without the driver", defined: map[string]bool{}},
		{name: "the release build today: our own driver packaged (build.ps1 -IncludeDriver)",
			defined: map[string]bool{"IncludeDriver": true}, packaged: true},
		{name: "that package on a test-signing machine (msiexec INSTALLDRIVER=1)",
			defined: map[string]bool{"IncludeDriver": true}, commandLine: map[string]string{"INSTALLDRIVER": "1"},
			packaged: true, installed: true},
		{name: "a build with a Microsoft-signed driver staged (-SignedDriverDir)",
			defined:  map[string]bool{"IncludeDriver": true, "DriverMicrosoftSigned": true},
			packaged: true, installed: true},
		{name: "the signed flag alone, with no driver built",
			defined: map[string]bool{"DriverMicrosoftSigned": true}},
	}
	for _, c := range cases {
		component, properties := splitTunnelDriverPackage(t, source, c.defined)
		if (component != nil) != c.packaged {
			t.Errorf("%s: the driver component is packaged = %v, want %v", c.name, component != nil, c.packaged)
			continue
		}
		if component == nil {
			if len(properties) != 0 {
				t.Errorf("%s: INSTALLDRIVER is defined in a package without the driver", c.name)
			}
			continue
		}
		if len(properties) != 1 {
			t.Errorf("%s: %d INSTALLDRIVER properties, want 1", c.name, len(properties))
			continue
		}
		property := properties[0]
		// a value given on the command line must reach an elevated install's
		// server side, or the dev path installs nothing
		if !strings.EqualFold(property["Secure"], "yes") {
			t.Errorf("%s: INSTALLDRIVER is not Secure", c.name)
		}
		values := map[string]string{}
		if value, ok := property["Value"]; ok {
			values["INSTALLDRIVER"] = value
		}
		for name, value := range c.commandLine {
			values[name] = value
		}
		installed := msiPropertyEqualsCondition(t, component["Condition"], values)
		if installed != c.installed {
			t.Errorf("%s: SplitTunnel.sys is installed = %v, want %v (condition %q, properties %v)",
				c.name, installed, c.installed, component["Condition"], values)
		}
	}
}

// The flag that installs the driver by default reaches the package only from
// the signing pipeline's staged, checked, Microsoft-signed .sys: the wixproj
// defines it only beside IncludeDriver, and build.ps1 passes it only after it
// staged that .sys, which it does after its own Authenticode step (re-signing
// would replace Microsoft's signature) and only once the signature is
// Microsoft's.
func TestSplitTunnelDriverSignedFlagComesFromTheSigningPipeline(t *testing.T) {
	root := RepositoryRoot(t)
	read := func(relative string) string {
		data, err := os.ReadFile(filepath.Join(root, filepath.FromSlash(relative)))
		if err != nil {
			t.Fatal(err)
		}
		return Lf(string(data))
	}
	project := read("app/installer/Installer.wixproj")
	define := `<DefineConstants Condition="'$(IncludeDriver)'=='true' And '$(DriverMicrosoftSigned)'=='true'">$(DefineConstants);DriverMicrosoftSigned</DefineConstants>`
	if strings.Count(project, define) != 1 || strings.Count(project, ";DriverMicrosoftSigned<") != 1 {
		t.Errorf("Installer.wixproj must define DriverMicrosoftSigned once, and only beside IncludeDriver: want %s", define)
	}

	build := read("app/build.ps1")
	if count := strings.Count(build, `"-p:DriverMicrosoftSigned=true"`); count != 1 {
		t.Errorf("build.ps1 passes -p:DriverMicrosoftSigned=true %d times, want once", count)
	}
	if count := strings.Count(build, "$driverMicrosoftSigned = $true"); count != 1 {
		t.Errorf("build.ps1 sets $driverMicrosoftSigned %d times, want once, after the staged driver's check", count)
	}
	ProvideRequire(t, "build.ps1", build,
		`if ($SignedDriverDir -and -not $IncludeDriver) {`,
		`$driverSignature.Status -ne "Valid" -or`,
		`$driverSignature.SignerCertificate.Subject -notmatch "CN=Microsoft Windows Hardware Compatibility Publisher"`)
	// in this order: our Authenticode step, the staged driver's check, its copy
	// into the package's payload, the flag, and the MSI built with it
	from := 0
	for _, step := range []string{
		"signtool sign /sha1 $SignThumbprint /fd SHA256 `",
		"$driverSignature = Get-AuthenticodeSignature $signedSys",
		`Copy-Item $signedSys (Join-Path $bin "SplitTunnel.sys") -Force`,
		"$driverMicrosoftSigned = $true",
		`if ($driverMicrosoftSigned) { $wixArgs += "-p:DriverMicrosoftSigned=true" }`,
		"dotnet @wixArgs",
	} {
		at := strings.Index(build[from:], step)
		if at < 0 {
			t.Errorf("build.ps1 is missing %q after the steps before it", step)
			return
		}
		from += at + len(step)
	}
}
