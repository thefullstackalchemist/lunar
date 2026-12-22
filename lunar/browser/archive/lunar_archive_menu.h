// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_ARCHIVE_MENU_H_
#define BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_ARCHIVE_MENU_H_

#include <vector>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "chrome/browser/ui/bookmarks/bookmark_context_menu_controller.h"

class BrowserWindowInterface;
class Profile;

namespace bookmarks {
class BookmarkNode;
}

namespace ui {
class SimpleMenuModel;
}

namespace lunar {

// The bookmark menu's "Open saved copy" (an id Brave and Chromium don't use).
inline constexpr int kCommandOpenSavedCopy = 56900;

// Adds "Open saved copy" after the "Open…" items when `selection` is one
// bookmark with a saved page. Returns the page's file, or an empty path.
base::FilePath MaybeAddOpenSavedCopy(
    ui::SimpleMenuModel* menu,
    Profile* profile,
    const std::vector<raw_ptr<const bookmarks::BookmarkNode,
                              DanglingUntriaged>>& selection);

// Opens a saved page in a new tab.
void OpenSavedCopy(BrowserWindowInterface* browser,
                   const base::FilePath& file);

// Chromium's bookmark menu with "Open saved copy". The bookmarks side panel
// uses it (see chromium_src/.../bookmarks_page_handler.cc); Brave's own
// bookmark menu adds the item itself.
class ArchiveBookmarkContextMenuController
    : public BookmarkContextMenuController {
 public:
  ArchiveBookmarkContextMenuController(
      gfx::NativeWindow parent_window,
      BookmarkContextMenuControllerDelegate* delegate,
      BrowserWindowInterface* browser,
      Profile* profile,
      BookmarkLaunchLocation opened_from,
      const std::vector<raw_ptr<const bookmarks::BookmarkNode,
                                DanglingUntriaged>>& selection,
      bool can_paste);
  ~ArchiveBookmarkContextMenuController() override;

  // ui::SimpleMenuModel::Delegate:
  bool IsCommandIdEnabled(int command_id) const override;
  bool IsCommandIdVisible(int command_id) const override;
  void ExecuteCommand(int command_id, int event_flags) override;

 private:
  raw_ptr<BrowserWindowInterface> browser_;
  base::FilePath saved_copy_;
};

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_ARCHIVE_MENU_H_
