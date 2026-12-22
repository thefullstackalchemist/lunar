// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "chrome/browser/ui/browser_web_contents_delegate/browser_web_contents_delegate.h"

#include "chrome/browser/search/search.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"

#define ShouldFocusLocationBarByDefault \
  ShouldFocusLocationBarByDefault_ChromiumImpl

#include <chrome/browser/ui/browser_web_contents_delegate/browser_web_contents_delegate.cc>

#undef ShouldFocusLocationBarByDefault

// Lunar: a new tab focuses the page's search box, not the address bar.
bool BrowserWebContentsDelegate::ShouldFocusLocationBarByDefault(
    content::WebContents* source) {
  content::NavigationEntry* entry =
      source->GetController().GetPendingEntry()
          ? source->GetController().GetPendingEntry()
          : source->GetController().GetLastCommittedEntry();
  if (entry && (search::IsNewTabOrigin(entry->GetURL()) ||
                search::IsNewTabOrigin(entry->GetVirtualURL()))) {
    return false;
  }
  return ShouldFocusLocationBarByDefault_ChromiumImpl(source);
}
