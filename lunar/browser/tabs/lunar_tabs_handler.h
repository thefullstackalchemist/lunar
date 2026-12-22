// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_TABS_LUNAR_TABS_HANDLER_H_
#define BRAVE_LUNAR_BROWSER_TABS_LUNAR_TABS_HANDLER_H_

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "brave/lunar/browser/tabs/lunar_tabs.mojom.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

class Profile;

namespace content {
class WebContents;
}

namespace lunar {

// Lists and controls the profile's open tabs for the Lunar new tab page.
class LunarTabsHandler : public mojom::TabsHandler,
                         public BrowserCollectionObserver,
                         public TabStripModelObserver {
 public:
  LunarTabsHandler(mojo::PendingReceiver<mojom::TabsHandler> receiver,
                   Profile* profile,
                   content::WebContents* owner);
  LunarTabsHandler(const LunarTabsHandler&) = delete;
  LunarTabsHandler& operator=(const LunarTabsHandler&) = delete;
  ~LunarTabsHandler() override;

  // mojom::TabsHandler:
  void SetPage(mojo::PendingRemote<mojom::TabsPage> page) override;
  void GetOpenTabs(GetOpenTabsCallback callback) override;
  void ActivateTab(int32_t id) override;
  void CloseTab(int32_t id) override;
  void OpenNotes(int32_t id) override;

  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override;
  void OnBrowserClosed(BrowserWindowInterface* browser) override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override;

 private:
  void NotifyChanged();

  mojo::Receiver<mojom::TabsHandler> receiver_;
  mojo::Remote<mojom::TabsPage> page_;
  raw_ptr<Profile> profile_;
  raw_ptr<content::WebContents> owner_;
  base::ScopedObservation<ProfileBrowserCollection, BrowserCollectionObserver>
      browsers_observation_{this};
};

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_TABS_LUNAR_TABS_HANDLER_H_
