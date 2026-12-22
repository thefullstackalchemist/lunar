// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/lunar/browser/tabs/lunar_shred.h"

#include "base/feature_list.h"
#include "brave/browser/ephemeral_storage/ephemeral_storage_service_factory.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/ephemeral_storage/ephemeral_storage_service.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "net/base/url_util.h"
#include "url/gurl.h"

namespace lunar {

bool CanShredSite(content::WebContents* contents) {
  return contents && !contents->GetBrowserContext()->IsOffTheRecord() &&
         base::FeatureList::IsEnabled(
             brave_shields::features::kBraveShredFeature) &&
         !net::URLToEphemeralStorageDomain(contents->GetLastCommittedURL())
              .empty();
}

void CloseAndShredSite(content::WebContents* contents) {
  if (!CanShredSite(contents)) {
    return;
  }
  auto* service = EphemeralStorageServiceFactory::GetForContext(
      contents->GetBrowserContext());
  if (!service) {
    return;
  }
  service->CleanupTLDFirstPartyStorage(
      contents->GetLastCommittedURL(),
      contents->GetSiteInstance()
          ->GetSecurityPrincipal()
          .GetStoragePartitionConfig(),
      /*enforced_by_user=*/true);
}

}  // namespace lunar
