// SPDX-License-Identifier: MPL-2.0

package tests

import "regexp"

// Helpers from sdk_error_id_test.go, shared with sdkpresentation.

// The id's one definition, by its value's spelling in the sources.
var SdkInternalErrorIdDefinition = regexp.MustCompile(
	`inline constexpr const char\* kSdkErrorIdInternal = ("[^"]*");`)
