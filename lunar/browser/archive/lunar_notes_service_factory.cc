// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/archive/lunar_notes_service_factory.h"

#include "brave/lunar/browser/archive/lunar_notes_service.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/browser_context.h"

namespace lunar {

NotesService* NotesServiceFactory::GetForBrowserContext(
    content::BrowserContext* context) {
  return static_cast<NotesService*>(
      GetInstance()->GetServiceForBrowserContext(context, /*create=*/true));
}

NotesServiceFactory* NotesServiceFactory::GetInstance() {
  static base::NoDestructor<NotesServiceFactory> instance;
  return instance.get();
}

NotesServiceFactory::NotesServiceFactory()
    : ProfileKeyedServiceFactory("LunarNotesService") {}

NotesServiceFactory::~NotesServiceFactory() = default;

std::unique_ptr<KeyedService>
NotesServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  return std::make_unique<NotesService>(
      context->GetPath(), Profile::FromBrowserContext(context)->GetPrefs());
}

}  // namespace lunar
