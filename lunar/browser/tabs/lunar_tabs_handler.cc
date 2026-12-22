// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/tabs/lunar_tabs_handler.h"

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "brave/lunar/browser/archive/lunar_notes_service.h"
#include "brave/lunar/browser/archive/lunar_notes_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/sessions/core/session_id.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/common/referrer.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/base_window.h"

namespace lunar {

namespace {

std::string ColorName(tab_groups::TabGroupColorId color) {
  switch (color) {
    case tab_groups::TabGroupColorId::kBlue:
      return "blue";
    case tab_groups::TabGroupColorId::kRed:
      return "red";
    case tab_groups::TabGroupColorId::kYellow:
      return "yellow";
    case tab_groups::TabGroupColorId::kGreen:
      return "green";
    case tab_groups::TabGroupColorId::kPink:
      return "pink";
    case tab_groups::TabGroupColorId::kPurple:
      return "purple";
    case tab_groups::TabGroupColorId::kCyan:
      return "cyan";
    case tab_groups::TabGroupColorId::kOrange:
      return "orange";
    default:
      return "grey";
  }
}

}  // namespace

namespace {

tabs::TabInterface* FindTab(int32_t id) {
  return tabs::TabHandle(id).Get();
}

}  // namespace

LunarTabsHandler::LunarTabsHandler(
    mojo::PendingReceiver<mojom::TabsHandler> receiver,
    Profile* profile,
    content::WebContents* owner)
    : receiver_(this, std::move(receiver)), profile_(profile), owner_(owner) {
  auto* browsers = ProfileBrowserCollection::GetForProfile(profile_);
  browsers_observation_.Observe(browsers);
  browsers->ForEach([this](BrowserWindowInterface* browser) {
    // TabStripModelObserver stops observing on its own destruction.
    browser->GetTabStripModel()->AddObserver(this);
    return true;
  });
}

LunarTabsHandler::~LunarTabsHandler() = default;

void LunarTabsHandler::SetPage(mojo::PendingRemote<mojom::TabsPage> page) {
  page_.reset();
  page_.Bind(std::move(page));
}

void LunarTabsHandler::GetOpenTabs(GetOpenTabsCallback callback) {
  struct Entry {
    base::TimeTicks last_active;
    mojom::OpenTabPtr tab;
  };
  std::vector<Entry> entries;
  ProfileBrowserCollection::GetForProfile(profile_)->ForEach(
      [&](BrowserWindowInterface* browser) {
        TabStripModel* model = browser->GetTabStripModel();
        for (int i = 0; i < model->count(); ++i) {
          tabs::TabInterface* tab = model->GetTabAtIndex(i);
          content::WebContents* contents = tab->GetContents();
          if (!contents || contents == owner_) {
            continue;
          }
          auto open_tab = mojom::OpenTab::New();
          open_tab->id = tab->GetHandle().raw_value();
          open_tab->title = base::UTF16ToUTF8(contents->GetTitle());
          open_tab->url = contents->GetLastCommittedURL();
          open_tab->pinned = tab->IsPinned();
          open_tab->audible = contents->IsCurrentlyAudible();
          open_tab->active = tab->IsActivated();
          open_tab->window_id = browser->GetSessionID().id();
          if (const auto group = tab->GetGroup()) {
            const tab_groups::TabGroupVisualData* visuals =
                model->group_model()->GetTabGroup(*group)->visual_data();
            open_tab->group_id = group->ToString();
            open_tab->group_title = base::UTF16ToUTF8(visuals->title());
            open_tab->group_color = ColorName(visuals->color());
          }
          entries.push_back(
              {contents->GetLastActiveTimeTicks(), std::move(open_tab)});
        }
        return true;
      });

  std::ranges::stable_sort(entries, [](const Entry& a, const Entry& b) {
    return a.last_active > b.last_active;
  });
  std::vector<mojom::OpenTabPtr> tabs;
  for (auto& entry : entries) {
    tabs.push_back(std::move(entry.tab));
  }
  lunar::NotesService* notes =
      lunar::NotesServiceFactory::GetForBrowserContext(profile_);
  if (!notes) {
    std::move(callback).Run(std::move(tabs));
    return;
  }
  // Marks the tabs whose pages have notes.
  notes->NotedPages(base::BindOnce(
      [](GetOpenTabsCallback callback, std::vector<mojom::OpenTabPtr> tabs,
         std::set<std::string> noted) {
        for (auto& tab : tabs) {
          tab->has_note = noted.contains(tab->url.GetWithoutRef().spec());
        }
        std::move(callback).Run(std::move(tabs));
      },
      std::move(callback), std::move(tabs)));
}

void LunarTabsHandler::OpenNotes(int32_t id) {
  if (!owner_) {
    return;
  }
  if (id == 0) {
    owner_->GetController().LoadURL(GURL("chrome://notes/"),
                                    content::Referrer(),
                                    ui::PAGE_TRANSITION_LINK, std::string());
    return;
  }
  tabs::TabInterface* tab = FindTab(id);
  tabs::TabInterface* owner = tabs::TabInterface::MaybeGetFromContents(owner_);
  if (!tab || !owner || !owner->GetBrowserWindowInterface()) {
    return;
  }
  const GURL page = tab->GetContents()->GetLastCommittedURL().GetWithoutRef();
  NavigateParams params(owner->GetBrowserWindowInterface(),
                        GURL(base::StrCat({"chrome://notes/?page=",
                                           base::EscapeQueryParamValue(
                                               page.spec(), /*use_plus=*/false)})),
                        ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);
}

void LunarTabsHandler::ActivateTab(int32_t id) {
  tabs::TabInterface* tab = FindTab(id);
  if (!tab) {
    return;
  }
  BrowserWindowInterface* browser = tab->GetBrowserWindowInterface();
  if (!browser || browser->GetProfile() != profile_) {
    return;
  }
  TabStripModel* model = browser->GetTabStripModel();
  model->ActivateTabAt(model->GetIndexOfTab(tab));
  browser->GetWindow()->Activate();
}

void LunarTabsHandler::CloseTab(int32_t id) {
  tabs::TabInterface* tab = FindTab(id);
  if (!tab || tab->GetContents() == owner_) {
    return;
  }
  BrowserWindowInterface* browser = tab->GetBrowserWindowInterface();
  if (!browser || browser->GetProfile() != profile_) {
    return;
  }
  TabStripModel* model = browser->GetTabStripModel();
  model->CloseWebContentsAt(
      model->GetIndexOfTab(tab),
      TabCloseTypes::CLOSE_USER_GESTURE |
          TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
}

void LunarTabsHandler::OnBrowserCreated(BrowserWindowInterface* browser) {
  browser->GetTabStripModel()->AddObserver(this);
  NotifyChanged();
}

void LunarTabsHandler::OnBrowserClosed(BrowserWindowInterface* browser) {
  NotifyChanged();
}

void LunarTabsHandler::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  NotifyChanged();
}

void LunarTabsHandler::OnTabChangedAt(tabs::TabInterface* tab,
                                      TabChangeType change_type) {
  NotifyChanged();
}

void LunarTabsHandler::NotifyChanged() {
  if (page_.is_bound()) {
    page_->OnTabsChanged();
  }
}

}  // namespace lunar
