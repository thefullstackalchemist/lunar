// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_TABS_LUNAR_TAB_RULES_H_
#define BRAVE_LUNAR_BROWSER_TABS_LUNAR_TAB_RULES_H_

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>

#include "base/feature_list.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/tab_groups/tab_group_id.h"
#include "url/gurl.h"

class BrowserWindowInterface;
class TabStripModel;

namespace lunar {

// New tabs opened while a tab in a folder is active join that folder.
BASE_DECLARE_FEATURE(kLunarStickyFolders);
// Code review pages (PRs, MRs) open once, go to a "Reviews" folder, and close
// themselves once viewed and left alone.
BASE_DECLARE_FEATURE(kLunarReviewTabs);
// Tabs sleep after a while (Chromium's Memory Saver) and close after days.
BASE_DECLARE_FEATURE(kLunarStaleTabs);

// A stable key for a code review page, e.g. "github.com/org/repo/pull/12",
// shared by all its sub-pages (files, commits). Empty if `url` isn't one.
std::string GetReviewKey(const GURL& url);

// The "site" a page belongs to for sorting into folders: the host, or on shared
// hosts like GitHub the org too ("github.com/acme"). Empty for pages that say
// nothing about a project, such as search results.
std::string GetSiteKey(const GURL& url);

// Applies Lunar's tab rules to one browser window.
class LunarTabRules : public TabStripModelObserver {
 public:
  explicit LunarTabRules(BrowserWindowInterface& browser);
  LunarTabRules(const LunarTabRules&) = delete;
  LunarTabRules& operator=(const LunarTabRules&) = delete;
  ~LunarTabRules() override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(TabStripModel* model,
                              const TabStripModelChange& change,
                              const TabStripSelectionChange& selection) override;
  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override;
  void TabGroupedStateChanged(TabStripModel* tab_strip_model,
                              std::optional<tab_groups::TabGroupId> old_group,
                              std::optional<tab_groups::TabGroupId> new_group,
                              tabs::TabHandle tab) override;

 private:
  // The tab strip can't be changed while it notifies observers, so the rules
  // run in posted tasks.
  void JoinFolder(int32_t tab_id, tab_groups::TabGroupId group);
  void ApplyReviewRule(int32_t tab_id);
  // Moves a tab outside any folder into the one folder holding its site.
  void SortIntoFolder(int32_t tab_id);
  void Sweep();

  TabStripModel* model() const;

  const raw_ref<BrowserWindowInterface> browser_;
  base::RepeatingTimer sweep_timer_;
  // Last URL seen per tab, to spot navigations.
  std::map<int32_t, GURL> last_urls_;
  // Review tabs that have been looked at, and so may be disposed of.
  std::set<int32_t> seen_reviews_;
  // Tabs the user took out of a folder: never sorted back in.
  std::set<int32_t> left_folder_;
  base::WeakPtrFactory<LunarTabRules> weak_factory_{this};
};

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_TABS_LUNAR_TAB_RULES_H_
