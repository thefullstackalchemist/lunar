// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Lunar: the side panel's bookmark menu offers "Open saved copy" for pages in
// Lunar's archive.

#include "brave/lunar/browser/archive/lunar_archive_menu.h"
#include "chrome/browser/ui/bookmarks/bookmark_context_menu_controller.h"
#include "chrome/browser/ui/webui/side_panel/bookmarks/bookmarks_page_handler.h"

#define BookmarkContextMenuController \
  lunar::ArchiveBookmarkContextMenuController

// After the "Open…" items (patched in).
#define LUNAR_BOOKMARKS_SIDE_PANEL_MENU_ITEMS                       \
  if (controller_->menu_model()->GetIndexOfCommandId(               \
          lunar::kCommandOpenSavedCopy)) {                          \
    AddItem(lunar::kCommandOpenSavedCopy);                          \
  }

#include <chrome/browser/ui/webui/side_panel/bookmarks/bookmarks_page_handler.cc>

#undef LUNAR_BOOKMARKS_SIDE_PANEL_MENU_ITEMS
#undef BookmarkContextMenuController
