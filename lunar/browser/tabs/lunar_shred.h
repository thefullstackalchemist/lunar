// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_TABS_LUNAR_SHRED_H_
#define BRAVE_LUNAR_BROWSER_TABS_LUNAR_SHRED_H_

#include "components/tabs/public/tab_context_menu_command.h"

namespace content {
class WebContents;
}  // namespace content

namespace lunar {

// Tab context menu "Close and shred site". It sits just past Brave's last
// command instead of in the enum, so Chromium's header stays unpatched; an
// unscoped enum holds any value below the next power of two of its largest.
inline constexpr int kCommandCloseAndShredSite =
    tabs::TabContextMenuCommand::CommandRenameTab + 1;
static_assert(kCommandCloseAndShredSite < 64);

// Whether |contents| shows a site whose data can be shredded.
bool CanShredSite(content::WebContents* contents);

// Closes every tab of |contents|' site in its profile and deletes the site's
// cookies and storage, as Brave's Shields "Shred" does.
void CloseAndShredSite(content::WebContents* contents);

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_TABS_LUNAR_SHRED_H_
