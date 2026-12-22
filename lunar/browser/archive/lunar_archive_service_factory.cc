// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/archive/lunar_archive_service_factory.h"

#include "brave/lunar/browser/archive/lunar_archive_service.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/profiles/profile.h"

namespace lunar {

// static
ArchiveService* ArchiveServiceFactory::GetForBrowserContext(
    content::BrowserContext* context) {
  return static_cast<ArchiveService*>(
      GetInstance()->GetServiceForBrowserContext(context, /*create=*/true));
}

// static
ArchiveServiceFactory* ArchiveServiceFactory::GetInstance() {
  static base::NoDestructor<ArchiveServiceFactory> instance;
  return instance.get();
}

ArchiveServiceFactory::ArchiveServiceFactory()
    : ProfileKeyedServiceFactory("LunarArchiveService") {
  DependsOn(BookmarkModelFactory::GetInstance());
}

ArchiveServiceFactory::~ArchiveServiceFactory() = default;

std::unique_ptr<KeyedService>
ArchiveServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  Profile* profile = Profile::FromBrowserContext(context);
  return std::make_unique<ArchiveService>(
      profile, BookmarkModelFactory::GetForBrowserContext(profile));
}

bool ArchiveServiceFactory::ServiceIsCreatedWithBrowserContext() const {
  return true;
}

}  // namespace lunar
