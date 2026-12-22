// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_ARCHIVE_SERVICE_H_
#define BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_ARCHIVE_SERVICE_H_

#include <set>
#include <string>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/values.h"
#include "components/bookmarks/browser/base_bookmark_model_observer.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/keyed_service/core/keyed_service.h"
#include "url/gurl.h"

class Profile;

namespace base {
class SequencedTaskRunner;
}

namespace content {
class WebContents;
}

namespace lunar {

// Lunar's archive: when the user bookmarks a page, a reading copy (its text,
// as JSON) and the full page (MHTML) are saved in the profile's
// "Lunar Archive" folder. Pages bookmarked earlier are saved the next time
// they're opened. Removing the last bookmark for a page removes its copies.
class ArchiveService : public KeyedService,
                       public bookmarks::BaseBookmarkModelObserver {
 public:
  ArchiveService(Profile* profile, bookmarks::BookmarkModel* bookmarks);
  ArchiveService(const ArchiveService&) = delete;
  ArchiveService& operator=(const ArchiveService&) = delete;
  ~ArchiveService() override;

  // Saves `contents`' page if it's bookmarked and has no copy yet.
  void MaybeSave(content::WebContents* contents);

  // The saved full page for `url`, if there is one.
  bool HasCopy(const GURL& url) const;
  base::FilePath CopyPath(const GURL& url) const;

  // bookmarks::BaseBookmarkModelObserver:
  void BookmarkModelChanged() override {}
  void BookmarkNodeAdded(const bookmarks::BookmarkNode* parent,
                         size_t index,
                         bool added_by_user) override;
  void BookmarkNodeRemoved(const bookmarks::BookmarkNode* parent,
                           size_t old_index,
                           const bookmarks::BookmarkNode* node,
                           const std::set<GURL>& no_longer_bookmarked,
                           const base::Location& location) override;
  void BookmarkAllUserNodesRemoved(const std::set<GURL>& removed_urls,
                                   const base::Location& location) override;

 private:
  struct Listing {
    Listing();
    Listing(Listing&&);
    ~Listing();
    std::set<std::string> texts;
    std::set<std::string> pages;
  };

  void OnListed(Listing listing);
  void OnText(base::WeakPtr<content::WebContents> contents,
              GURL url,
              base::Value text);
  void OnSaved(std::string key, bool has_page, bool saved);
  void Forget(const std::set<GURL>& urls);

  raw_ptr<Profile> profile_;
  raw_ptr<bookmarks::BookmarkModel> bookmarks_;
  const base::FilePath dir_;
  scoped_refptr<base::SequencedTaskRunner> file_task_runner_;
  // Keys (see KeyFor) of saved reading copies, of saved full pages, and of
  // pages being saved.
  std::set<std::string> saved_;
  std::set<std::string> pages_;
  std::set<std::string> saving_;
  bool listed_ = false;
  base::ScopedObservation<bookmarks::BookmarkModel,
                          bookmarks::BookmarkModelObserver>
      observation_{this};
  base::WeakPtrFactory<ArchiveService> weak_factory_{this};
};

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_ARCHIVE_SERVICE_H_
