// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/SentBody.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Security.Cryptography.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Text.h>

#include "Log.h"
#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "UrColors.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace documents = xaml::Documents;
namespace imaging = xaml::Media::Imaging;
using winrt::Windows::Foundation::IInspectable;

using Block = urnet::SidecarMailBlock;
using Link = urnet::SidecarMailLink;
using Span = urnet::SidecarMailSpan;

namespace {

constexpr double kQuoteGap = 10;
// of a picture whose shape nobody says
constexpr double kUnknownWidth = 96;
constexpr double kUnknownHeight = 48;
constexpr size_t kHeldPictureCount = 6;

// The sdk's own copy of a picture, whose bytes this device wrote. Null where Windows
// can't read them.
winrt::fire_and_forget Decode(std::string data, std::function<void(imaging::BitmapImage)> then) {
  // every await comes back to the UI thread, where it began
  imaging::BitmapImage picture{nullptr};
  try {
    const auto bytes =
        winrt::Windows::Security::Cryptography::CryptographicBuffer::DecodeFromBase64String(winrt::to_hstring(data));
    winrt::Windows::Storage::Streams::InMemoryRandomAccessStream stream;
    co_await stream.WriteAsync(bytes);
    stream.Seek(0);
    const imaging::BitmapImage read;
    co_await read.SetSourceAsync(stream);
    picture = read;
  } catch (const winrt::hresult_error& error) {
    LogWarn("sidecar: a picture of a message was not shown: {:#x}", static_cast<uint32_t>(error.code()));
  }
  then(picture);
}

documents::Run RunOf(const Span& span, const std::wstring& text) {
  documents::Run run;
  run.Text(text);
  if (span.bold) run.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
  if (span.italic) run.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
  if (span.strike) run.TextDecorations(winrt::Windows::UI::Text::TextDecorations::Strikethrough);
  if (span.code) run.FontFamily(xaml::Media::FontFamily(L"Consolas"));
  return run;
}

// A block's text style: its quote's shade is for its plain words alone.
const wchar_t* StyleKeyOf(const Block& block) {
  if (block.kind == urnet::SidecarMailBlockHeading) {
    return block.level <= 2 ? L"BurnerMessageHeadingTextStyle" : L"BurnerMessageStrongTextStyle";
  }
  if (block.kind == urnet::SidecarMailBlockPre) return L"BurnerMessageCodeTextStyle";
  return 0 < block.quote ? L"BurnerMessageQuoteTextStyle" : L"BurnerMessageTextStyle";
}

}  // namespace

documents::Hyperlink MakeLink() {
  documents::Hyperlink link;
  link.Foreground(colors::MakeBrush(colors::kActionText));
  return link;
}

// A picture's place: the picture, room for one on its way, or the sender's words for it.
class SentPicture {
 public:
  SentPicture(const Block& block, const std::function<void(const Link&)>& follow, std::function<void()> look)
      : picture_(*block.picture), opens_(block.link.has_value()), look_(std::move(look)) {
    const hstring said = NameText(picture_.text);
    const hstring name = said.empty() ? Loc("burner_image") : said;

    frame_.Style(kit::StyleOf(L"BurnerPictureStyle"));
    frame_.Child(image_);
    image_.Stretch(xaml::Media::Stretch::Uniform);
    // a photo is never turned about, whatever side the page reads from
    image_.FlowDirection(xaml::FlowDirection::LeftToRight);
    SetShape(static_cast<double>(picture_.width), static_cast<double>(picture_.height));
    // never wider than it asks for or than the page
    room_.Stretch(xaml::Media::Stretch::Uniform);
    room_.StretchDirection(controls::StretchDirection::DownOnly);
    room_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    room_.Child(frame_);
    words_ = kit::MakeText(L"BurnerMessageDetailTextStyle");
    if (opens_) {
      const auto open = [follow, link = *block.link] { follow(link); };
      controls::Button button;
      button.Style(kit::StyleOf(L"BurnerPictureButtonStyle"));
      button.Content(room_);
      button.Click([open](const IInspectable&, const xaml::RoutedEventArgs&) { open(); });
      xaml::Automation::AutomationProperties::SetName(button, name);
      shown_ = button;
      const documents::Hyperlink link = MakeLink();
      documents::Run run;
      run.Text(name);
      link.Inlines().Append(run);
      link.Click([open](const documents::Hyperlink&, const documents::HyperlinkClickEventArgs&) { open(); });
      words_.Inlines().Append(link);
    } else {
      xaml::Automation::AutomationProperties::SetName(image_, name);
      shown_ = room_;
      words_.Text(name);
    }
    failed_ = kit::MakeText(L"KitDetailTextStyle", Loc("burner_image_failed"));
    again_ = kit::MakeButton({.label = Loc("retry"),
                              .run =
                                  [this] {
                                    state_ = State::Waiting;
                                    Draw();
                                    look_();
                                  }},
                             kit::Weight::Text);
    again_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    // its words stand in line with those over it
    again_.Margin(xaml::ThicknessHelper::FromLengths(-12, 0, 0, 0));
    for (const kit::FrameworkElement& part : {shown_, kit::FrameworkElement(words_), kit::FrameworkElement(failed_),
                                              kit::FrameworkElement(again_)}) {
      root_.Children().Append(part);
    }
    // where it stands on the page is told as the page is laid out, scrolls or grows
    viewed_ = root_.EffectiveViewportChanged(
        winrt::auto_revoke,
        [this](const xaml::FrameworkElement&, const xaml::EffectiveViewportChangedEventArgs& args) {
          const auto view = args.EffectiveViewport();
          near_ = 0 < view.Height && args.BringIntoViewDistanceY() < view.Height;
          if (near_) look_();
        });
    // one that came with the message needs no asking
    if (picture_.inside) state_ = State::Waiting;
    Draw();
  }

  kit::FrameworkElement root() const { return root_; }
  int64_t number() const { return picture_.number; }
  bool waits() const { return state_ == State::Waiting; }
  bool isNear() const { return near_; }
  bool holds() const { return state_ == State::Shown; }

  // The person asked for the pictures on the web, once more for those that did not come.
  void Load() {
    if (picture_.inside || (state_ != State::Unasked && state_ != State::Failed)) return;
    state_ = State::Waiting;
    Draw();
  }
  void Show(const imaging::BitmapImage& picture, int64_t width, int64_t height) {
    image_.Source(picture);
    if (0 < width && 0 < height) {
      // no larger than the message asks, or than it is, at its own shape
      const double shown = static_cast<double>(0 < picture_.width ? picture_.width : width);
      SetShape(shown, std::max(1.0, std::round(shown * static_cast<double>(height) / static_cast<double>(width))));
    }
    state_ = State::Shown;
    Draw();
  }
  // `refused`: this device never shows it.
  void Fail(bool refused) {
    state_ = refused ? State::Refused : State::Failed;
    Draw();
  }
  // It is far from what shows: its room stays, and it is read again as it comes back.
  void Leave() {
    image_.Source(nullptr);
    state_ = State::Waiting;
  }

 private:
  enum class State { Unasked, Waiting, Shown, Refused, Failed };

  // 0 where nobody says.
  void SetShape(double width, double height) {
    const bool shaped = 0 < width && 0 < height;
    frame_.Width(shaped ? width : kUnknownWidth);
    frame_.Height(shaped ? height : kUnknownHeight);
  }

  static void SetShown(const kit::FrameworkElement& part, bool shown) {
    part.Visibility(shown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
  }

  void Draw() {
    const bool here = state_ == State::Waiting || state_ == State::Shown;
    const bool tries = state_ == State::Failed && picture_.inside;
    // one on the web that has no words and opens nothing says nothing
    const bool says = picture_.inside || !picture_.text.empty() || opens_;
    SetShown(shown_, here);
    SetShown(failed_, tries);
    SetShown(again_, tries);
    SetShown(words_, !here && !tries && says);
  }

  const urnet::SidecarMailPicture picture_;
  const bool opens_;
  const std::function<void()> look_;
  State state_ = State::Unasked;
  bool near_ = false;
  controls::StackPanel root_;
  controls::Viewbox room_;
  controls::Border frame_;
  controls::Image image_;
  kit::FrameworkElement shown_{nullptr};
  controls::TextBlock words_{nullptr};
  controls::TextBlock failed_{nullptr};
  controls::Button again_{nullptr};
  xaml::FrameworkElement::EffectiveViewportChanged_revoker viewed_;
};

SentBody::SentBody(Acts acts) : acts_(std::move(acts)) {
  const std::weak_ptr<bool> alive = alive_;
  root_.Loaded([this, alive](const IInspectable&, const xaml::RoutedEventArgs&) {
    if (!alive.expired()) Look();
  });
  root_.Unloaded([this, alive](const IInspectable& sender, const xaml::RoutedEventArgs&) {
    // also told as the page moves from one place to another, and then it is there by now
    if (alive.expired() || sender.as<xaml::FrameworkElement>().IsLoaded()) return;
    // what is on its way may never come: it is asked for again as the page is back
    reading_ = nullptr;
    ++question_;
  });
}

SentBody::~SentBody() = default;

void SentBody::Show(const std::vector<Block>& blocks, int64_t webLoad) {
  webLoad_ = webLoad;
  root_.Children().Clear();
  pictures_.clear();
  reading_ = nullptr;
  ++question_;
  const Block* before = nullptr;
  for (const Block& block : blocks) {
    if (block.kind == urnet::SidecarMailBlockPicture && !block.picture) continue;
    const BlockPlace place = PlaceOfBlock(before, block);
    controls::Grid line;
    // the block's side is the sdk's: one with no letters has that of the block before it
    line.FlowDirection(block.right_to_left ? xaml::FlowDirection::RightToLeft : xaml::FlowDirection::LeftToRight);
    auto add = [&line, column = 0](const kit::FrameworkElement& part, bool fills) mutable {
      controls::ColumnDefinition width;
      if (!fills) width.Width(xaml::GridLengthHelper::Auto());
      line.ColumnDefinitions().Append(width);
      controls::Grid::SetColumn(part, column++);
      line.Children().Append(part);
    };
    // a line down the side for each quote it is inside of, whole from block to block
    for (int64_t i = 0; i < block.quote; ++i) {
      controls::Border bar;
      bar.Style(kit::StyleOf(L"BurnerQuoteLineStyle"));
      bar.Margin(xaml::ThicknessHelper::FromLengths(0, i < place.joinedQuotes ? 0 : place.gap, kQuoteGap, 0));
      add(bar, false);
    }
    if (0 < block.list) {
      const controls::TextBlock mark =
          kit::MakeText(0 < block.quote ? L"BurnerMessageQuoteTextStyle" : L"BurnerMessageTextStyle");
      if (block.kind == urnet::SidecarMailBlockItem) {
        mark.Text(0 < block.number ? hstring{std::wstring{CountText(block.number)} + L". "} : hstring{L"\u2022"});
      }
      mark.FlowDirection(line.FlowDirection());
      mark.TextAlignment(xaml::TextAlignment::Left);
      mark.MinWidth(kListStep);
      mark.Margin(xaml::ThicknessHelper::FromLengths(place.indent, place.gap, 0, 0));
      add(mark, false);
    }
    kit::FrameworkElement content{nullptr};
    if (block.kind == urnet::SidecarMailBlockRule) {
      controls::Border rule;
      rule.Style(kit::StyleOf(L"BurnerMessageRuleStyle"));
      content = rule;
    } else if (block.kind == urnet::SidecarMailBlockPicture) {
      const auto picture = std::make_shared<SentPicture>(
          block, acts_.follow, [this, alive = std::weak_ptr<bool>(alive_)] {
            if (!alive.expired()) Look();
          });
      if (0 < webLoad_) picture->Load();
      pictures_.push_back(picture);
      content = picture->root();
    } else {
      content = MakeText(block);
    }
    content.Margin(xaml::ThicknessHelper::FromLengths(0, place.gap, 0, 0));
    add(content, true);
    root_.Children().Append(line);
    before = &block;
  }
}

kit::FrameworkElement SentBody::MakeText(const Block& block) {
  static const std::vector<Span> kNone;
  const std::vector<Span>& spans = block.spans ? *block.spans : kNone;
  std::vector<std::wstring> words;
  for (const Span& span : spans) words.emplace_back(NameText(span.text));
  // the lines of one block stand close
  controls::StackPanel lines;
  for (const TextRun& run : RunsOfBlock(words, block.right_to_left)) {
    const controls::TextBlock text = kit::MakeText(StyleKeyOf(block));
    if (block.kind == urnet::SidecarMailBlockHeading) {
      xaml::Automation::AutomationProperties::SetHeadingLevel(
          text, static_cast<xaml::Automation::Peers::AutomationHeadingLevel>(std::clamp<int64_t>(block.level, 1, 6)));
    }
    // lines of digits alone read from the left, beside those around them
    const bool fromRight = block.right_to_left && !run.fromLeft;
    text.FlowDirection(fromRight ? xaml::FlowDirection::RightToLeft : xaml::FlowDirection::LeftToRight);
    text.TextAlignment(run.fromLeft ? xaml::TextAlignment::Right : xaml::TextAlignment::Left);
    for (const TextPiece& piece : run.pieces) {
      const Span& span = spans[piece.part];
      const documents::Run part = RunOf(span, piece.text);
      if (!span.link) {
        text.Inlines().Append(part);
        continue;
      }
      const documents::Hyperlink link = MakeLink();
      link.Inlines().Append(part);
      link.Click([follow = acts_.follow, to = *span.link](const documents::Hyperlink&,
                                                         const documents::HyperlinkClickEventArgs&) { follow(to); });
      text.Inlines().Append(link);
    }
    lines.Children().Append(text);
  }
  return lines;
}

void SentBody::SetWebLoad(int64_t webLoad) {
  if (webLoad <= webLoad_) return;
  webLoad_ = webLoad;
  for (const auto& picture : pictures_) picture->Load();
  Look();
}

void SentBody::Look() {
  if (reading_ || !acts_.read || !root_.IsLoaded()) return;
  const auto next = std::find_if(pictures_.begin(), pictures_.end(),
                                 [](const auto& picture) { return picture->waits() && picture->isNear(); });
  if (next == pictures_.end()) return;
  reading_ = *next;
  acts_.read(reading_->number(), [this, alive = std::weak_ptr<bool>(alive_), question = ++question_](
                                     const std::optional<urnet::SidecarMailPictureCopy>& copy) {
    if (alive.expired() || question != question_ || !reading_) return;
    Take(copy);
  });
}

void SentBody::Take(const std::optional<urnet::SidecarMailPictureCopy>& copy) {
  if (!copy || copy->data.empty()) {
    std::exchange(reading_, nullptr)->Fail(copy && copy->error_id == urnet::SidecarMailPictureRefused);
    Look();
    return;
  }
  Decode(copy->data, [this, alive = std::weak_ptr<bool>(alive_), question = question_, width = copy->width,
                      height = copy->height](const imaging::BitmapImage& picture) {
    if (alive.expired() || question != question_ || !reading_) return;
    const auto shown = std::exchange(reading_, nullptr);
    if (picture) {
      shown->Show(picture, width, height);
      LetGo();
    } else {
      shown->Fail(false);
    }
    Look();
  });
}

void SentBody::LetGo() {
  size_t heldCount = std::count_if(pictures_.begin(), pictures_.end(), [](const auto& picture) { return picture->holds(); });
  for (const auto& picture : pictures_) {
    if (heldCount <= kHeldPictureCount) break;
    if (!picture->holds() || picture->isNear()) continue;
    picture->Leave();
    --heldCount;
  }
}

}  // namespace urnw::sidecar::burner
