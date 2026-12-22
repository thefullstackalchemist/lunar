// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/tabs/lunar_tab_rules.h"

#include <optional>
#include <string_view>
#include <vector>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/performance_manager/public/user_tuning/prefs.h"
#include "components/prefs/pref_service.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "third_party/re2/src/re2/re2.h"
#include "ui/base/base_window.h"
#include "url/url_constants.h"

namespace lunar {

BASE_FEATURE(kLunarStickyFolders, base::FEATURE_ENABLED_BY_DEFAULT);
BASE_FEATURE(kLunarReviewTabs, base::FEATURE_ENABLED_BY_DEFAULT);
BASE_FEATURE(kLunarStaleTabs, base::FEATURE_ENABLED_BY_DEFAULT);

namespace {

constexpr char16_t kReviewsFolder[] = u"Reviews";
// A review tab you looked at and then left alone this long is closed.
constexpr base::TimeDelta kReviewIdle = base::Minutes(30);
// Any tab left alone this long is closed (it stays in History).
constexpr base::TimeDelta kStaleIdle = base::Days(7);
constexpr base::TimeDelta kSweepInterval = base::Minutes(1);

int32_t IdOf(const tabs::TabInterface* tab) {
  return tab->GetHandle().raw_value();
}

tabs::TabInterface* TabFromId(int32_t id) {
  return tabs::TabHandle(id).Get();
}

// A tab nothing has happened in yet: a new tab, or one still loading its first
// page. Restored and dragged tabs carry history, so they don't count.
bool IsFreshTab(content::WebContents* contents) {
  auto& controller = contents->GetController();
  if (controller.GetEntryCount() == 0) {
    return true;
  }
  if (controller.GetEntryCount() == 1) {
    const GURL& url = controller.GetLastCommittedEntry()
                          ? controller.GetLastCommittedEntry()->GetURL()
                          : GURL();
    return url.host() == "newtab";
  }
  return false;
}

// Never close a tab the user could lose something in.
bool CanAutoClose(tabs::TabInterface* tab) {
  content::WebContents* contents = tab->GetContents();
  return !tab->IsActivated() && !tab->IsPinned() &&
         !contents->IsCurrentlyAudible() &&
         !contents->NeedToFireBeforeUnloadOrUnloadEvents();
}

// Lets Chromium's Memory Saver put unused tabs to sleep, unless the user has
// already chosen a setting for it.
void EnableMemorySaverByDefault() {
  PrefService* local_state = g_browser_process->local_state();
  if (!local_state) {
    return;
  }
  const PrefService::Preference* pref = local_state->FindPreference(
      performance_manager::user_tuning::prefs::kMemorySaverModeState);
  if (pref && pref->IsDefaultValue()) {
    local_state->SetInteger(
        performance_manager::user_tuning::prefs::kMemorySaverModeState,
        static_cast<int>(performance_manager::user_tuning::prefs::
                             MemorySaverModeState::kEnabled));
  }
}

}  // namespace

std::string GetReviewKey(const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return std::string();
  }
  // GitHub, GitLab, Bitbucket and Gerrit review pages.
  static const re2::LazyRE2 kPatterns[] = {
      {R"(^(/[^/]+/[^/]+/pull/\d+))"},
      {R"(^(/.+?/-/merge_requests/\d+))"},
      {R"(^(/[^/]+/[^/]+/pull-requests/\d+))"},
      {R"(^(/c/.+?/\+/\d+))"},
  };
  const std::string path(url.path());
  std::string match;
  for (const auto& pattern : kPatterns) {
    if (re2::RE2::PartialMatch(path, *pattern, &match)) {
      return std::string(url.host()) + match;
    }
  }
  return std::string();
}

std::string GetSiteKey(const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return std::string();
  }
  std::string_view host = url.host();
  if (host.starts_with("www.")) {
    host.remove_prefix(4);
  }
  const std::string_view path = url.path();
  // Search results belong to no project.
  if (path == "/search" || host == "duckduckgo.com" ||
      host == "search.brave.com" || host == "search.yahoo.com") {
    return std::string();
  }
  // Hosts shared by many unrelated projects: tell them apart by org.
  static constexpr std::string_view kSharedHosts[] = {
      "github.com", "gitlab.com", "bitbucket.org", "huggingface.co",
      "dev.azure.com", "vercel.com", "app.netlify.com"};
  for (std::string_view shared : kSharedHosts) {
    if (host != shared) {
      continue;
    }
    const size_t end = path.find('/', 1);
    const std::string_view org =
        path.substr(1, end == std::string_view::npos ? end : end - 1);
    return org.empty() ? std::string()
                       : base::StrCat({host, "/", org});
  }
  return std::string(host);
}

LunarTabRules::LunarTabRules(BrowserWindowInterface& browser)
    : browser_(browser) {
  model()->AddObserver(this);
  if (base::FeatureList::IsEnabled(kLunarStaleTabs)) {
    EnableMemorySaverByDefault();
  }
  sweep_timer_.Start(FROM_HERE, kSweepInterval,
                     base::BindRepeating(&LunarTabRules::Sweep,
                                         base::Unretained(this)));
}

LunarTabRules::~LunarTabRules() = default;

TabStripModel* LunarTabRules::model() const {
  return browser_->GetTabStripModel();
}

void LunarTabRules::OnTabStripModelChanged(
    TabStripModel* model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (selection.active_tab_changed() && selection.new_tab &&
      !GetReviewKey(selection.new_tab->GetContents()->GetLastCommittedURL())
           .empty()) {
    seen_reviews_.insert(IdOf(selection.new_tab));
  }

  if (change.type() == TabStripModelChange::kRemoved) {
    for (const auto& removed : change.GetRemove()->contents) {
      if (removed.tab) {
        last_urls_.erase(IdOf(removed.tab));
        seen_reviews_.erase(IdOf(removed.tab));
        left_folder_.erase(IdOf(removed.tab));
      }
    }
    return;
  }

  if (change.type() != TabStripModelChange::kInserted ||
      !base::FeatureList::IsEnabled(kLunarStickyFolders)) {
    return;
  }

  // The tab the user was on when the new tabs appeared.
  tabs::TabInterface* from = selection.active_tab_changed()
                                 ? selection.old_tab.get()
                                 : model->GetActiveTab();
  if (!from || !from->GetGroup()) {
    return;
  }
  for (const auto& inserted : change.GetInsert()->contents) {
    if (!inserted.tab || inserted.tab == from || inserted.tab->GetGroup() ||
        inserted.tab->IsPinned() || !IsFreshTab(inserted.contents)) {
      continue;
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&LunarTabRules::JoinFolder, weak_factory_.GetWeakPtr(),
                       IdOf(inserted.tab), *from->GetGroup()));
  }
}

void LunarTabRules::OnTabChangedAt(tabs::TabInterface* tab,
                                   TabChangeType change_type) {
  if (!tab) {
    return;
  }
  const GURL& url = tab->GetContents()->GetLastCommittedURL();
  GURL& last = last_urls_[IdOf(tab)];
  if (url == last) {
    return;
  }
  const bool same_site = GetSiteKey(url) == GetSiteKey(last);
  last = url;
  if (!base::FeatureList::IsEnabled(kLunarReviewTabs) ||
      GetReviewKey(url).empty()) {
    if (base::FeatureList::IsEnabled(kLunarStickyFolders) && !same_site &&
        !tab->GetGroup() && !tab->IsPinned() &&
        !left_folder_.contains(IdOf(tab)) && !GetSiteKey(url).empty()) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&LunarTabRules::SortIntoFolder,
                                    weak_factory_.GetWeakPtr(), IdOf(tab)));
    }
    return;
  }
  if (tab->IsActivated()) {
    seen_reviews_.insert(IdOf(tab));
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&LunarTabRules::ApplyReviewRule,
                                weak_factory_.GetWeakPtr(), IdOf(tab)));
}

void LunarTabRules::TabGroupedStateChanged(
    TabStripModel* tab_strip_model,
    std::optional<tab_groups::TabGroupId> old_group,
    std::optional<tab_groups::TabGroupId> new_group,
    tabs::TabHandle tab) {
  // Lunar only ever adds tabs to folders, so a tab leaving one was the user.
  if (old_group && !new_group) {
    left_folder_.insert(tab.raw_value());
  }
}

void LunarTabRules::SortIntoFolder(int32_t tab_id) {
  tabs::TabInterface* tab = TabFromId(tab_id);
  TabStripModel* model = this->model();
  if (!tab || tab->GetGroup() || tab->IsPinned() ||
      left_folder_.contains(tab_id)) {
    return;
  }
  const int index = model->GetIndexOfTab(tab);
  const std::string site =
      GetSiteKey(tab->GetContents()->GetLastCommittedURL());
  if (index == TabStripModel::kNoTab || site.empty()) {
    return;
  }
  // Find the folders that already hold this site, leaving out "Reviews",
  // which only holds what the review rule puts there.
  std::optional<tab_groups::TabGroupId> match;
  for (int i = 0; i < model->count(); ++i) {
    tabs::TabInterface* other = model->GetTabAtIndex(i);
    const std::optional<tab_groups::TabGroupId> group = other->GetGroup();
    if (!group || group == match ||
        model->group_model()->GetTabGroup(*group)->visual_data()->title() ==
            kReviewsFolder ||
        GetSiteKey(other->GetContents()->GetLastCommittedURL()) != site) {
      continue;
    }
    if (match) {
      return;  // In more than one folder: don't guess.
    }
    match = group;
  }
  if (match) {
    model->AddToExistingGroup({index}, *match, /*add_to_end=*/true);
  }
}

void LunarTabRules::JoinFolder(int32_t tab_id, tab_groups::TabGroupId group) {
  tabs::TabInterface* tab = TabFromId(tab_id);
  TabStripModel* model = this->model();
  if (!tab || tab->GetGroup() || tab->IsPinned() ||
      !model->group_model()->ContainsTabGroup(group)) {
    return;
  }
  const int index = model->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab) {
    return;
  }
  model->AddToExistingGroup({index}, group, /*add_to_end=*/true);
}

void LunarTabRules::ApplyReviewRule(int32_t tab_id) {
  tabs::TabInterface* tab = TabFromId(tab_id);
  TabStripModel* model = this->model();
  if (!tab || tab->IsPinned()) {
    return;
  }
  const int index = model->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab) {
    return;
  }
  content::WebContents* contents = tab->GetContents();
  const std::string key = GetReviewKey(contents->GetLastCommittedURL());
  if (key.empty()) {
    return;
  }

  // Open once: a new tab for a review that's already open switches to it.
  if (contents->GetController().GetEntryCount() <= 2) {
    tabs::TabInterface* existing = nullptr;
    BrowserWindowInterface* existing_browser = nullptr;
    ProfileBrowserCollection::GetForProfile(browser_->GetProfile())
        ->ForEach(
            [&](BrowserWindowInterface* browser) {
              TabStripModel* other_model = browser->GetTabStripModel();
              for (int i = 0; i < other_model->count(); ++i) {
                tabs::TabInterface* other = other_model->GetTabAtIndex(i);
                if (other != tab &&
                    GetReviewKey(
                        other->GetContents()->GetLastCommittedURL()) == key) {
                  existing = other;
                  existing_browser = browser;
                  return false;
                }
              }
              return true;
            },
            ProfileBrowserCollection::Order::kActivation);
    if (existing) {
      TabStripModel* existing_model = existing_browser->GetTabStripModel();
      existing_model->ActivateTabAt(existing_model->GetIndexOfTab(existing));
      existing_browser->GetWindow()->Activate();
      model->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
      return;
    }
  }

  // File it in this window's "Reviews" folder.
  TabGroupModel* groups = model->group_model();
  for (const auto& group : groups->ListTabGroups()) {
    if (groups->GetTabGroup(group)->visual_data()->title() == kReviewsFolder) {
      if (tab->GetGroup() != group) {
        model->AddToExistingGroup({index}, group, /*add_to_end=*/true);
      }
      return;
    }
  }
  const tab_groups::TabGroupId group = model->AddToNewGroup({index});
  model->ChangeTabGroupVisuals(
      group, tab_groups::TabGroupVisualData(
                 kReviewsFolder, tab_groups::TabGroupColorId::kPurple));
}

void LunarTabRules::Sweep() {
  TabStripModel* model = this->model();
  const base::Time now = base::Time::Now();
  const bool reviews = base::FeatureList::IsEnabled(kLunarReviewTabs);
  const bool stale = base::FeatureList::IsEnabled(kLunarStaleTabs);

  std::vector<int32_t> to_close;
  for (int i = 0; i < model->count(); ++i) {
    tabs::TabInterface* tab = model->GetTabAtIndex(i);
    if (!CanAutoClose(tab)) {
      continue;
    }
    content::WebContents* contents = tab->GetContents();
    const base::TimeDelta idle = now - contents->GetLastActiveTime();
    const bool done_review =
        reviews && seen_reviews_.contains(IdOf(tab)) && idle > kReviewIdle &&
        !GetReviewKey(contents->GetLastCommittedURL()).empty();
    if (done_review || (stale && idle > kStaleIdle)) {
      to_close.push_back(IdOf(tab));
    }
  }
  for (int32_t id : to_close) {
    tabs::TabInterface* tab = TabFromId(id);
    const int index = tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
    if (index != TabStripModel::kNoTab && model->count() > 1) {
      model->CloseWebContentsAt(index,
                                TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
    }
  }
}

}  // namespace lunar
