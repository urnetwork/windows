// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The usage bar's used data is the sdk's rule (urnet::usedBalanceByteCount,
// never below 0; owner 2026-12-08: "Fix now, through the SDK"). The balance
// store subtracted on its own, and the server samples the start, available
// and pending counts on their own, so the raw difference went negative for a
// moment and Account showed "-N B".
func TestUsedBytesAreTheSdksRule(t *testing.T) {
	source := readAppSource(t, "SubscriptionBalance.cpp")
	apply := cryptoPayCode(definitionBody(t, "SubscriptionBalance.cpp", stripComments(source), "void SubscriptionBalanceStore::Apply("))
	if !strings.Contains(apply, "snapshot_.usedByteCount=urnet::usedBalanceByteCount(result);") {
		t.Error("SubscriptionBalanceStore::Apply: the used data is not the sdk's urnet::usedBalanceByteCount")
	}
	for name, code := range authLinkSourceFiles(t) {
		flat := strings.Join(strings.Fields(code), "")
		if strings.Contains(flat, "start_balance_byte_count-") {
			t.Errorf("%s: subtracts the used data on its own", name)
		}
	}
}
