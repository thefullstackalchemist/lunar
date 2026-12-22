// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_UI_NOW_PLAYING_NOW_PLAYING_VIEW_H_
#define BRAVE_LUNAR_BROWSER_UI_NOW_PLAYING_NOW_PLAYING_VIEW_H_

#include <cstdint>

#include "base/feature_list.h"
#include "base/memory/raw_ptr.h"
#include "base/timer/timer.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

class BrowserWindowInterface;

namespace content {
class WebContents;
}  // namespace content

namespace views {
class ImageButton;
class ImageView;
class Label;
}  // namespace views

namespace lunar {

BASE_DECLARE_FEATURE(kLunarNowPlaying);

// A card at the bottom of the vertical tab strip showing the audio or video
// playing in any tab, with play/pause, previous and next. Clicking it switches
// to that tab. Hidden when nothing is playing or paused.
class NowPlayingView : public views::View {
  METADATA_HEADER(NowPlayingView, views::View)

 public:
  explicit NowPlayingView(BrowserWindowInterface* browser);
  NowPlayingView(const NowPlayingView&) = delete;
  NowPlayingView& operator=(const NowPlayingView&) = delete;
  ~NowPlayingView() override;

  // views::View:
  bool OnMousePressed(const ui::MouseEvent& event) override;
  void OnMouseReleased(const ui::MouseEvent& event) override;
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override;

 private:
  void Update();
  void Show(content::WebContents* contents, bool playing);
  void HideCard();
  void TogglePlayback();
  void PreviousTrack();
  void NextTrack();
  void JumpToTab();
  content::WebContents* GetContents() const;

  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<views::ImageView> favicon_ = nullptr;
  raw_ptr<views::View> text_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> subtitle_ = nullptr;
  raw_ptr<views::ImageButton> previous_ = nullptr;
  raw_ptr<views::ImageButton> play_pause_ = nullptr;
  raw_ptr<views::ImageButton> next_ = nullptr;

  // The tab shown, kept after it stops making sound so it can be resumed.
  int32_t tab_id_ = 0;
  bool playing_ = false;
  base::RepeatingTimer timer_;
};

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_UI_NOW_PLAYING_NOW_PLAYING_VIEW_H_
