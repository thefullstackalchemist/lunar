// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_NOTES_SERVICE_FACTORY_H_
#define BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_NOTES_SERVICE_FACTORY_H_

#include <memory>

#include "base/no_destructor.h"
#include "chrome/browser/profiles/profile_keyed_service_factory.h"

namespace content {
class BrowserContext;
}

namespace lunar {

class NotesService;

// One archive per regular profile; none in private windows.
class NotesServiceFactory : public ProfileKeyedServiceFactory {
 public:
  static NotesService* GetForBrowserContext(
      content::BrowserContext* context);
  static NotesServiceFactory* GetInstance();

  NotesServiceFactory(const NotesServiceFactory&) = delete;
  NotesServiceFactory& operator=(const NotesServiceFactory&) = delete;

 private:
  friend base::NoDestructor<NotesServiceFactory>;

  NotesServiceFactory();
  ~NotesServiceFactory() override;

  // BrowserContextKeyedServiceFactory:
  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override;
};

}  // namespace lunar

#endif  // BRAVE_LUNAR_BROWSER_ARCHIVE_LUNAR_NOTES_SERVICE_FACTORY_H_
