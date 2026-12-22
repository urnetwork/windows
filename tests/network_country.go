// SPDX-License-Identifier: MPL-2.0

package tests

import "strings"

// Helpers from network_country_test.go, shared with sdkpresentation.

// A rewrite that replaces the first `old` in a header with `new`.
func ReplaceOnce(old, new string) func(string) string {
	return func(source string) string { return strings.Replace(source, old, new, 1) }
}
