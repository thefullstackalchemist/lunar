// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/archive/lunar_archive_tab_helper.h"

#include "base/functional/bind.h"
#include "base/time/time.h"
#include "brave/lunar/browser/archive/lunar_archive_service.h"
#include "brave/lunar/browser/archive/lunar_archive_service_factory.h"
#include "brave/lunar/browser/archive/lunar_highlight.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"

namespace lunar {

namespace {
constexpr base::TimeDelta kSettleDelay = base::Seconds(3);
constexpr base::TimeDelta kDrawDelay = base::Milliseconds(1500);
constexpr base::TimeDelta kRedrawDelay = base::Seconds(6);
}  // namespace

// static
void ArchiveTabHelper::MaybeCreateForWebContents(
    content::WebContents* contents) {
  if (Profile::FromBrowserContext(contents->GetBrowserContext())
          ->IsRegularProfile()) {
    CreateForWebContents(contents);
  }
}

ArchiveTabHelper::ArchiveTabHelper(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<ArchiveTabHelper>(*contents) {}

ArchiveTabHelper::~ArchiveTabHelper() = default;

void ArchiveTabHelper::DocumentOnLoadCompletedInPrimaryMainFrame() {
  timer_.Start(FROM_HERE, kSettleDelay,
               base::BindOnce(&ArchiveTabHelper::Save, base::Unretained(this)));
  ScheduleDraw();
}

void ArchiveTabHelper::DidFinishNavigation(
    content::NavigationHandle* navigation) {
  // Pages that change address without loading a new document.
  if (navigation->IsInPrimaryMainFrame() && navigation->IsSameDocument() &&
      navigation->HasCommitted()) {
    ScheduleDraw();
  }
}

void ArchiveTabHelper::ScheduleDraw() {
  draw_timer_.Start(
      FROM_HERE, kDrawDelay,
      base::BindOnce(&ArchiveTabHelper::Draw, base::Unretained(this)));
  redraw_timer_.Start(
      FROM_HERE, kRedrawDelay,
      base::BindOnce(&ArchiveTabHelper::Draw, base::Unretained(this)));
}

void ArchiveTabHelper::Draw() {
  DrawHighlights(web_contents());
}

void ArchiveTabHelper::Save() {
  if (auto* archive = ArchiveServiceFactory::GetForBrowserContext(
          web_contents()->GetBrowserContext())) {
    archive->MaybeSave(web_contents());
  }
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(ArchiveTabHelper);

}  // namespace lunar
