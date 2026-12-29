// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"strings"
	"testing"
)

// A SelectorBar cannot wrap and drops the items past its edge, so the bars of
// the Connect page's narrow panes scroll where their words are wider than the
// row (German, Russian and Polish at the default window, most languages at
// large text).
func TestConnectSelectorBarsScroll(t *testing.T) {
	markup := stripXamlComments(ReadAppSource(t, "MainWindow.xaml"))
	for _, bar := range []string{"ProvideModeBar", "ConnectionModeBar", "ConnectionsVerdictBar"} {
		scrolls := regexp.MustCompile(
			`<ScrollViewer Style="\{StaticResource UrSelectorScrollStyle\}">\s*<muxc:SelectorBar x:Name="` + bar + `"`)
		if !scrolls.MatchString(markup) {
			t.Errorf("MainWindow.xaml: %s is not in a UrSelectorScrollStyle ScrollViewer: its last items are cut", bar)
		}
	}
	style := tabsStyle(t, "UrSelectorScrollStyle")
	ProvideRequire(t, "App.xaml UrSelectorScrollStyle", style,
		`<Setter Property="HorizontalScrollMode" Value="Auto" />`,
		`<Setter Property="HorizontalScrollBarVisibility" Value="Auto" />`,
		// the page scrolls up and down, never the row
		`<Setter Property="VerticalScrollMode" Value="Disabled" />`)
}

// A tab is its words with the choice's line under them: no box and no rounded
// border (owner, 2026-12-23), its keyboard focus visible, its line kept while
// it is disabled (a payment starting).
func TestTabStyleIsPlain(t *testing.T) {
	style := tabsStyle(t, "UrTabStyle")
	ProvideRequire(t, "App.xaml UrTabStyle", style,
		`TargetType="RadioButton"`,
		// the stock radio button is at least 120 wide
		`<Setter Property="MinWidth" Value="0" />`,
		`<Setter Property="UseSystemFocusVisuals" Value="True" />`,
		`Fill="{StaticResource UrBlueMediumBrush}"`,
		`<Setter Target="ChoiceLine.Visibility" Value="Visible" />`,
		`<Setter Target="ChoiceLine.Fill" Value="{StaticResource UrDecorationBrush}" />`)
	for _, gone := range []string{"CornerRadius", "BorderBrush", "Opacity"} {
		if strings.Contains(style, gone) {
			t.Errorf("App.xaml UrTabStyle has %s", gone)
		}
	}
}

// The emoji groups' choice shows by the tab's line: a fill one step off the
// sheet did not (1.07:1 in dark, 1.12:1 in light). Each group is named.
func TestEmojiGroupsAreTabs(t *testing.T) {
	source := StripComments(ReadAppSource(t, "EarningsSheets.cpp"))
	body := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "EarningsSheets.cpp", source, signature))
	}
	requireCryptoPayOrder(t, "EmojiTagSheet::BuildKeyboard", body("UIElement EmojiTagSheet::BuildKeyboard("),
		"RadioButtontab;",
		`tab.Style(rows::Lookup(L"UrTabStyle"));`,
		"SetName(tab,EmojiText(emoji::EncodeUtf8(groups[i].icon)));",
		"if(self&&self->group_!=i)self->ShowGroup(i);")
	show := body("void EmojiTagSheet::ShowGroup(")
	requireCryptoPay(t, "EmojiTagSheet::ShowGroup", show, "groupButtons_[i].IsChecked(i==index);")
	if strings.Contains(show, "SheetCardBrush") {
		t.Error("EmojiTagSheet::ShowGroup marks the group with a fill")
	}
}

// The style `key` of App.xaml.
func tabsStyle(t *testing.T, key string) string {
	t.Helper()
	appXaml := stripXamlComments(ReadAppSource(t, "App.xaml"))
	style := regexp.MustCompile(`(?s)<Style x:Key="` + key + `".*?</Style>`).FindString(appXaml)
	if style == "" {
		t.Fatalf("App.xaml has no %s", key)
	}
	return style
}
