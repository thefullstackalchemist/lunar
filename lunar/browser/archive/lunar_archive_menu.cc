// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/archive/lunar_archive_menu.h"

#include <algorithm>
#include <optional>

#include "brave/lunar/browser/archive/lunar_archive_service.h"
#include "brave/lunar/browser/archive/lunar_archive_service_factory.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "net/base/filename_util.h"
#include "ui/base/page_transition_types.h"
#include "ui/menus/simple_menu_model.h"

namespace lunar {

base::FilePath MaybeAddOpenSavedCopy(
    ui::SimpleMenuModel* menu,
    Profile* profile,
    const std::vector<raw_ptr<const bookmarks::BookmarkNode,
                              DanglingUntriaged>>& selection) {
  if (!profile || selection.size() != 1 || !selection[0]->is_url()) {
    return base::FilePath();
  }
  ArchiveService* archive = ArchiveServiceFactory::GetForBrowserContext(profile);
  const GURL& url = selection[0]->url();
  if (!archive || !archive->HasCopy(url)) {
    return base::FilePath();
  }
  // After the last "Open…" item, or first.
  size_t index = 0;
  for (int command :
       {IDC_BOOKMARK_BAR_OPEN_ALL, IDC_BOOKMARK_BAR_OPEN_ALL_NEW_TAB_GROUP,
        IDC_BOOKMARK_BAR_OPEN_ALL_NEW_WINDOW,
        IDC_BOOKMARK_BAR_OPEN_ALL_INCOGNITO}) {
    if (std::optional<size_t> found = menu->GetIndexOfCommandId(command)) {
      index = std::max(index, *found + 1);
    }
  }
  menu->InsertItemAt(index, kCommandOpenSavedCopy, u"Open saved copy");
  return archive->CopyPath(url);
}

ArchiveBookmarkContextMenuController::ArchiveBookmarkContextMenuController(
    gfx::NativeWindow parent_window,
    BookmarkContextMenuControllerDelegate* delegate,
    BrowserWindowInterface* browser,
    Profile* profile,
    BookmarkLaunchLocation opened_from,
    const std::vector<raw_ptr<const bookmarks::BookmarkNode,
                              DanglingUntriaged>>& selection,
    bool can_paste)
    : BookmarkContextMenuController(parent_window,
                                    delegate,
                                    browser,
                                    profile,
                                    opened_from,
                                    selection,
                                    can_paste),
      browser_(browser),
      saved_copy_(MaybeAddOpenSavedCopy(menu_model(), profile, selection)) {}

ArchiveBookmarkContextMenuController::~ArchiveBookmarkContextMenuController() =
    default;

bool ArchiveBookmarkContextMenuController::IsCommandIdEnabled(
    int command_id) const {
  return command_id == kCommandOpenSavedCopy ||
         BookmarkContextMenuController::IsCommandIdEnabled(command_id);
}

bool ArchiveBookmarkContextMenuController::IsCommandIdVisible(
    int command_id) const {
  return command_id == kCommandOpenSavedCopy ||
         BookmarkContextMenuController::IsCommandIdVisible(command_id);
}

void ArchiveBookmarkContextMenuController::ExecuteCommand(int command_id,
                                                          int event_flags) {
  if (command_id == kCommandOpenSavedCopy) {
    OpenSavedCopy(browser_, saved_copy_);
    return;
  }
  BookmarkContextMenuController::ExecuteCommand(command_id, event_flags);
}

void OpenSavedCopy(BrowserWindowInterface* browser,
                   const base::FilePath& file) {
  if (!browser || file.empty()) {
    return;
  }
  NavigateParams params(browser, net::FilePathToFileURL(file),
                        ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);
}

}  // namespace lunar
