// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/ui/now_playing/now_playing_view.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "brave/components/vector_icons/vector_icons.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/media_session.h"
#include "content/public/browser/web_contents.h"
#include "services/media_session/public/mojom/media_session.mojom.h"
#include "ui/base/base_window.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/text_elider.h"
#include "ui/views/background.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"

namespace lunar {

BASE_FEATURE(kLunarNowPlaying, base::FEATURE_ENABLED_BY_DEFAULT);

namespace {

using media_session::mojom::MediaSessionInfo;

constexpr int kIconSize = 16;
constexpr int kButtonSize = 14;

// Playing, paused, or no media at all.
enum class MediaState { kNone, kPaused, kPlaying };

MediaState GetMediaState(content::WebContents* contents) {
  if (contents->IsCurrentlyAudible()) {
    return MediaState::kPlaying;
  }
  content::MediaSession* session = content::MediaSession::GetIfExists(contents);
  if (!session) {
    return MediaState::kNone;
  }
  auto info = session->GetMediaSessionInfoSync();
  if (!info) {
    return MediaState::kNone;
  }
  switch (info->state) {
    case MediaSessionInfo::SessionState::kActive:
    case MediaSessionInfo::SessionState::kDucking:
      return MediaState::kPlaying;
    case MediaSessionInfo::SessionState::kSuspended:
      return MediaState::kPaused;
    default:
      return MediaState::kNone;
  }
}

}  // namespace

NowPlayingView::NowPlayingView(BrowserWindowInterface* browser)
    : browser_(browser) {
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(6, 8), 6));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  SetBackground(
      views::CreateRoundedRectBackground(ui::kColorSysStateHoverOnSubtle, 8));

  favicon_ = AddChildView(std::make_unique<views::ImageView>());
  favicon_->SetImageSize({kIconSize, kIconSize});
  // Clicks on the text and icon go to the card, which jumps to the tab.
  favicon_->SetCanProcessEventsWithinSubtree(false);

  text_ = AddChildView(std::make_unique<views::View>());
  text_->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical));
  text_->SetCanProcessEventsWithinSubtree(false);
  layout->SetFlexForView(text_, 1);
  title_ = text_->AddChildView(std::make_unique<views::Label>());
  title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  title_->SetElideBehavior(gfx::ELIDE_TAIL);
  subtitle_ = text_->AddChildView(std::make_unique<views::Label>());
  subtitle_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  subtitle_->SetElideBehavior(gfx::ELIDE_TAIL);
  subtitle_->SetEnabledColor(ui::kColorSysOnSurfaceSubtle);

  auto make_button = [&](void (NowPlayingView::*method)(),
                         const gfx::VectorIcon& icon,
                         std::u16string tooltip) {
    auto* button = AddChildView(views::CreateVectorImageButton(
        base::BindRepeating(method, base::Unretained(this))));
    views::SetImageFromVectorIconWithColor(
        button, icon, kButtonSize,
        views::IconColors(ui::kColorIcon, ui::kColorIconDisabled));
    button->SetTooltipText(tooltip);
    button->SetAccessibleName(tooltip);
    return button;
  };
  previous_ = make_button(&NowPlayingView::PreviousTrack,
                          kLeoPreviousOutlineIcon, u"Previous");
  play_pause_ = make_button(&NowPlayingView::TogglePlayback,
                            kLeoPauseFilledIcon, u"Pause");
  next_ = make_button(&NowPlayingView::NextTrack, kLeoNextOutlineIcon,
                      u"Next");

  SetVisible(false);
  timer_.Start(FROM_HERE, base::Seconds(1),
               base::BindRepeating(&NowPlayingView::Update,
                                   base::Unretained(this)));
}

NowPlayingView::~NowPlayingView() = default;

content::WebContents* NowPlayingView::GetContents() const {
  tabs::TabInterface* tab = tabs::TabHandle(tab_id_).Get();
  return tab ? tab->GetContents() : nullptr;
}

void NowPlayingView::Update() {
  // Prefer whatever is making sound right now, in any window.
  content::WebContents* audible = nullptr;
  ProfileBrowserCollection::GetForProfile(browser_->GetProfile())
      ->ForEach(
          [&](BrowserWindowInterface* browser) {
            TabStripModel* model = browser->GetTabStripModel();
            for (int i = 0; i < model->count(); ++i) {
              tabs::TabInterface* tab = model->GetTabAtIndex(i);
              if (tab->GetContents()->IsCurrentlyAudible()) {
                audible = tab->GetContents();
                tab_id_ = tab->GetHandle().raw_value();
                return false;
              }
            }
            return true;
          },
          ProfileBrowserCollection::Order::kActivation);
  if (audible) {
    Show(audible, /*playing=*/true);
    return;
  }

  // Otherwise keep showing the last one while it's paused, so it can resume.
  content::WebContents* contents = GetContents();
  const MediaState state =
      contents ? GetMediaState(contents) : MediaState::kNone;
  if (state == MediaState::kNone) {
    HideCard();
    return;
  }
  Show(contents, state == MediaState::kPlaying);
}

void NowPlayingView::Show(content::WebContents* contents, bool playing) {
  playing_ = playing;
  title_->SetText(contents->GetTitle());
  subtitle_->SetText(base::UTF8ToUTF16(contents->GetLastCommittedURL().host()));
  if (auto* favicon =
          favicon::ContentFaviconDriver::FromWebContents(contents)) {
    favicon_->SetImage(ui::ImageModel::FromImage(favicon->GetFavicon()));
  }
  views::SetImageFromVectorIconWithColor(
      play_pause_, playing ? kLeoPauseFilledIcon : kLeoPlayFilledIcon,
      kButtonSize, views::IconColors(ui::kColorIcon, ui::kColorIconDisabled));
  play_pause_->SetTooltipText(playing ? u"Pause" : u"Play");
  play_pause_->SetAccessibleName(playing ? u"Pause" : u"Play");
  if (!GetVisible()) {
    SetVisible(true);
    PreferredSizeChanged();
  }
}

void NowPlayingView::HideCard() {
  tab_id_ = 0;
  if (GetVisible()) {
    SetVisible(false);
    PreferredSizeChanged();
  }
}

void NowPlayingView::TogglePlayback() {
  content::WebContents* contents = GetContents();
  if (!contents) {
    return;
  }
  content::MediaSession* session = content::MediaSession::Get(contents);
  if (playing_) {
    session->Suspend(content::MediaSession::SuspendType::kUI);
  } else {
    session->Resume(content::MediaSession::SuspendType::kUI);
  }
  Update();
}

void NowPlayingView::PreviousTrack() {
  if (content::WebContents* contents = GetContents()) {
    content::MediaSession::Get(contents)->PreviousTrack();
  }
}

void NowPlayingView::NextTrack() {
  if (content::WebContents* contents = GetContents()) {
    content::MediaSession::Get(contents)->NextTrack();
  }
}

void NowPlayingView::JumpToTab() {
  tabs::TabInterface* tab = tabs::TabHandle(tab_id_).Get();
  if (!tab) {
    return;
  }
  BrowserWindowInterface* browser = tab->GetBrowserWindowInterface();
  TabStripModel* model = browser->GetTabStripModel();
  model->ActivateTabAt(model->GetIndexOfTab(tab));
  browser->GetWindow()->Activate();
}

bool NowPlayingView::OnMousePressed(const ui::MouseEvent& event) {
  return event.IsOnlyLeftMouseButton();
}

void NowPlayingView::OnMouseReleased(const ui::MouseEvent& event) {
  if (HitTestPoint(event.location())) {
    JumpToTab();
  }
}

void NowPlayingView::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  // Collapsed to icons: show only the favicon and play/pause.
  const bool narrow = width() < 140;
  text_->SetVisible(!narrow);
  previous_->SetVisible(!narrow);
  next_->SetVisible(!narrow);
}

BEGIN_METADATA(NowPlayingView)
END_METADATA

}  // namespace lunar
