// SPDX-License-Identifier: MPL-2.0

package tests

import "strings"

// Helpers from foreground_handoff_test.go, shared with sdkpresentation.

// Lf makes a source file's line endings LF: a Windows checkout has CRLF, and
// DefinitionBody finds a definition's end by its closing brace in column 0.
func Lf(source string) string {
	return strings.ReplaceAll(source, "\r\n", "\n")
}
