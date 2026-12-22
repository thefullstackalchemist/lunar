// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_ARCHIVE_TAB_HELPER_H_
#define BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_ARCHIVE_TAB_HELPER_H_

#include "base/timer/timer.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

namespace lunar {

// Saves a bookmarked page that has no copy yet, a moment after it loads (so
// pages that render with JavaScript have their text).
class ArchiveTabHelper : public content::WebContentsObserver,
                         public content::WebContentsUserData<ArchiveTabHelper> {
 public:
  // Only for regular profiles.
  static void MaybeCreateForWebContents(content::WebContents* contents);

  ArchiveTabHelper(const ArchiveTabHelper&) = delete;
  ArchiveTabHelper& operator=(const ArchiveTabHelper&) = delete;
  ~ArchiveTabHelper() override;

  // content::WebContentsObserver:
  void DocumentOnLoadCompletedInPrimaryMainFrame() override;
  void DidFinishNavigation(content::NavigationHandle* navigation) override;

 private:
  friend class content::WebContentsUserData<ArchiveTabHelper>;
  explicit ArchiveTabHelper(content::WebContents* contents);

  void Save();
  // Draws saved highlights soon, then again for pages that load late.
  void ScheduleDraw();
  void Draw();

  base::OneShotTimer timer_;
  base::OneShotTimer draw_timer_;
  base::OneShotTimer redraw_timer_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_ARCHIVE_TAB_HELPER_H_
