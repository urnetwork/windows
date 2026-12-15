// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The sign-up steps' flow (App/SignUpFlow.h): what the create, verify and
// instant steps' primary button sends after each answer, what the step says,
// and when the form is held. Its spec runs here (app/tools/sign-up-flow-tests.cpp),
// and the page's steps go through it.

func TestSignUpFlow(t *testing.T) {
	requireApiSpecPasses(t, "sign-up-flow-tests.cpp")
}

// Each step's button, its call's answer and the phrase sheet's confirm go
// through the step's flow; the page keeps the controls and the words.
func TestSignUpStepsGoThroughTheirFlows(t *testing.T) {
	login := stripComments(readAppSource(t, "LoginPage.cpp"))
	for _, step := range []struct{ signature, want string }{
		{"void LoginPage::OnCreateNetwork(", "createFlow_->Continue();"},
		{"void LoginPage::SubmitVerifyCode(", "verifyFlow_->Continue();"},
		{"void LoginPage::OnCreateInstantSubmit(", "instantFlow_->Continue();"},
		{"void LoginPage::SubmitCreate(", "Sdk().CreateNetwork(params, std::move(answered));"},
		{"void LoginPage::SubmitVerify(", "Sdk().VerifyCode(loginUserAuth_, code,"},
		{"void LoginPage::SubmitInstant(", "Sdk().CreateInstantAccount("},
		{"winrt::fire_and_forget LoginPage::ShowSeedphraseSheet(", "self->login().instantFlow_->ConfirmPhrase();"},
		{"winrt::fire_and_forget LoginPage::ShowSeedphraseSheet(", "instantFlow_->PhraseLost();"},
		{"void LoginPage::EnterCreateStep(", "createFlow_->Open();"},
		{"void LoginPage::OnCreateInstantAccount(", "instantFlow_->Open();"},
	} {
		body := functionBody(login, step.signature)
		if body == "" {
			t.Fatalf("LoginPage.cpp no longer defines %s", step.signature)
		}
		if !strings.Contains(body, step.want) {
			t.Errorf("%s: missing %s", step.signature, step.want)
		}
	}
	// the page's own calls are its flow's: nothing else creates or verifies
	for call, want := range map[string]int{
		"Sdk().CreateNetwork(": 1, "Sdk().VerifyCode(": 1, "Sdk().CreateInstantAccount(": 1,
	} {
		if got := strings.Count(login, call); got != want {
			t.Errorf("LoginPage.cpp calls %s %d times, want %d: only the step's flow sends it", call, got, want)
		}
	}
	reset := functionBody(login, "void LoginPage::ResetToInitialStep()")
	for _, want := range []string{"createFlow_->Reset();", "verifyFlow_->Reset();", "instantFlow_->Reset();"} {
		if !strings.Contains(reset, want) {
			t.Errorf("LoginPage::ResetToInitialStep: missing %s", want)
		}
	}
	if !strings.Contains(readAppSource(t, "App.vcxproj"), `<ClInclude Include="SignUpFlow.h" />`) {
		t.Error(`App.vcxproj does not list <ClInclude Include="SignUpFlow.h" />`)
	}
}
