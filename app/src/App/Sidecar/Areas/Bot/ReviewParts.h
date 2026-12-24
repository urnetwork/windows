// What is reviewed before it is done (sdk sidecar_review.go): each text the person
// accepts, whole and with a switch under it, why the last step didn't go through, and
// the one button, which reviews what was entered and then does exactly what was shown.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/ReadThrough.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

struct ReviewActs {
  std::function<void()> review;
  // takes the version of the review that was drawn, so nothing else is confirmed by it
  std::function<void(int64_t reviewVersion)> act;
  std::function<void(int64_t reviewVersion, const std::string& key, bool accepted)> accept;
  // reads the texts that could not be read again
  std::function<void()> retry;
};

// Why a review or its act stopped, by its id, and the device that it is about. "" for
// nothing.
struct ReviewProblem {
  ReviewProblem(std::string id = {}, std::string deviceName = {})
      : id(std::move(id)), deviceName(std::move(deviceName)) {}
  ReviewProblem(const urnet::SidecarReview& review) : ReviewProblem(review.problem, review.problem_device_name) {}

  std::string id;
  std::string deviceName;
};
hstring ReviewProblemWords(const ReviewProblem& problem);
// A page's review as it stands there. While nobody can do what it is for, which the page's
// snapshot says by its `installState`, that is why it stops, whatever it said before: then
// its sentence stands where the button would, and nothing can be pressed.
urnet::SidecarReview ReviewOf(const std::optional<urnet::SidecarReview>& review, const std::string& installState);

// The texts to accept, one that could not be read with Retry in the place of its switch:
// nobody accepts what they were not shown.
void AddReviewAsks(std::vector<kit::Item>& items, const urnet::SidecarReview& review, const ReviewActs& acts);
// What stands last in a sheet, over the button: that the act waits for an approval on another
// device, or why it stopped.
void AddReviewState(std::vector<kit::Item>& items, const std::optional<urnet::SidecarReview>& review);
// The button: "Review", and then `act`, the act's own name. Without a label for one that
// is done, waits elsewhere, or that nobody can do yet.
kit::Action ReviewButton(const std::optional<urnet::SidecarReview>& review, const hstring& act, const ReviewActs& acts,
                         bool danger = false);

// That alone, for the top of a page, whose ReviewBody says why it stopped.
void AddReviewPending(std::vector<kit::Item>& items, const std::optional<urnet::SidecarReview>& review);

// A page's body whose foot has the button: what scrolls, and under it why the last step
// didn't go through, which stays in view.
class ReviewBody {
 public:
  ReviewBody() = default;
  // For a page with a button that agrees to what it shows: `seen` draws the button again
  // once the end of that was in view.
  explicit ReviewBody(std::function<void()> seen)
      : read_(std::make_unique<ReadThrough>(column_->root().as<winrt::Microsoft::UI::Xaml::Controls::ScrollViewer>(),
                                            std::move(seen))) {}
  kit::FrameworkElement root() const { return body_.root(); }
  // `asked` is which text a button agrees to, by all that it says but not by what the
  // person sets on it. "" for none.
  void Show(std::vector<kit::Item> items, const ReviewProblem& problem, const std::string& asked = {});
  // What agrees, off until that was read.
  void Hold(std::vector<kit::Action>& actions) const {
    if (read_) read_->Hold(actions);
  }
  bool Focus(const std::string& rowKey) { return column_->Focus(rowKey); }
  void Mark(const std::string& rowKey) { column_->Mark(rowKey); }

 private:
  const std::shared_ptr<kit::Column> column_ = kit::Column::Make();
  const std::shared_ptr<kit::Column> problem_ = kit::Column::MakeHead();
  const std::unique_ptr<ReadThrough> read_;
  FootedBody body_{read_ ? read_->root() : column_->root()};
};

// Whether the button acts on what is shown, and no longer asks for the review.
bool IsReviewed(const std::optional<urnet::SidecarReview>& review);
// Whether what is reviewed is still being read, so its place shows an outline.
bool IsReviewing(const std::optional<urnet::SidecarReview>& review);
kit::Item ReviewOutline();

}  // namespace urnw::sidecar::bot
